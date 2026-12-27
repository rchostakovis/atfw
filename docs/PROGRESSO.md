# Progresso do projeto

Registro do que foi feito, das decisões tomadas e do que falta. Atualizado em **2026-12-27**.

## Situação das etapas (SPEC seção 11)

| Etapa | Situação | Commit | Teste em VM |
|---|---|---|---|
| **M0** — solução, projetos, vcpkg | ✅ concluída | `1502cde` | — (compila em x64 Debug/Release) |
| **M1** — `atfw test-run`, nega-tudo + regras fixas | ✅ aceita | `b11b89d` | [TESTE-M1.md](TESTE-M1.md) |
| **M2** — regras no SQLite, por programa e por serviço | ✅ aceita | `b7ec2fd` | [TESTE-M2.md](TESTE-M2.md) |
| **M3** — registro de bloqueios (eventos de rede) | ✅ aceita | `c2ae4a0`, `2e88379` | [TESTE-M3.md](TESTE-M3.md) |
| **M4** — serviço Windows + named pipe + CLI | ✅ aceita | `ad0905d` | [TESTE-M4.md](TESTE-M4.md) |
| ~~M5~~ — detecção de programas | ❌ cancelada (2026-12-18) | `f572cca`, revertido | — |
| **M6a** — programas negados (serviço + CLI) | ✅ aceita | `9d41ffb` | [TESTE-M6a.md](TESTE-M6a.md) |
| **M6b** — AtfwUI: aviso de bloqueio + telas | ✅ aceita | `56b7b79` | [TESTE-M6b.md](TESTE-M6b.md) |
| **M7a** — `atfw panic` | ✅ aceita | `471e4f0` | [TESTE-M7a.md](TESTE-M7a.md) |
| **M7b** — persistência, filtro de boot, reconciliação | ✅ aceita | `c85c55e` | [TESTE-M7b.md](TESTE-M7b.md) |
| **M8** — hash do executável liberado | ✅ aceita | `344f329` | [TESTE-M8.md](TESTE-M8.md) |
| **M8b** — permissões só com o serviço rodando | ✅ aceita | `414de70` | [TESTE-M8b.md](TESTE-M8b.md) |

## Próximo passo

0. **Publicar a 0.0.1** (parou aqui em 2026-12-27). A tag `v0.0.1` (`694b721`) passou no GitHub Actions e gerou o
   **rascunho** da Release, sem assinatura. Falta, nesta ordem:
   1. baixar do rascunho o `atfw-setup-0.0.1.exe` (o gerado no GitHub ainda não foi instalado em nenhuma máquina) e
      testar na VM: instalador ([TESTE-INSTALADOR.md](TESTE-INSTALADOR.md)) e **bloquear tudo** / **liberar tudo**
      ([TESTE-BLOQUEIO-TOTAL.md](TESTE-BLOQUEIO-TOTAL.md));
   2. colar as notas ([releases/0.0.1.md](releases/0.0.1.md)) **acima** do texto gerado pelo build (aviso de "não
      assinado" e SHA-256), marcar como *pre-release* (sugestão) e publicar.

   Se o teste achar um problema: apagar o rascunho e a tag, corrigir e gerar de novo.
1. **Inscrição na SignPath** ([DISTRIBUICAO.md](DISTRIBUICAO.md)), depois de publicar: README com a seção "Code signing
   policy", link de download e capturas de tela; autenticação em dois fatores no GitHub. Risco: eles exigem
   reputação verificável, e o projeto é novo. O GitHub Pages do repositório já está ativo; página própria
   (`index.html`) ficou para depois.
2. Ideias discutidas para os programas do Windows (2026-12-20), não feitas: mostrar o app por trás de
   hospedeiros como o `backgroundTaskHost.exe` (pacote do app no evento WFP, regra por `ALE_PACKAGE_ID`)
   e usar as regras do Firewall do Windows (~1100 no registro, `FirewallPolicy\FirewallRules`) como
   referência para as sugestões do assistente.
3. Manter a regra quando só muda a versão na pasta (Teams, OneDrive, WebView2), se a assinatura digital for da mesma
   empresa: sugerido em 2026-12-26, sem decisão. Mexe na regra "caminho exato + SHA-256" (M8).
4. Proteção contra adulteração por administrador (ACL nos filtros/serviço e vigiar mudanças na WFP)
   ou uma das pendências.

## O que existe hoje

- **Banco**: schema **v4** (M6a: tabela `denied_programs`; M8: `rule_programs.sha256`; v4: DHCP por família); migração automática.
- **AtfwCommon** (lib): GUIDs do provider/sublayer; RAII da WFP (engine, transação); modelo de regra
  e conversão texto/JSON; tradução regra → filtros (app id, serviço por SID, portas, endereços, ICMP);
  banco SQLite (schema v1, regras padrão da tabela 7.1, eventos); monitor de eventos de rede;
  cliente do named pipe.
- **AtfwService**: serviço Windows (`install`, `uninstall`, `console`); dono da WFP e do banco;
  pipe `\\.\pipe\AtfwService` com autorização por token; log em `%ProgramData%\atfw\service.log`.
- **AtfwCli** (`atfw.exe`): `status`, `list`, `enable`, `disable`, `allow`, `delete`, `events [--follow]`, `deny`, `undeny`, `denied`, `panic [--dry-run]`,
  `test-run` (modo de teste sem serviço), `version`.
- **AtfwTests**: testes de unidade sem administrador nem WFP (417 verificações).
- **AtfwUI** (WPF, .NET 10): roda sem elevação, na bandeja; assina os bloqueios e mostra o **aviso**
  (Liberar / Não liberar / Decidir depois; só saída, sem System/svchost); abas Regras, Programas negados,
  Bloqueios (agrupados, ao vivo) e Status; assistente de regra com a sugestão da SPEC 7.2; gravações
  pela cópia elevada `AtfwUI.exe --apply` (UAC); instância única; início com o Windows (HKCU Run).
  Build Debug: `--demo-block` injeta bloqueios falsos para ver o aviso sem a WFP.

## Decisões tomadas

| Assunto | Decisão | Por quê |
|---|---|---|
| Interface | **WPF** | mais simples de distribuir que WinUI 3 (sem MSIX) |
| Autorização do pipe | leitura para usuários autenticados; alteração só com **admin elevado** | malware como usuário comum não consegue se liberar (SPEC 8) |
| Programas da regra | tabela `rule_programs` (vários por regra) em vez de campos na `rules` | um programa e seu atualizador, por exemplo; sugerido na SPEC 6.1 |
| Regra sem programa | **não gera filtro** (nunca vira "qualquer programa") | evitar liberar tudo por acidente |
| Liberação de programas | **sempre explícita** (2026-12-18): sem detecção automática; sem regras HTTP/HTTPS/SSH/FTP/E-mail de fábrica; o usuário é avisado do bloqueio e decide | nada sai sem o usuário saber; M5 cancelada |
| AtfwUI e UAC | a AtfwUI roda **sem elevação**; cada alteração abre uma cópia elevada (`AtfwUI.exe --apply`) só para gravá-la | malware não "clica" por você; decisão de 2026-12-19 |
| Serviço parado | só o nega-tudo persistente: **nada sai** até o serviço voltar (permissões na sessão dinâmica do serviço; revisto com a M8); desligar = `atfw panic` ou desinstalar | sem o serviço ninguém confere o hash dos executáveis; queda (ou malware) não libera a rede; decisão de 2026-12-19 |
| `atfw panic` | para o serviço, inicialização vira **manual**, remove tudo do provider numa transação | reiniciar não volta a travar a rede |
| Reconciliação (M7b) | a cada início e alteração, numa transação: mantém os nega-tudo de **chave fixa**, apaga todo o resto do provider e recria as permissões do banco | simples e sem janela sem filtro; não precisa guardar ids |
| Filtros de boot recusados | só aviso (log e status); o serviço segue com os persistentes | decisão de 2026-12-19 |
| `atfw test-run` com o firewall instalado | recusa e manda rodar `atfw panic` antes | decisão de 2026-12-19 |
| Idioma do `atfw.exe` e do serviço | **só inglês** (a AtfwUI é multilíngue) | decisão de 2026-12-19 |
| Identificação do programa (M8) | **caminho exato + SHA-256**; executável alterado: regra do usuário excluída (ou perde o programa), de fábrica desativada; sem aprovação da mudança | nada novo sai sem o usuário liberar; decisão de 2026-12-19 |
| Quais bloqueios avisam | só **saída**; **não** System nem `svchost.exe` | entrada é ruído; negar svchost silenciaria todos os serviços |
| "Não liberar" no aviso | **para sempre** (lista de programas negados no banco); a interface lista os negados e permite liberar depois | decisão do usuário em 2026-12-18 |
| Filtros | um filtro por programa e por camada | identificar a regra/programa no evento |
| Serviço do Windows | `svchost.exe` + `ALE_USER_ID` com SID do serviço | validado na VM com Dnscache e Dhcp |
| Alvo mínimo | **Windows 10 1809** (`NTDDI_WIN10_RS5`) | exigido por `FwpmNetEventSubscribe4` |
| Runtime C++ | **estático** (`/MT`, triplet `x64-windows-static`) | um `msvcp140.dll` antigo na VM derrubava o `atfw.exe` (M3) |
| vcpkg | clone git (`VCPKG_ROOT` ou `C:\vcpkg`) com `builtin-baseline` | o vcpkg do VS não é clone e o git da máquina tem erro de SSL |
| Retenção de eventos | últimos 100.000; botão **Limpar registros** na AtfwUI | decisão de 2026-12-19 |
| Serviço sem SID próprio | `svc:` libera o **`svchost.exe` inteiro** naquele protocolo/porta, com aviso | decisão do usuário em 2026-12-20 (opção c) |
| MLD do ICMPv6 (tipos 130–132, 143) | **bloqueado**; o usuário libera com uma regra `icmpv6` | bloqueia tudo e o usuário libera; decisão de 2026-12-20 |
| Coleta de eventos da WFP | liga se estiver desligada e restaura ao parar | é uma opção global da máquina |

## Descobertas nos testes em VM

- ICMP (ping) é atribuído ao processo **`System`**, não ao `ping.exe` → regras de ping valem para "qualquer
  programa".
- Broadcast NetBIOS (137/138) também aparece como `System`.
- Os caminhos nos eventos vêm da WFP em **minúsculas**.
- O Windows Defender roda de um caminho **com versão** (`...\Platform\4.18.26100.4-0\...`) — caso da SPEC 7.3.
- `nslookup` não usa o serviço DNS do Windows: com a regra DNS restrita ao `Dnscache`, ele é bloqueado
  (esperado); `Resolve-DnsName` funciona.
- A WFP **aceita** o nega-tudo de boot na nossa sublayer/provider persistentes (M7b).
- `netsh wfp show boottimepolicy` mostra a política de boot no formato do kernel, **sem nomes**: procurar
  pelas chaves fixas (`kBootBlockKeys`), não por "atfw".

## Pendências e melhorias anotadas

- [x] **Grafia real dos caminhos nos bloqueios** (2026-12-19): a WFP informa em minúsculas; o serviço pega o nome
      que o sistema de arquivos guarda (`ActualCasePath`, com cache), só se diferir apenas em maiúsculas. Comparações
      seguem pela chave em minúsculas; a dos negados no SQLite passou a usar `program_key()` (acentos inclusive).
      Conferido na VM: `atfw events` mostra `C:\Windows\System32\curl.exe`.
- [~] ~~Identificar o serviço por trás de `svchost.exe` nos bloqueios~~: **não será feito** (decisão de
      2026-12-19). O evento da WFP não traz PID nem serviço; só daria por tentativa (tabela de sockets, como o
      `netstat -b`), sem garantia. O `svchost.exe` segue sem aviso; serviços são liberados com `svc:<nome>`.
- [x] Caminhos com versão e pastas graváveis — resolvido na M8 pelo hash: caminho ou hash diferente = programa
      novo (sem "atualizar a regra", sem aviso de pasta gravável, sem assinatura digital).
- [x] **DHCP por família de IP** (2026-12-19): DHCP (out/in) com endereço remoto `0.0.0.0/0` e DHCPv6 com `::/0`,
      então o gerador não cria filtros na outra família. Bancos existentes migram (schema v4). Conferido na VM:
      migração ok, 4 permissões a menos, `ipconfig /renew` funciona.
- [ ] Proteção contra adulteração por **administrador** (hoje só contra processos sem elevação): ACL nos
      filtros WFP e no serviço restrita ao SYSTEM; vigiar mudanças na WFP (`FwpmFilterSubscribeChanges`)
      e recriar/avisar. Não impede um administrador determinado (conversa de 2026-12-19).
- [x] **Versão nos executáveis** (2026-12-19): fonte única em `AtfwCommon\include\fwcommon\VersionInfo.h` (versão,
      produto, autor, copyright, URL), usada pelo C++ (`atfw version`, log), pelos `.rc` (`VersionInfo.rc2`) e pela AtfwUI
      (`Directory.Build.props`). Para lançar uma versão nova: mudar só esse arquivo.
- [x] **Ícones** (2026-12-19): escudo com um símbolo por executável (`atfw.exe` prompt, `AtfwService.exe` engrenagem,
      `AtfwUI.exe` muro); a bandeja fica azul conectada e cinza sem o serviço. Fonte: `tools\icons\make-icons.ps1`
      gera `assets\icons\*.ico`.
- [x] **AtfwUI caía ao parar o serviço** (2026-12-19): fechar a conexão com o pipe quebrado lançava `IOException`
      na thread de bloqueios. Fechar a conexão agora não falha e a thread sobrevive a qualquer erro; conferido na VM
      (continua na bandeja e reconecta).
- [x] ~~Reconciliação conferir o **nome** dos nega-tudo de chave fixa~~ — não vamos fazer (2026-12-19): só
      afeta os filtros criados antes da tradução (`atfw: nega tudo`), sem efeito no funcionamento; um `atfw panic`
      seguido de iniciar o serviço os recria em inglês.
- [x] **Avisos com hora local** (2026-12-19): o serviço segue mandando UTC; o `atfw status` e a AtfwUI trocam o horário
      do começo do aviso pela hora local (`LocalizeLeadingTime`). Conferido na VM com o `atfw status`.
- [x] **Cliente confere o servidor do pipe** (2026-12-19): `atfw.exe` e AtfwUI só aceitam o pipe se o processo do servidor
      for o do serviço segundo o gerenciador de serviços; senão recusam (`untrusted`) sem enviar nada. Pulado com
      `ATFW_PIPE` (testes). Teste automático com um pipe impostor. Conferido na VM: serviço verdadeiro aceito por
      usuário comum (atfw e AtfwUI); impostor em PowerShell recusado pelo `atfw list`, sem receber nada.
- [ ] AtfwUI sem testes automatizados: a lógica (Policy, Fmt, Notifier) poderia ganhar um projeto de testes C#.
      O teste manual usa o build Debug com `--demo-block` (bloqueios falsos) contra
      `AtfwService.exe console --no-wfp` num pipe de teste (`ATFW_PIPE`).
- [x] **AtfwUI multilíngue** (2026-12-19): textos em `AtfwUI/Localization/Strings*.resx`, com **inglês
      (padrão)**, **pt-BR** e **espanhol**. O idioma é escolhido na aba Status (não segue o Windows), vale na
      hora e fica gravado em `HKCU\Software\AnotherTinyFirewall\AtfwUI` (`Language`); a cópia elevada recebe
      `--lang`. No XAML: `{l:Tr Chave}`; no código: `Loc.T("Chave", ...)`. Testado no host (serviço `--no-wfp`
      + `--demo-block`) e **conferido na VM** em 2026-12-19.
- [x] **Mensagens do `atfw.exe` e do `AtfwService.exe` só em inglês** (2026-12-19): console, log do serviço,
      avisos e erros do pipe, nomes dos filtros na WFP (`atfw: block all`) e regras de fábrica de bancos
      novos. Mensagens do Windows vêm em inglês quando o pacote de idioma existe. Bancos já criados mantêm
      os nomes antigos (em português) das regras de fábrica. Os roteiros de teste antigos mostram a saída
      em português da época.
- [x] **AtfwUI traduz os textos do serviço** (2026-12-19): regras de fábrica pela `builtinKey`; avisos por
      `warningItems` (código + parâmetros) e erros por `key`/`args`, com o texto em inglês como reserva
      (`AtfwUI/Localization/ServiceText.cs`, SPEC 8). O `atfw.exe` segue em inglês. Conferido na VM: regras de fábrica em
      português e espanhol; aviso de executável alterado em português (com serviço antigo, cai no inglês).
- [x] **Retenção do registro de bloqueios** (2026-12-19): fica em 100.000 eventos; novo comando `clearEvents`
      (exige administrador) e botão **Limpar registros** na aba Bloqueios da AtfwUI (apaga e compacta o banco). Conferido
      na VM: aba vazia e `Blocks logged: 0`.
- [x] AtfwUI: aviso só para saída; bloqueios de entrada só na aba Bloqueios — **fica assim** (decisão de
      2026-12-19).
- [x] `atfw test-run` depois de um `atfw panic`: não mostra aviso ao sair (confirmado no teste da M7a).
- [x] **ICMPv6** (2026-12-20): a regra essencial fica nos tipos 1, 2, 3, 4, 133–137; o MLD (130–132 e 143)
      fica bloqueado — bloqueia tudo e o usuário libera, criando uma regra `icmpv6` com esses tipos.
- [x] **Serviços sem SID próprio** (2026-12-20): `svc:<serviço>` de um serviço com `SERVICE_SID_TYPE_NONE` libera o
      `svchost.exe` inteiro naquele protocolo/porta (sem a condição de usuário), com o aviso `service_no_sid`
      (traduzido na AtfwUI). Para depois: ligar o SID do serviço (`sc sidtype ... unrestricted`), reiniciar o serviço
      pela AtfwUI e desfazer na desinstalação. Conferido na VM: `atfw allow svc:Themes udp 123` mostra o aviso
      (também no `atfw status`) e o W32Time (outro serviço) passa a sincronizar pelo UDP 123; sem a regra, bloqueado.
- [x] **Nomes novos** (2026-12-20): `fw.exe` → `atfw.exe`, `FwService` → `AtfwService` (projeto, executável,
      serviço do Windows e pipe `\\.\pipe\AtfwService`), `FwUI` → `AtfwUI`, `FwCli`/`FwCommon`/`FwTests` →
      `AtfwCli`/`AtfwCommon`/`AtfwTests`. Código interno (`namespace fw`, pasta `fwcommon/`) sem mudança. A AtfwUI lê
      o idioma da chave antiga se a nova não existe e corrige o início com o Windows para o executável novo. Os
      roteiros `TESTE-M*.md` ficam com os nomes da época. Na máquina já instalada: `FwService.exe uninstall` (o
      antigo) e depois `AtfwService.exe install`; o banco fica. Conferido na VM: migração feita assim (regras mantidas,
      20 permissões), DNS pelo Dnscache responde, AtfwUI conectada (ícone azul), popup de bloqueio e idioma
      (português) lido da chave antiga.
- [ ] **Distribuição** (discutida em 2026-12-20): instalador **feito com Inno Setup 7** (`installer\atfw.iss`,
      gerado por `installer\build.ps1`; idioma, splash, arte própria, modo escuro, PATH, bloqueio de downgrade),
      **aguardando o teste na VM** ([TESTE-INSTALADOR.md](TESTE-INSTALADOR.md)). Manual do usuário em inglês,
      português e espanhol (`docs/manual/*.md`), instalado em HTML (`tools\manual\build-manual.ps1`), com atalho
      no menu Iniciar e "Manual do usuário" na AtfwUI (menu da bandeja e aba Status). Em aberto: assinatura
      digital, AtfwUI autocontida ou não, build das versões. Requisitos e decisões em aberto em
      [DISTRIBUICAO.md](DISTRIBUICAO.md).
- [x] **Avisos menos repetitivos** (2026-12-20, conferido na VM com o Edge): o Edge sem regra gerava
      vários avisos, e outros depois de liberar. Agora: (1) depois de uma regra para o programa, os bloqueios
      dele anteriores à regra (na fila ou atrasados) são descartados; (2) o aviso junta as tentativas
      distintas e o assistente parte da mais útil (web antes de DNS), com "Também liberar DNS (UDP 53)" à
      parte; (3) destinos multicast/broadcast (mDNS, SSDP, LLMNR) não geram aviso (continuam bloqueados).
- [x] **Quem é o programa** (2026-12-20, conferido na VM): o aviso, o assistente e a aba
      Bloqueios mostram a descrição e a empresa do executável ("Background Task Host · Microsoft Corporation").
      Só informativo; o texto vem do arquivo e não é verificado. Próximos candidatos discutidos: app por trás
      de hospedeiros (backgroundTaskHost, pelo pacote do app no WFP) e consultar as regras do Firewall do
      Windows como referência.
- [ ] **Bloqueio total** (2026-12-26, SPEC 5.8): **Bloquear tudo** / **Voltar ao normal** na AtfwUI (janela e
      bandeja), atalho global (padrão `Ctrl+Alt+Shift+B`) e `atfw lockdown [off]`. Testado no host sem WFP;
      **aguardando o teste na VM** ([TESTE-BLOQUEIO-TOTAL.md](TESTE-BLOQUEIO-TOTAL.md)).
- [ ] **Liberar tudo** (2026-12-26, SPEC 5.9): na AtfwUI, com confirmação e UAC; temporário (acaba ao reiniciar).
      **Aguardando o teste na VM** (mesmo roteiro).
- [ ] **Uso real na máquina de desenvolvimento** (instalado em 2026-12-26 pelo `atfw-setup-0.0.1.exe`, liberando só pelos
      avisos). Funcionou: 27 regras ativas, programa sem regra (`curl`) barrado. Melhorias que o uso mostrou:
      (1) programas em pasta com número de versão (OneDrive, WebView2) mudam de caminho a cada atualização e perdem a
      liberação e também o "Não liberar"; (2) bloqueios de serviços (`svchost.exe`, ex.: Windows Update) não avisam:
      sugerir essas regras depois da instalação; (3) muitos avisos nos primeiros minutos (21 regras em ~3 min); (4) o Teams só
      funcionou liberando o `backgroundTaskHost.exe` (ao que parece, login da Microsoft), regra que vale para as tarefas
      em segundo plano de qualquer app: caso real para mostrar o app por trás do hospedeiro.
- [ ] Ligar o SID próprio de um serviço no Windows ao criar uma regra para ele (adiado em 2026-12-20).
- [ ] Pontos em aberto da SPEC 14: fase 2.

## Histórico das sessões

- **2026-12-13:** M0 a M4 implementadas; M1 a M3 aceitas na VM.
- **2026-12-18/19:** M4 aceita. M5 (`atfw detect`) feita e **cancelada**: a liberação passa a ser sempre
  explícita (sem detecção, sem regras HTTP/HTTPS/SSH/FTP/E-mail de fábrica). M6 dividida: M6a (lista de
  negados) e M6b (AtfwUI com aviso de bloqueio), ambas aceitas na VM. M7 dividida: M7a (`atfw panic`)
  implementada, **parou aqui, aguardando o teste na VM** ([TESTE-M7a.md](TESTE-M7a.md)); depois, M7b.
- **2026-12-19 (tarde):** AtfwUI multilíngue (inglês padrão, pt-BR, espanhol), fora das etapas. **M7a aceita**
  na VM. M7b implementada (filtros persistentes e de boot, reconciliação, `uninstall` remove os filtros,
  `test-run` recusa com o firewall instalado) e **aceita** na VM ([TESTE-M7b.md](TESTE-M7b.md)).
- **2026-12-20:** M8/M8b aceitas; troca de nomes (atfw.exe, AtfwService, AtfwUI) conferida na VM.
  Distribuição discutida ([DISTRIBUICAO.md](DISTRIBUICAO.md)); instalador com Inno Setup 7 (`7963eb2`);
  manual do usuário em 3 idiomas (`0531776`); avisos menos repetitivos (`5c60a3c`) e descrição do
  programa no aviso (`67ba756`), ambos conferidos na VM; tudo enviado ao GitHub. Na VM, o NAT do
  Default Switch do Hyper-V travou (sem rede mesmo com `atfw panic`); trocar a VM para o switch externo
  "Internet" resolveu: **antes de culpar o atfw, testar a rede com ele desligado**. Regra de ping é de
  catálogo e vem desligada (`atfw enable "Ping (IPv4)"`).

- **2026-12-26:** bloquear tudo (botão de pânico, com atalho global) e liberar tudo, aguardando o teste na VM
  (`51964e1`). Instalador gerado e atfw instalado na máquina de desenvolvimento, em uso real.
- **2026-12-26/27 (noite):** assinatura pela SignPath decidida; build no GitHub Actions (`009f292`). A primeira execução
  falhou num teste, porque o `TEMP` de lá vem com nome curto (`RUNNER~1`); corrigido em `694b721` e passou. Tag
  `v0.0.1` enviada, rascunho da Release criado. A etapa de assinatura ainda não rodou no GitHub.

## Ambiente de desenvolvimento

- Visual Studio 2026 (toolset v145), Windows SDK 10.0.26100, .NET SDK 10.
- vcpkg em `C:\vcpkg`; dependências: `sqlite3`, `nlohmann-json`.
- `git push` exige `-c http.sslBackend=schannel` nesta máquina (certificado SSL não reconhecido pelo
  OpenSSL do git). Solução permanente: `git config --global http.sslBackend schannel`.
- Testes de rede só na VM (Windows x64): copiar `bin\x64\Release\atfw.exe` e `AtfwService.exe` para `C:\fw`.
