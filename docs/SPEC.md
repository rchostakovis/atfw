# Especificação — Firewall para Windows (WFP)

> Documento de referência do projeto. Descreve as decisões tomadas até agora: arquitetura, política, modelo de regras, tabela padrão e fases.
> Destinado a orientar a implementação (inclusive por agentes como o Claude Code). Onde algo ainda não foi decidido, está marcado como **[EM ABERTO]**.

---

## 1. Objetivo

Construir um firewall para Windows 10/11 (x64) baseado na **Windows Filtering Platform (WFP)** que:

- **Nega tudo por padrão** e permite apenas o que estiver configurado (*allowlist*);
- Distingue a **direção** da conexão: **saída** (local → internet) e **entrada** (internet → local);
- Identifica o **programa** (ou serviço do Windows) responsável por cada conexão;
- Registra os bloqueios para que o usuário possa criar regras a partir deles.

---

## 2. Política de segurança

| Direção | Comportamento padrão |
|---|---|
| **Entrada** (internet → local) | **Tudo bloqueado.** Só passa o que o usuário liberar explicitamente. Respostas a conexões iniciadas localmente não são afetadas (a WFP rastreia o fluxo). |
| **Saída** (local → internet) | **Tudo bloqueado**, exceto as regras de sistema ativas (seção 7). Nenhum programa do usuário (navegador, cliente de e-mail...) vem liberado. |

Princípios:

1. **Default deny** nas duas direções, IPv4 e IPv6.
2. Regras de permissão combinam **programa + protocolo + porta** (e, opcionalmente, endereço remoto). Uma regra sem programa ("qualquer programa") é permitida, mas desencorajada.
3. Regras "de sistema" (loopback, DHCP, ICMPv6 essencial) vêm ativas e protegidas: o usuário pode desligá-las, mas com aviso explícito de que a rede pode parar.
4. Regras do **catálogo** existem desativadas e exigem ação do usuário para serem ligadas.
5. **Liberação sempre explícita** (decidido em 2026-12-18): nada é liberado por detecção automática. Quando um programa tenta conectar e é bloqueado, o usuário é **avisado** e decide se libera ou não (seção 10).

---

## 3. Fases

### Fase 1 — Modo usuário (sem driver) ← **escopo atual**
- Filtros estáticos na WFP criados por um serviço Windows.
- Bloqueios são **registrados** (via eventos de rede da WFP) e o usuário é **avisado**; ele cria a regra **depois** do bloqueio.
- Limitação: sem driver, a conexão não fica esperando a resposta. A primeira tentativa falha, e o programa precisa tentar de novo depois da liberação (a maioria tenta sozinha; navegador: recarregar).
- Nenhum código em modo kernel.

### Fase 2 — Callout driver (futuro, não implementar agora)
- Driver WFP em C que **segura** a conexão não coberta por regra (`FwpsPendOperation0` / `FwpsCompleteOperation0`) e pergunta ao usuário em tempo real (pop-up "Permitir / Bloquear / Lembrar").
- Comunicação driver ↔ serviço por IOCTL (*inverted call*). Sem resposta dentro de um tempo limite → **bloqueia**.
- Reaproveita serviço, regras, banco e interface da fase 1.
- Exige VM com *test signing* e depuração de kernel; distribuição exige assinatura de atestação da Microsoft (certificado EV).

---

## 4. Arquitetura

```
┌────────────────┐  named pipe  ┌────────────────────┐   API WFP (fwpuclnt)   ┌─────────┐
│  AtfwUI (C#)   │ ───────────▶ │ AtfwService (C++)  │ ─────────────────────▶ │  BFE /  │
│  usuário       │ ◀─────────── │ roda como SYSTEM   │ ◀── eventos de rede ── │  WFP    │
└────────────────┘              │                    │                        └─────────┘
┌────────────────┐  named pipe  │  SQLite (regras    │
│  AtfwCli (C++) │ ───────────▶ │  + log)            │      (fase 2) IOCTL ──▶ AtfwDriver (C)
└────────────────┘              └────────────────────┘
```

- **AtfwService** é o único componente que cria/remove filtros WFP. Roda como `LocalSystem`, início automático, dependência do serviço `BFE`.
- **AtfwUI** e **AtfwCli** nunca falam com a WFP; só enviam pedidos ao serviço.
- **AtfwCli** também tem um modo de emergência que fala direto com a WFP (ver 9.3).

### 4.1 Ferramentas e stack

- **Visual Studio 2026**, uma única solução (`Firewall.slnx`).
- C++20, x64, Unicode, `/W4`. RAII para handles (engine WFP, pipes, SQLite).
- C# / .NET (versão LTS atual) para a interface — **WPF** (decidido em 2026-12-13).
- Dependências C++ via **vcpkg**: `sqlite3`, `nlohmann-json`.
- Headers WFP do Windows SDK: `fwpmu.h`, `fwpmtypes.h`; link com `fwpuclnt.lib`.
- WDK somente na fase 2 (verificar versão compatível com o VS 2026).

### 4.2 Estrutura da solução

```
Firewall.slnx
├── AtfwCommon/   C++  lib estática: modelo de regras, acesso ao SQLite, protocolo do pipe, tradução regra → filtros WFP
├── AtfwService/  C++  serviço Windows
├── AtfwCli/      C++  linha de comando (testes, administração, emergência)
├── AtfwUI/       C#   interface gráfica
├── AtfwDriver/   C    callout driver (fase 2 — criar só quando chegar lá)
└── docs/          esta especificação
```

---

## 5. Implementação na WFP

### 5.1 Objetos

- Um **provider** próprio (GUID fixo, definido em `AtfwCommon`).
- Uma **sublayer** própria (GUID fixo) com peso alto. Todos os filtros do firewall ficam nela.
- Todas as alterações de filtros feitas dentro de **transações** (`FwpmTransactionBegin0` / `FwpmTransactionCommit0`) — aplicar um conjunto de regras é atômico.

### 5.2 Camadas usadas

| Direção | Camadas |
|---|---|
| Saída | `FWPM_LAYER_ALE_AUTH_CONNECT_V4`, `FWPM_LAYER_ALE_AUTH_CONNECT_V6` |
| Entrada | `FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4`, `FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V6` |

### 5.3 Filtros

- Em cada uma das 4 camadas: **um filtro BLOCK sem condições, com peso mínimo** (o "nega tudo").
- Para cada regra ativa: um ou mais filtros **PERMIT** com peso maior, nas camadas correspondentes à direção da regra (e a V4 e/ou V6 conforme o endereço).
- Guardar o **filterId** de cada filtro criado, associado à regra de origem (para remover, e para identificar nos eventos de rede).

### 5.4 Mapeamento de condições

| Campo da regra | Condição WFP |
|---|---|
| Programa (caminho) | `FWPM_CONDITION_ALE_APP_ID` (blob obtido com `FwpmGetAppIdFromFileName0`) |
| Serviço do Windows | `FWPM_CONDITION_ALE_APP_ID` = `svchost.exe` **+** `FWPM_CONDITION_ALE_USER_ID` com security descriptor que concede ao SID do serviço (`NT SERVICE\<nome>`). Validado com Dnscache e Dhcp. **Serviço sem SID próprio** (`SERVICE_SID_TYPE_NONE`, o SID não entra no token): só `ALE_APP_ID` = `svchost.exe`, ou seja, a regra libera **qualquer** serviço do `svchost.exe` naquele protocolo/porta; o aviso `service_no_sid` aparece sempre que a regra é aplicada (decisão de 2026-12-20). |
| Protocolo | `FWPM_CONDITION_IP_PROTOCOL` (TCP=6, UDP=17, ICMP=1, ICMPv6=58) |
| Porta remota | `FWPM_CONDITION_IP_REMOTE_PORT` (valor único ou `FWP_RANGE_TYPE` com `FWP_MATCH_RANGE`) |
| Porta local | `FWPM_CONDITION_IP_LOCAL_PORT` |
| Endereço remoto | `FWPM_CONDITION_IP_REMOTE_ADDRESS` (`FWP_V4_ADDR_MASK` / `FWP_V6_ADDR_AND_MASK`) |
| ICMP tipo / código | `FWPM_CONDITION_ICMP_TYPE` / `FWPM_CONDITION_ICMP_CODE` (nas camadas ALE são aliases de porta local / remota) |
| Loopback | `FWPM_CONDITION_FLAGS` com `FWP_CONDITION_FLAG_IS_LOOPBACK` |

Várias portas ou vários programas numa regra → vários filtros (ou várias condições do mesmo campo, que a WFP combina com OU).

### 5.5 Sessão e persistência

- **`atfw test-run`:** sessão **dinâmica** (`FWPM_SESSION_FLAG_DYNAMIC`). Todos os filtros somem quando o processo termina ou trava. Com o firewall instalado (provider persistente), o `test-run` recusa e manda rodar `atfw panic` antes.
- **Serviço (M7b):** sessão estática; provider e sublayer **persistentes** (`FWPM_PROVIDER_FLAG_PERSISTENT`, `FWPM_SUBLAYER_FLAG_PERSISTENT`; o provider **sem** `serviceName`, para o BFE carregar os filtros mesmo com o serviço em início manual); nega-tudo **persistente** (`FWPM_FILTER_FLAG_PERSISTENT`); as **permissões** numa segunda sessão, **dinâmica**, do serviço (somem quando ele para ou cai; decidido em 2026-12-19, com a M8); e o nega-tudo também como filtro de **boot** (`FWPM_FILTER_FLAG_BOOTTIME`, que não se combina com o persistente: são filtros separados), que vale do início do driver de rede até o BFE subir. Os 4 nega-tudo persistentes e os 4 de boot têm **chave fixa** (`Guids.h`).
- **Reconciliação** (ao iniciar e a cada alteração): numa transação da sessão estática, garante provider e sublayer, mantém os nega-tudo de chave fixa que já existem com o tempo de vida certo, cria os que faltam e apaga **todos os outros** filtros do provider (menos as permissões atuais); noutra, da sessão dinâmica, troca as permissões pelas do banco. A rede nunca fica sem filtro no meio da troca. Os filtros de boot que faltarem são criados noutra transação: se a WFP recusar, fica um aviso (log e status) e o serviço segue com os persistentes.
- **Serviço parado** (revisto em 2026-12-19, com a M8): só o nega-tudo persistente fica: **nada sai** (nem DNS/DHCP) até o serviço voltar. Motivo: sem o serviço ninguém confere o hash dos executáveis (7.3), então nada pode continuar liberado. Do boot até o serviço subir, idem. Um malware que derrube o serviço não libera a rede; o serviço se reinicia sozinho se cair (5 s). Desligar o firewall de propósito: `atfw panic` ou `AtfwService.exe uninstall` (que remove os filtros).

### 5.6 Registro de bloqueios

- Ativar a coleta: `FwpmEngineSetOption0(..., FWPM_ENGINE_COLLECT_NET_EVENTS, 1)`.
- Assinar com `FwpmNetEventSubscribe*` (usar a versão mais recente disponível no SDK).
- Processar eventos `FWPM_NET_EVENT_TYPE_CLASSIFY_DROP` cujo `filterId` pertença ao firewall. Extrair: horário, direção, app id (caminho), protocolo, IPs e portas local/remota, camada.
- Gravar no SQLite (tabela `events`) e notificar a interface conectada.
- Eventos de rede são *best-effort* (podem ser agregados/limitados); a interface deve agrupar bloqueios repetidos (mesmo programa + protocolo + porta remota).

### 5.7 Coexistência com o Firewall do Windows

- O Firewall do Windows pode continuar ligado. Entre sublayers, BLOCK vence PERMIT; então nosso "nega tudo" prevalece sobre as permissões dele, e os bloqueios dele continuam valendo.
- Exceção conhecida: filtros com *hard permit* (`FWPM_FILTER_FLAG_CLEAR_ACTION_RIGHT`) em outras sublayers podem passar por cima do nosso bloqueio. Documentar e, se necessário, detectar/listar na interface.

### 5.8 Bloqueio total (2026-12-26)

Botão de pânico do usuário: corta a rede de tudo, até dos programas liberados. É o contrário do `atfw panic`, que desliga o firewall.

- Ligado, a reconciliação só cria as permissões das regras de **loopback**; as demais (inclusive DHCP e DNS) ficam de fora. As regras no banco não mudam, e uma regra criada durante o bloqueio só vale depois dele.
- O estado fica no banco (`settings.lockdown`): continua depois de reiniciar o serviço ou o computador, até o usuário desligar.
- **Ligar não exige administrador** (só restringe, e a emergência não pode esperar o UAC); **desligar exige**, para um malware não desfazer o bloqueio. Consequência aceita: qualquer programa do usuário consegue cortar a rede.
- Conexões já abertas: a WFP reautoriza os fluxos quando os filtros das camadas ALE mudam (a confirmar na VM).

---

### 5.9 Liberar tudo (2026-12-26)

O oposto do bloqueio total: tudo passa, nos dois sentidos, sem regra e sem avisos (para diagnosticar ou resolver algo rápido). Exceção temporária e consciente ao princípio 1 da seção 2.

- São 4 filtros PERMIT sem condições (um por camada) na sessão **dinâmica** do serviço, junto com os das regras. O Firewall do Windows continua valendo.
- **Não fica gravado:** se o serviço parar ou o computador reiniciar, volta ao normal. Se o serviço cair, a rede fica bloqueada, como sempre.
- **Ligar exige administrador** (e a AtfwUI pede confirmação); **desligar não** (só restringe).
- Bloquear tudo vence: ligado durante o liberar tudo, toma o lugar dele, e o "Voltar ao normal" leva sempre às regras.
- Diferença do `atfw panic`: o serviço, o nega-tudo e os filtros de boot continuam instalados.

---

## 6. Modelo de regras

### 6.1 Campos

| Campo | Tipo | Observação |
|---|---|---|
| `id` | inteiro | chave |
| `name` | texto | ex.: "HTTPS" |
| `description` | texto | |
| `category` | enum | `system`, `default`, `catalog`, `user` |
| `direction` | enum | `out`, `in`, `both` |
| `program_kind` | enum | `any`, `path`, `service` |
| `program_path` | texto | caminho completo (quando `path`) |
| `service_name` | texto | nome curto do serviço (quando `service`), ex.: `Dnscache` |
| `sha256` | texto | hash do executável liberado (quando `path`; ver 7.3) |
| `protocol` | enum | `tcp`, `udp`, `tcp_udp`, `icmp`, `icmpv6`, `any` |
| `remote_ports` | lista | portas e faixas, ex.: `443`, `1024-65535` |
| `local_ports` | lista | idem |
| `remote_addresses` | lista | IPs/CIDR; vazio = qualquer |
| `icmp_types` | lista | quando ICMP/ICMPv6 |
| `enabled` | bool | |
| `builtin` | bool | veio com o produto (não pode ser apagada, só desativada) |
| `created_at` / `updated_at` | data/hora | |

Uma regra de "programa" pode referenciar vários executáveis (ex.: um programa e seu atualizador). Implementação sugerida: tabela `rule_programs (rule_id, kind, path, service_name, sha256)`.

### 6.2 Banco (SQLite)

Arquivo em `%ProgramData%\atfw\atfw.db`, com ACL: `SYSTEM` e `Administrators` com controle total; demais usuários sem acesso. Tabelas mínimas: `rules`, `rule_programs`, `events`, `settings`. Versionar o schema (`settings.schema_version`) e migrar ao iniciar.

---

## 7. Tabela de regras padrão

### 7.1 Regras

| Nome | Direção | Programa | Protocolo | Porta remota | Porta local | Estado | Categoria |
|---|---|---|---|---|---|---|---|
| Loopback | ambas | qualquer | qualquer | — | — | ✅ | Sistema |
| DHCP (saída) | saída | serviço `Dhcp` | UDP | 67 | 68 | ✅ | Sistema |
| DHCP (entrada) | entrada | serviço `Dhcp` | UDP | 67 | 68 | ✅ | Sistema |
| DHCPv6 | ambas | serviço `Dhcp` | UDP | 547 | 546 | ✅ | Sistema |
| ICMPv6 essencial | ambas | qualquer | ICMPv6 | tipos 1, 2, 3, 4, 133–137 | — | ✅ | Sistema |
| DNS | saída | serviço `Dnscache` | TCP+UDP | 53 | — | ✅ | Padrão |
| NTP (hora) | saída | serviço `W32Time` | UDP | 123 | — | ⬜ | Catálogo |
| Ping | saída | qualquer | ICMP/ICMPv6 | echo request | — | ⬜ | Catálogo |
| Área de Trabalho Remota | entrada | serviço `TermService` | TCP | — | 3389 | ⬜ | Catálogo |
| Servidor SSH | entrada | `sshd.exe` | TCP | — | 22 | ⬜ | Catálogo |
| Compartilhamento (SMB) | entrada | System | TCP | — | 445 | ⬜ | Catálogo |

Notas:
- **Sem regras para programas do usuário** (decidido em 2026-12-18). HTTP, HTTPS, SSH, FTP e e-mail saíram da tabela: cada programa é liberado pelo usuário, a partir do aviso de bloqueio.
- **DNS** usa TCP e UDP (respostas grandes caem para TCP). Navegadores com DNS próprio/DoH usam 443 e entram na regra do navegador.
- **DHCP de entrada** é necessário porque as respostas do servidor DHCP (broadcast) podem não casar com o fluxo de saída.
- As regras de DHCP têm endereço remoto "qualquer" da sua família (`0.0.0.0/0` no DHCP, `::/0` no DHCPv6), para não gerar filtros nas camadas da outra família.
- A lista de tipos ICMPv6 e o tratamento de DHCP devem ser **validados em VM** (máquina precisa obter IP v4/v6 e resolver nomes com o firewall ativo).

### 7.2 Sugestões do assistente ao liberar

Sem detecção automática de programas. Quando o usuário libera um programa a partir de um bloqueio, o assistente sugere as portas pelo destino bloqueado:

| Destino bloqueado | Sugestão |
|---|---|
| TCP 80 ou 443 | TCP 80, 443 + **UDP 443** (HTTP/3, QUIC) |
| TCP 22 | TCP 22 (SSH; SCP/SFTP usam a mesma) |
| TCP 21 | TCP 21 + 1024–65535 (FTP **passivo**; FTP ativo não é suportado, recomendar SFTP) |
| TCP 587, 465, 993, 995 | as quatro (envio e leitura de e-mail) |
| outros | só o protocolo e a porta bloqueados |

### 7.3 Riscos de identificação por caminho

Decidido em 2026-12-19 (M8): um programa liberado é identificado pelo **caminho exato** (pasta + arquivo) **e pelo SHA-256** do executável. Sem aprovação de mudança, sem reconhecer versões.

- **Caminho diferente** (nova versão em outra pasta, programa movido): é outro programa. Fica bloqueado e gera o aviso normal; a regra antiga continua apontando para o caminho velho.
- **Hash diferente** (atualização no mesmo lugar, executável substituído ou apagado): a liberação **deixa de valer**. Regra do usuário: é **excluída** (ou, se tiver outros programas, perde só aquele); regra de fábrica: é **desativada** (ativá-la de novo grava o hash atual). Fica registrado no log e nos avisos do `atfw status`. O programa volta a ser um desconhecido: o próximo bloqueio gera o aviso, e "Liberar" cria uma regra nova com o hash novo.
- **Quando confere:** ao criar ou alterar a regra (o serviço calcula o hash; o do cliente é ignorado; executável inexistente é recusado), ao iniciar o serviço (o arquivo pode ter mudado com ele parado), a cada aplicação das regras e **a cada segundo**, pela marca do arquivo (id, tamanho, datas e o **USN** do NTFS, que um programa comum não forja); se a marca mudou, recalcula o hash.
- **Bancos antigos** e regras de fábrica sem hash: o hash é gravado na primeira conferência (confiança no primeiro uso).
- Não vale para `svc:<serviço>`, `System` nem "qualquer programa".
- **Limite:** a WFP decide cada conexão no kernel, só pelo caminho; o hash não é conferido a cada conexão (exigiria o driver da fase 2). Entre a troca do arquivo e a retirada dos filtros há uma janela de até ~1 s.
- Descartados: aviso de pasta gravável (o hash já detecta a troca) e verificação de assinatura digital.

---

## 8. Comunicação (named pipe)

- Nome: `\\.\pipe\AtfwService`.
- Mensagens JSON delimitadas por linha (`nlohmann-json` no C++, `System.Text.Json` no C#).
- Tipos de mensagem iniciais: `listRules`, `setRuleEnabled`, `addRule`, `updateRule`, `deleteRule`, `listEvents`, `subscribeEvents`, `status`, `listDenied`, `denyProgram`, `undenyProgram` (M6a), `clearEvents` (apaga o registro de bloqueios; exige administrador elevado, para um programa comum não apagar os próprios rastros), `lockdown` (bloqueio total; não exige elevação) e `endLockdown` (exige), `allowAll` (liberar tudo; exige) e `endAllowAll` (não exige; não desfaz o bloqueio total).
- **Modo:** quem usa `subscribeEvents` recebe `{"mode": "normal"|"lockdown"|"allowAll"}` ao assinar e a cada mudança (em até 1 s), antes dos bloqueios; o `status` traz o mesmo campo.
- **Programas negados (M6a):** `denyProgram`/`undenyProgram` **não** exigem elevação (só mudam avisos). Cada bloqueio enviado traz `denied: true/false`. Criar ou ativar uma regra para um programa negado o tira da lista (`undenied` na resposta).
- **Autorização (decidido em 2026-12-13, implementado na M4):** leitura permitida a usuários autenticados; **qualquer alteração exige que o cliente seja administrador com token elevado** (o serviço verifica com `ImpersonateNamedPipeClient` + checagem do token). Motivo: impedir que um malware rodando como usuário comum libere a si mesmo. Consequência: a interface precisa de elevação (UAC) para editar regras.
- **O cliente confere o servidor** (2026-12-19): o serviço cria o pipe com `FILE_FLAG_FIRST_PIPE_INSTANCE`, mas com ele parado (ou no boot, antes dele) outro programa pode criar `\\.\pipe\AtfwService` primeiro. Por isso o `atfw.exe` e a AtfwUI, ao conectar, comparam o processo do servidor (`GetNamedPipeServerProcessId`) com o do serviço segundo o gerenciador de serviços (`QueryServiceStatusEx`, que qualquer usuário pode consultar); diferentes = conexão recusada (código `untrusted`) sem enviar nada. Com `ATFW_PIPE` (pipe de teste, serviço em modo console) a conferência é pulada.
- **Textos traduzíveis** (2026-12-19): o serviço fala inglês, mas manda junto códigos para a AtfwUI traduzir. Avisos (`status`, `addRule`, `updateRule`, `setRuleEnabled`): `warnings` (textos em inglês, para o `atfw.exe`) e `warningItems` (`{code, args, text}`; códigos `rule_invalid`, `program_not_found`, `service_not_found`, `service_no_sid`, `no_usable_program`, `boot_filters_failed`, `exe_changed_removed`, `exe_changed_deleted`, `exe_changed_disabled`; `args.ruleKey` permite traduzir o nome da regra de fábrica). Erros: além de `code` e `error`, opcionalmente `key` e `args` (`forbidden`, `program_unreadable`, `rule_not_found`, `builtin_no_delete`). Nomes e descrições das regras de fábrica são traduzidos pela `builtinKey`. Código desconhecido = a AtfwUI mostra o texto em inglês. Parâmetros técnicos (caminhos, detalhes de erro) não são traduzidos.

---

## 9. Linha de comando (AtfwCli)

As mensagens do `atfw.exe` e do `AtfwService.exe` (console, log do serviço, avisos e erros do pipe) são **só em inglês** (decidido em 2026-12-19); a AtfwUI é multilíngue.

### 9.1 Comandos

```
atfw status                         estado do serviço, nº de filtros, regras ativas
atfw list [--all]                   lista regras (ativas, ou todas)
atfw enable <id|nome>               ativa regra
atfw disable <id|nome>              desativa regra
atfw allow <programa> <proto> <porta> [--in] [--remote <ip/cidr>]
atfw delete <id>
atfw events [--last N] [--follow]   últimos bloqueios ([negado] nos programas negados)
atfw deny <programa>                "Não liberar": continua bloqueado, sem aviso
atfw undeny <programa>              tira da lista de negados
atfw denied                         lista os programas negados
atfw lockdown                       bloqueio total: nada passa, nem o que está liberado (5.8)
atfw lockdown off                   volta ao normal (administrador)
```

### 9.2 Modo de teste (sem serviço)

```
atfw test-run                       abre sessão DINÂMICA, aplica nega-tudo + regras do banco,
                                    imprime bloqueios ao vivo, e remove tudo ao sair (Ctrl+C)
```

A partir da M7b, só funciona sem o firewall instalado (sem os filtros persistentes): antes, `atfw panic`.

### 9.3 Emergência

```
atfw panic                          remove a sublayer e TODOS os filtros do provider (persistentes e de boot)
```

Deve funcionar mesmo com o serviço parado ou corrompido (fala direto com a WFP). Documentar também a alternativa manual com `netsh wfp`.

Implementado na M7a (2026-12-19):
1. Para o `AtfwService` (espera até 20 s) e muda a inicialização de automática para **manual**, para um reinício não reaplicar as regras que derrubaram a rede.
2. Numa única transação da WFP, remove todos os filtros do provider em **todas** as camadas (inclusive de boot e desativados), a sublayer e o provider.
3. `atfw panic --dry-run` só mostra o que seria feito. Para voltar: `sc config AtfwService start= auto` e `sc start AtfwService`.
- Verificação manual: `netsh wfp show filters file=-` (procurar "atfw") e `netsh wfp show boottimepolicy file=-`. O `netsh` não remove filtros; sem o `atfw.exe`, a alternativa é `AtfwService.exe uninstall` (que, a partir da M7b, também remove os filtros persistentes e de boot; o banco fica).

---

## 10. Interface (AtfwUI)

Telas mínimas da fase 1:

0. **Aviso de bloqueio** — a AtfwUI roda na sessão do usuário (ícone na bandeja, inicia com o login), assina os bloqueios do serviço e mostra um aviso quando um programa sem regra é bloqueado: programa (com a descrição e a empresa declaradas no próprio executável, só informativas, sem verificação — decidido em 2026-12-20), destino, porta. **Só bloqueios de saída** geram aviso (entrada é quase sempre ruído; fica na tela de Bloqueios). **System e `svchost.exe` não geram aviso** (negar o `svchost.exe` silenciaria todos os serviços; regras para serviços são criadas pelo assistente). **Destinos multicast ou broadcast** (descoberta na rede local: mDNS, SSDP, LLMNR) **não geram aviso**: continuam bloqueados e ficam na tela de Bloqueios (decidido em 2026-12-20). Um aviso por programa; os seguintes esperam numa fila. O aviso junta as tentativas distintas do programa (protocolo e porta) e o assistente parte da mais útil (web antes de DNS), oferecendo DNS direto (UDP 53) como regra à parte. Depois de uma regra criada para o programa, os bloqueios dele com horário anterior à regra (na fila ou ainda chegando) são descartados. "Decidir depois" fecha o aviso e silencia aquele programa por 30 minutos. Botões **Liberar** (abre o assistente já preenchido com a sugestão da 7.2; pede UAC, porque alterar exige administrador elevado: a AtfwUI roda sem elevação e, a cada alteração, abre uma cópia de si mesma elevada só para gravá-la — decidido em 2026-12-19) e **Não liberar** (continua bloqueado e o aviso daquele programa **nunca mais** aparece: a decisão fica gravada no banco, na lista de programas negados; não pede UAC, porque não libera nada).
1. **Programas negados**: a lista dos que receberam "Não liberar", com a data da decisão e o último bloqueio. Botão **Liberar** abre o assistente (como no aviso; pede UAC) e tira o programa da lista.
2. **Regras** — tabela agrupada por categoria (Sistema / Padrão / Catálogo / Usuário), com liga/desliga, editar, excluir (só `user`). Desligar regra de Sistema pede confirmação.
3. **Bloqueios** — lista ao vivo dos bloqueios agrupados (programa, direção, protocolo, destino, contagem, último horário), com botão **"Permitir"** que abre o assistente já preenchido.
4. **Assistente de regra** — escolher programa (arquivo, serviço ou "qualquer"), direção, protocolo, portas, endereço remoto; mostrar avisos da seção 7.3.
5. **Status** — serviço rodando, nº de filtros.
6. **Bloqueio total** (5.8, 2026-12-26) — faixa no topo da janela e menu da bandeja: **Bloquear tudo** (sem confirmação nem UAC) e **Voltar ao normal** (UAC). Ligado: faixa e ícone da bandeja vermelhos e nenhum aviso de bloqueio. **Atalho global** (`RegisterHotKey`; padrão `Ctrl+Alt+Shift+B`, escolhido na aba Status, gravado em HKCU): vale em qualquer programa enquanto a AtfwUI estiver rodando. Ele só liga; se já estiver ligado, abre a janela.
7. **Liberar tudo** (5.9, 2026-12-26) — na mesma faixa e no menu da bandeja, com confirmação e UAC. Ligado: faixa e ícone laranja e nenhum aviso. **Voltar ao normal** não pede UAC.

---

## 11. Etapas de implementação (fase 1)

| Etapa | Entrega | Critério de aceite |
|---|---|---|
| **M0** | Solução VS 2026 com os projetos `AtfwCommon`, `AtfwService`, `AtfwCli`, `AtfwUI`; vcpkg configurado | Compila em x64 Debug/Release |
| **M1** | `atfw test-run` com sessão dinâmica: provider, sublayer, nega-tudo nas 4 camadas + regras fixas no código (loopback, DHCP, ICMPv6, DNS, HTTP/HTTPS para qualquer programa) | Na VM: navegação funciona; `curl` para porta não liberada falha; ao encerrar, `netsh wfp show filters` não mostra filtros do provider |
| **M2** | Modelo de regras + SQLite + tradução regra → filtros; regras com programa e serviço | Regras da tabela 7.1 carregadas do banco; regra com programa só libera aquele programa |
| **M3** | Eventos de rede: bloqueios gravados e exibidos em `atfw test-run` e `atfw events` | Bloqueio de um programa não liberado aparece com caminho, direção, protocolo e destino |
| **M4** | `AtfwService` (serviço Windows) + named pipe + comandos da CLI | `atfw list/enable/disable/allow` funcionam contra o serviço; alterações exigem admin elevado |
| ~~M5~~ | ~~Detecção de programas (`atfw detect`)~~ — **cancelada em 2026-12-18**: a liberação é sempre explícita (seção 2, princípio 5) | — |
| **M6a** | Lista de programas negados no serviço (schema v2) + `atfw deny/undeny/denied` | Negado continua bloqueado e marcado `[negado]`; liberar (regra) tira da lista; negar não exige admin |
| **M6b** | `AtfwUI` com as telas da seção 10, incluindo o aviso de bloqueio | Fluxo "programa bloqueado → aviso → Liberar → regra criada → nova tentativa funciona"; "Não liberar" mantém o bloqueio sem repetir o aviso |
| **M7a** | `atfw panic` | Com o serviço ativo, `atfw panic` restaura a rede, deixa o serviço parado e em inicialização manual; repetir não dá erro |
| **M7b** | Persistência + filtro de boot + reconciliação ao iniciar | Após reiniciar a VM, a proteção vale antes do login; parar o serviço mantém o bloqueio; `atfw panic` restaura a rede |
| **M8** | Hash SHA-256 do executável liberado; executável alterado perde a liberação (seção 7.3) | Trocar o executável de uma regra faz a regra ser excluída em até ~1 s (e ao iniciar, se trocado com o serviço parado); "Liberar" no aviso cria uma regra nova |
| **M8b** | Permissões numa sessão dinâmica do serviço; nega-tudo continua persistente e de boot (seção 5.5) | Serviço parado ou do boot até ele subir: nada sai (nem DNS); serviço rodando: as regras valem; `atfw panic` restaura a rede |

---

## 12. Testes e ambiente

- **Sempre testar em máquina virtual** (Hyper-V) com checkpoint antes de cada teste. Um "nega tudo" com regra errada corta a rede da máquina.
- Requer execução como administrador (a WFP exige).
- Verificações manuais em cada etapa: `nslookup`, `curl http://` / `https://`, `ssh`, `Test-NetConnection -Port` a partir de outra máquina (entrada), `ipconfig /renew` e `/renew6` (DHCP), `netsh wfp show filters` / `netsh wfp show state`.
- Teste de entrada: confirmar que nenhuma porta responde de fora com o firewall ativo, e que a regra de catálogo (ex.: RDP) libera só a porta dela.

---

## 13. Regras para quem implementa

1. Filtros persistentes e de boot só pelo serviço (a partir da M7b); o `atfw test-run` usa apenas sessão dinâmica.
2. Toda alteração de filtros dentro de transação; em erro, abortar a transação e manter o estado anterior.
3. Checar e registrar o retorno (`DWORD`/`HRESULT`) de toda chamada WFP; nenhuma falha silenciosa.
4. GUIDs de provider e sublayer definidos uma única vez em `AtfwCommon`.
5. O serviço é o único dono dos filtros (exceto `atfw test-run` e `atfw panic`).
6. Não implementar nada da fase 2 (driver) sem decisão explícita.

---

## 14. Pontos em aberto

- [x] WPF ou WinUI 3 na interface → **WPF**.
- [x] Modelo de autorização do pipe → proposta da seção 8 adotada.
- [x] Lista final de tipos ICMPv6 → **1, 2, 3, 4, 133–137**; o MLD (tipos 130–132 e 143) **fica bloqueado**, seguindo a regra geral: bloqueia tudo e o usuário libera (decidido em 2026-12-20). Quem precisar cria uma regra `icmpv6` com esses tipos. DHCP/DHCPv6: resolvido (regras por família de IP, validado em VM em 2026-12-19).
- [x] Comportamento para o `svchost.exe` com serviços que não têm SID próprio no token → a regra libera o **`svchost.exe` inteiro** naquele protocolo/porta, com aviso (`service_no_sid`) (decidido em 2026-12-20; SPEC 5.4). Ligar o SID do serviço no Windows (`sc sidtype <serviço> unrestricted`), reiniciando o serviço pela AtfwUI e desfazendo na desinstalação, ficou para depois.
- [x] Retenção do log de eventos → **últimos 100.000 eventos** (decidido em 2026-12-19); a AtfwUI tem o botão **Limpar registros** (aba Bloqueios, com UAC).
- [x] Idioma da interface → **multilíngue** (2026-12-19), com **inglês como padrão**, pt-BR e espanhol; o usuário escolhe o idioma na aba Status. Implementado.
- [x] "Não liberar" → **para sempre** (lista de programas negados no banco); pela interface o usuário pode liberar depois.
- [ ] Fase 2: quando iniciar e requisitos do pop-up.
