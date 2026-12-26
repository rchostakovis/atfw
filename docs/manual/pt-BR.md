# Manual do usuário

O **atfw (Another Tiny Firewall)** é um firewall para Windows 10 e 11 (64 bits) que **bloqueia todo programa até você liberá-lo**. Nada usa a rede sem a sua permissão: você decide, programa por programa, quem pode se conectar.

> **Atenção:** logo depois da instalação, **nenhum programa chega à rede**, nem o navegador. Isso é de propósito. Leia [Primeiros passos](#primeiros-passos) antes de instalar.

## Como o atfw funciona

- **Bloqueia tudo por padrão**, nos dois sentidos: o que sai deste computador para a rede (**saída**) e o que chega da rede (**entrada**), em IPv4 e IPv6.
- **Só passa o que uma regra libera.** Uma regra diz qual programa pode usar a rede, com qual protocolo (TCP, UDP, ICMP) e em quais portas; pode também limitar os endereços.
- **Reconhece cada programa pelo conteúdo do arquivo** (a impressão digital SHA-256), não só pelo nome. Se o arquivo mudar, por uma atualização ou por adulteração, a liberação deixa de valer e o atfw pergunta de novo.
- **Avisa quando bloqueia** um programa, e você libera ou nega ali mesmo.
- Respostas a conexões que este computador abriu passam automaticamente: liberar a saída do navegador já basta para as páginas chegarem.
- Funciona **junto com o Firewall do Windows**, que continua ligado. Uma conexão só passa se os dois permitirem.

O atfw tem três partes:

| Parte | O que faz |
|---|---|
| **AtfwService** | Serviço do Windows que aplica as regras. Roda o tempo todo, sem janela. |
| **AtfwUI** | O ícone na área de notificação, os avisos de bloqueio e a janela de regras. |
| **atfw.exe** | A linha de comando, para administração e para emergências. |

## Requisitos

- Windows 10 ou 11, 64 bits (x64).
- Uma conta de **administrador** para instalar e para criar ou alterar regras.

## Instalação

1. Rode o instalador `atfw-setup-<versão>.exe` e confirme o pedido de permissão do Windows (UAC).
2. Escolha o idioma. O idioma escolhido também vira o idioma da AtfwUI.
3. Leia a licença (GNU GPL v3) e aceite.
4. Escolha as tarefas:
   - **Iniciar a AtfwUI com o Windows**: recomendado, porque é ela que mostra os avisos de bloqueio.
   - **Adicionar o atfw.exe ao PATH**: permite digitar `atfw` em qualquer prompt.
   - **Criar um atalho na área de trabalho**.
5. Leia o aviso **Antes de instalar** e clique em **Instalar**.
6. No fim, deixe marcado **Abrir a AtfwUI**.

O atfw é instalado em `C:\Program Files\atfw`. Não é possível escolher outra pasta: em `Program Files` só administradores podem alterar os arquivos, o que protege o firewall.

## Primeiros passos

Assim que a instalação termina, tudo fica bloqueado. Para voltar a usar a rede, libere os programas que você usa, um de cada vez:

1. Abra o navegador e tente abrir um site.
2. Aparece o aviso **Conexão bloqueada** no canto da tela, com o nome do programa e o que ele tentou fazer.
3. Clique em **Liberar…**. Abre o assistente de regra, já preenchido com uma sugestão. Para um navegador: TCP, portas 80 e 443, e a opção **Também liberar UDP 443 (HTTP/3, QUIC)** marcada. Se o navegador também tentou consultar o DNS direto, aparece marcada a opção **Também liberar DNS (UDP 53)**.
4. Clique em **Liberar** e confirme o pedido de permissão do Windows (UAC).
5. Recarregue a página.

Repita com os outros programas que usam a internet: e-mail, mensageiros, jogos, sincronização de arquivos. Cada um gera o seu aviso na primeira vez que tenta se conectar.

> **Dica:** nos primeiros dias, abra seus programas habituais um a um e libere o que aparecer. Depois disso os avisos ficam raros.

O que já funciona sem fazer nada: o próprio computador (loopback), a obtenção de endereço na rede (DHCP, DHCPv6, ICMPv6) e a resolução de nomes (DNS). Veja [Regras que vêm com o atfw](#regras-que-vêm-com-o-atfw).

## O ícone na área de notificação

O ícone da AtfwUI (um escudo com um muro de tijolos) fica ao lado do relógio:

- **Azul**: conectado ao serviço; o firewall está funcionando e os avisos chegam.
- **Vermelho**: tudo bloqueado por você. Veja [Bloquear tudo](#bloquear-tudo).
- **Laranja**: tudo liberado por você. Veja [Liberar tudo](#liberar-tudo).
- **Cinza**: sem conexão com o serviço. Se o serviço estiver parado, **a rede fica bloqueada**. Veja [Problemas comuns](#problemas-comuns).

Clique duas vezes no ícone para abrir a janela. Com o botão direito há **Abrir**, **Manual do usuário**, **Bloquear tudo**, **Liberar tudo…**, **Voltar ao normal** e **Sair**. Sair fecha só a AtfwUI: o firewall continua funcionando, mas você deixa de receber os avisos.

## O aviso de bloqueio

Quando um programa tenta se conectar e não há regra para ele, aparece o aviso **Conexão bloqueada**. Ele mostra o programa, a descrição e a empresa que o próprio arquivo declara (por exemplo, "Background Task Host · Microsoft Corporation"), o caminho do arquivo e o que ele tentou (por exemplo, "conectar a 203.0.113.10 (TCP 443)"). Se o programa tentou várias vezes, o aviso mostra quantas.

> **Atenção:** a descrição e a empresa são escritas por quem fez o programa e o atfw não as confere. Um programa malicioso pode se dizer "Microsoft". Na dúvida, olhe o caminho do arquivo: os programas do Windows ficam em `C:\Windows`. Se tentou destinos diferentes, mostra todos, por exemplo "Tentou: TCP 443, UDP 443, UDP 53." O assistente aberto por **Liberar…** parte da tentativa mais útil (a web vem antes do DNS) e oferece as outras como opções.

Depois de liberar, os bloqueios desse programa que ocorreram antes da regra não geram outro aviso. Se o programa tentar um destino que a regra não cobre, aparece um aviso novo.

| Botão | O que faz |
|---|---|
| **Liberar…** | Abre o assistente para criar uma regra para o programa. |
| **Não liberar** | O programa continua bloqueado e **não gera mais avisos**. Ele vai para a lista **Programas negados**, de onde você pode tirá-lo depois. |
| **Decidir depois** | Fecha o aviso. O mesmo programa não gera outro aviso por 30 minutos. |

Se vários programas forem bloqueados ao mesmo tempo, aparece um aviso por vez, com a indicação "+N aguardando".

Nem todo bloqueio gera aviso. Não geram:

- conexões de **entrada** (vindas da rede);
- **serviços do Windows** que rodam dentro do `svchost.exe` e o processo **System**: veja [Serviços do Windows](#serviços-do-windows);
- programas da lista **Programas negados**;
- conexões para endereços de **multicast ou broadcast** (descoberta de aparelhos na rede local, como mDNS, SSDP e LLMNR). Elas continuam bloqueadas; só não geram aviso.

Todos os bloqueios, com ou sem aviso, aparecem na aba **Bloqueios**. Para desligar os avisos, desmarque **Mostrar avisos de bloqueio** na aba **Status**.

## A janela da AtfwUI

### Regras

Todas as regras, com nome, direção, protocolo, portas e programas. A coluna **Ativa** mostra se a regra está valendo. As regras são de quatro tipos:

| Tipo | O que são |
|---|---|
| **Sistema** | O básico para a rede funcionar (loopback, DHCP, ICMPv6). Desativar uma delas pode cortar a rede, por isso o atfw pergunta antes. |
| **Padrão** | Vêm ligadas (DNS). |
| **Catálogo** | Prontas, mas desligadas: ligue só se precisar. |
| **Usuário** | As que você criou. |

Botões: **Ativar / desativar**, **Nova regra…**, **Alterar…** e **Excluir**. As regras que vêm com o atfw (Sistema, Padrão e Catálogo) só podem ser ativadas ou desativadas, não alteradas nem excluídas.

### Programas negados

Os programas que receberam **Não liberar**. Eles continuam bloqueados e não geram avisos. A lista mostra quando cada um foi negado e quantos bloqueios teve desde então.

- **Liberar…** abre o assistente para criar uma regra para o programa; ao salvar, ele sai da lista.
- **Remover da lista** faz o próximo bloqueio voltar a gerar aviso, sem liberar o programa.

### Bloqueios

O registro das conexões bloqueadas, agrupadas por programa e destino, com a descrição do programa, quantas vezes aconteceram e quando foi a última. Selecione uma linha e clique em **Permitir…** para criar uma regra a partir dela, ou em **Não liberar** para negar o programa. **Limpar registros** apaga o registro de bloqueios; as regras e os programas negados não mudam.

### Status

O estado do serviço (rodando ou parado, versão), quantas regras estão ativas, quantos filtros estão aplicados no Windows e os avisos do serviço. Aqui também ficam as opções:

- **Mostrar avisos de bloqueio (Liberar / Não liberar)**;
- **Iniciar com o Windows (na bandeja), para este usuário**;
- **Idioma**: English, Português (Brasil) ou Español;
- **Atalho para bloquear tudo**.

## Bloquear tudo

Se algo parecer errado (um programa suspeito, um possível vírus), corte a rede de **todos** os programas de uma vez, inclusive os liberados:

- pressione **Ctrl+Alt+Shift+B**, em qualquer programa; ou
- clique em **Bloquear tudo**, no topo da janela da AtfwUI ou no menu do ícone (botão direito).

O bloqueio vale na hora, sem pedir permissão. O ícone fica vermelho e os avisos de bloqueio param; o que for bloqueado continua aparecendo na aba **Bloqueios**. Só o tráfego dentro do próprio computador continua.

Para voltar, clique em **Voltar ao normal** e confirme o pedido de permissão do Windows (UAC). Suas regras não são apagadas e voltam a valer como antes. O bloqueio **continua depois de reiniciar** o computador, até você voltar ao normal.

O atalho só bloqueia, nunca libera, e só funciona com a AtfwUI aberta (o ícone ao lado do relógio). Para trocá-lo ou desligá-lo, use **Atalho para bloquear tudo** na aba **Status**.

## Liberar tudo

Para descobrir se é o atfw que está atrapalhando algum programa, ou para resolver algo rápido, você pode liberar tudo por um tempo: clique em **Liberar tudo…**, no topo da janela da AtfwUI ou no menu do ícone, confirme e aceite o pedido de permissão do Windows (UAC).

> **Atenção:** com tudo liberado, **o atfw não protege o computador**: qualquer programa, até um malicioso, usa a rede sem regra e sem avisos. Só o Firewall do Windows continua valendo. Use pelo menor tempo possível.

O ícone fica laranja. Para voltar, clique em **Voltar ao normal**; suas regras voltam a valer como antes. Se você esquecer, o atfw volta ao normal sozinho quando o computador reiniciar. O atalho de [Bloquear tudo](#bloquear-tudo) funciona também com tudo liberado.

## Criar e alterar regras

O assistente de regra abre por **Liberar…** no aviso, por **Permitir…** na aba Bloqueios e por **Nova regra…** ou **Alterar…** na aba Regras.

| Campo | O que significa |
|---|---|
| **Nome** | Um nome para você reconhecer a regra. |
| **Programa** | **Arquivo (.exe)**: um programa específico (recomendado). **Serviço do Windows**: o nome curto do serviço, por exemplo `wuauserv`. **Qualquer programa**: desencorajado, porque qualquer programa, inclusive um malware, poderia usar a regra. |
| **Direção** | **Saída** (este computador → rede), **Entrada** (rede → este computador) ou **Ambas**. |
| **Protocolo** | TCP, UDP, TCP e UDP, ICMP, ICMPv6 ou Qualquer. |
| **Portas remotas** | Para saída: as portas do servidor (por exemplo `443`). |
| **Portas locais** | Para entrada: as portas deste computador que recebem a conexão. |
| **Tipos ICMP** | Para ICMP e ICMPv6: os tipos de mensagem (por exemplo `8` para ping). |
| **Endereços remotos** | Opcional: limita a regra a certos endereços. |

Formatos aceitos:

- Portas: `443`, `80, 443` ou `1024-65535`. Vazio = qualquer porta.
- Endereços: `192.168.1.10`, `10.0.0.0/8` ou `2001:db8::/32`, separados por vírgula. Vazio = qualquer endereço.

Para salvar, o Windows pede permissão de administrador (UAC). Negar um programa (**Não liberar**) e tirá-lo da lista de negados não pedem.

## Regras que vêm com o atfw

Ligadas desde a instalação:

| Regra | Tipo | O que libera |
|---|---|---|
| Loopback | Sistema | Tráfego dentro do próprio computador (127.0.0.1, ::1). |
| DHCP (saída e entrada) | Sistema | Obter um endereço IPv4 na rede. |
| DHCPv6 | Sistema | Obter um endereço IPv6 na rede. |
| ICMPv6 essencial | Sistema | Mensagens de erro e descoberta de vizinhos; o IPv6 não funciona sem elas. |
| DNS | Padrão | Resolução de nomes pelo cliente DNS do Windows (serviço Dnscache). |

Do catálogo, desligadas até você ligá-las na aba Regras:

| Regra | O que libera |
|---|---|
| NTP (hora) | Acertar o relógio pelo serviço Horário do Windows (UDP 123). |
| Ping (IPv4) e Ping (IPv6) | Usar o comando `ping`. |
| Área de Trabalho Remota | Aceitar conexões de Área de Trabalho Remota a este computador (TCP 3389). |
| Servidor SSH | Aceitar conexões SSH (OpenSSH Server, TCP 22). |
| Compartilhamento de arquivos (SMB) | Aceitar acesso às pastas compartilhadas deste computador (TCP 445). |

Nenhum programa vem liberado: nem o navegador, nem o Windows Update.

## Quando um programa é atualizado

O atfw guarda a impressão digital (SHA-256) de cada programa liberado e vigia o arquivo. Quando ele muda, por exemplo numa atualização do navegador:

- o programa sai da regra (se era o único programa da regra, a regra é excluída);
- na próxima tentativa de conexão, aparece de novo o aviso de bloqueio;
- é só liberar outra vez.

Isso impede que um programa adulterado aproveite a liberação do original. Mover um programa para outra pasta também conta como um programa diferente.

Navegadores e outros programas que se atualizam sozinhos vão pedir liberação de novo depois de cada atualização.

## Serviços do Windows

Muitos serviços do Windows rodam dentro do mesmo programa, o `svchost.exe`. Os bloqueios deles **não geram aviso** (seriam muitos e pouco claros), mas aparecem na aba **Bloqueios**.

Para liberar um serviço, crie uma regra com **Programa: Serviço do Windows** e o nome curto do serviço. Alguns exemplos:

| Para | Serviços |
|---|---|
| Windows Update | `wuauserv`, `BITS` e `DoSvc` (Otimização de Entrega) |
| Relógio | `W32Time`: basta ligar a regra **NTP (hora)** do catálogo |

Para descobrir o nome de um serviço, abra o **Gerenciador de Tarefas**, aba **Serviços**: a primeira coluna é o nome curto.

Alguns serviços não têm identidade própria no Windows. Para eles, a regra libera **qualquer** serviço do `svchost.exe` naquele protocolo e porta, e o atfw mostra um aviso na aba Status.

## Linha de comando

O `atfw.exe` faz pela linha de comando o mesmo que a AtfwUI. Se você marcou a tarefa do PATH na instalação, digite `atfw` em qualquer prompt; senão, use o caminho completo: `"C:\Program Files\atfw\atfw.exe"`.

| Comando | O que faz |
|---|---|
| `atfw status` | Estado do serviço, regras ativas e filtros. |
| `atfw list` | Regras ativas (`--all`: todas, com o SHA-256 de cada programa). |
| `atfw events` | Últimos bloqueios (`--last 100`, `--follow` para acompanhar). |
| `atfw allow <programa> <protocolo> <portas>` | Cria uma regra. Opções: `--in` (entrada), `--remote <endereços>`, `--name <nome>`. |
| `atfw enable <id ou nome>` | Ativa uma regra. |
| `atfw disable <id ou nome>` | Desativa uma regra. |
| `atfw delete <id ou nome>` | Exclui uma regra criada por você. |
| `atfw deny <programa>` | Nega um programa (sem avisos). |
| `atfw undeny <programa>` | Tira um programa da lista de negados. |
| `atfw denied` | Lista os programas negados. |
| `atfw lockdown` | Bloqueia tudo, até os programas liberados. Veja [Bloquear tudo](#bloquear-tudo). |
| `atfw lockdown off` | Volta ao normal. |
| `atfw panic` | Emergência: desliga o firewall. Veja abaixo. |
| `atfw version` | Versões do programa. |
| `atfw help` | Todas as opções. |

No `allow`, o programa pode ser o caminho de um `.exe`, `svc:<serviço>` (um serviço do Windows), `system` (o processo System) ou `any` (qualquer programa). Exemplos:

```
atfw allow "C:\Program Files\Mozilla Firefox\firefox.exe" tcp 80,443
atfw allow svc:wuauserv tcp 80,443
atfw enable "Ping (IPv4)"
```

Os comandos que alteram regras (`allow`, `enable`, `disable`, `delete`), o `lockdown off` e o `panic` exigem um prompt **de administrador** (botão direito em "Prompt de Comando" → **Executar como administrador**). Os de consulta o `deny`/`undeny` e o `lockdown` funcionam num prompt comum.

## Emergência: o computador ficou sem rede

Se o ícone estiver vermelho, clique em **Voltar ao normal**. Se nada consegue se conectar e você não consegue resolver pela AtfwUI, desligue o firewall. Num prompt **de administrador**:

```
"C:\Program Files\atfw\atfw.exe" panic
```

Isso para o serviço, impede que ele volte sozinho e remove todos os filtros do atfw. A rede volta na hora. As regras não são apagadas.

Para ligar o firewall de novo, também num prompt de administrador:

```
sc config AtfwService start= auto
sc start AtfwService
```

> **Atenção:** parar o serviço (por exemplo com `sc stop AtfwService`) **não** desliga o firewall: com o serviço parado, **tudo fica bloqueado**, porque ninguém confere os programas. Para desligar, use sempre o `atfw panic`.

## Atualizar e desinstalar

**Atualizar:** rode o instalador da versão nova. As regras, os programas negados e as opções são mantidos. Durante a troca dos arquivos a rede fica bloqueada por alguns segundos. O instalador não instala uma versão mais antiga por cima de uma mais nova.

**Desinstalar:** em **Configurações → Aplicativos**, escolha **Another Tiny Firewall** → **Desinstalar**. A desinstalação remove o serviço e todos os filtros, e a rede volta ao normal. No fim, ela pergunta se deve apagar também as regras e os registros: responda **Não** para mantê-los numa reinstalação futura.

## Onde ficam os dados

| Arquivo | Conteúdo |
|---|---|
| `C:\ProgramData\atfw\atfw.db` | Regras, programas negados, registro de bloqueios e configurações. |
| `C:\ProgramData\atfw\service.log` | Registro do serviço, útil para diagnosticar problemas. |

A pasta só pode ser acessada pelo Windows (SYSTEM) e por administradores.

## Problemas comuns

**O ícone está cinza.** A AtfwUI não está conectada ao serviço. Abra a aba **Status**: se o serviço não estiver rodando, a rede está bloqueada. Num prompt de administrador, rode `sc start AtfwService`. Se ele não iniciar, veja o `service.log` e, se precisar da rede, use o `atfw panic`.

**Liberei o programa e ele continua bloqueado.** Veja a aba **Bloqueios**: provavelmente ele usa outro protocolo ou outra porta. Altere a regra ou crie outra a partir do bloqueio com **Permitir…**. Navegadores também usam UDP 443 (QUIC).

**Um programa voltou a ser bloqueado do nada.** Ele foi atualizado e o arquivo mudou. Libere de novo. Veja [Quando um programa é atualizado](#quando-um-programa-é-atualizado).

**Não aparece aviso para um programa.** Ele pode estar em **Programas negados**, ser um serviço do Windows (`svchost.exe`), ou os avisos podem estar desligados na aba **Status**. Também não há aviso para conexões de entrada. Em todos os casos, o bloqueio aparece na aba **Bloqueios**.

**O Windows Update não funciona.** Libere os serviços `wuauserv`, `BITS` e `DoSvc`. Veja [Serviços do Windows](#serviços-do-windows).

**O ping não funciona.** Ligue a regra **Ping (IPv4)** ou **Ping (IPv6)** do catálogo.

**O relógio do Windows não acerta a hora.** Ligue a regra **NTP (hora)** do catálogo.

**Quero desligar o firewall por um tempo.** Use [Liberar tudo](#liberar-tudo), que volta ao normal sozinho ao reiniciar. Para desligar o firewall por completo, use o `atfw panic` e, para ligar de novo, os comandos de [Emergência](#emergência-o-computador-ficou-sem-rede).

## Licença

O atfw é software livre, distribuído sob a licença **GNU GPL v3**. O texto da licença está em `C:\Program Files\atfw\LICENSE.txt`.

Código-fonte, novidades e relato de problemas: <https://github.com/rchostakovis/atfw>
