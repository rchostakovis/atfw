# Progresso do projeto

Registro do que foi feito, das decisões tomadas e do que falta. Atualizado em **2026-12-18**.

## Situação das etapas (SPEC seção 11)

| Etapa | Situação | Commit | Teste em VM |
|---|---|---|---|
| **M0** — solução, projetos, vcpkg | ✅ concluída | `1502cde` | — (compila em x64 Debug/Release) |
| **M1** — `fw test-run`, nega-tudo + regras fixas | ✅ aceita | `b11b89d` | [TESTE-M1.md](TESTE-M1.md) |
| **M2** — regras no SQLite, por programa e por serviço | ✅ aceita | `b7ec2fd` | [TESTE-M2.md](TESTE-M2.md) |
| **M3** — registro de bloqueios (eventos de rede) | ✅ aceita | `c2ae4a0`, `2e88379` | [TESTE-M3.md](TESTE-M3.md) |
| **M4** — serviço Windows + named pipe + CLI | ✅ aceita | `ad0905d` | [TESTE-M4.md](TESTE-M4.md) |
| **M5** — detecção de programas (`fw detect`) | 🟡 **implementada, falta testar na VM** | — | [TESTE-M5.md](TESTE-M5.md) |
| M6 — interface WPF | ⬜ | | |
| M7 — persistência, filtro de boot, `fw panic` | ⬜ | | |
| M8 — caminhos graváveis/versionados, assinatura | ⬜ | | |

## Próximo passo

1. Rodar o roteiro [TESTE-M5.md](TESTE-M5.md) na VM (copiar `fw.exe` **e** `FwService.exe`).
2. Registrar o resultado no fim do TESTE-M5.md e seguir para a M6 (interface WPF).

## O que existe hoje

- **FwCommon** (lib): GUIDs do provider/sublayer; RAII da WFP (engine, transação); modelo de regra
  e conversão texto/JSON; tradução regra → filtros (app id, serviço por SID, portas, endereços, ICMP);
  banco SQLite (schema v1, regras padrão da tabela 7.1, eventos); monitor de eventos de rede;
  cliente do named pipe.
- **FwService**: serviço Windows (`install`, `uninstall`, `console`); dono da WFP e do banco;
  pipe `\\.\pipe\FwService` com autorização por token; log em `%ProgramData%\Firewall\service.log`.
- **FwCli** (`fw.exe`): `status`, `list`, `enable`, `disable`, `allow`, `delete`, `events [--follow]`,
  `detect`, `test-run` (modo de teste sem serviço), `version`.
- **FwTests**: testes de unidade sem administrador nem WFP (255 verificações).
- **FwUI**: só a janela provisória (WPF, .NET 10).

## Decisões tomadas

| Assunto | Decisão | Por quê |
|---|---|---|
| Interface | **WPF** | mais simples de distribuir que WinUI 3 (sem MSIX) |
| Autorização do pipe | leitura para usuários autenticados; alteração só com **admin elevado** | malware como usuário comum não consegue se liberar (SPEC 8) |
| Programas da regra | tabela `rule_programs` (vários por regra) em vez de campos na `rules` | HTTPS para vários navegadores; sugerido na SPEC 6.1 |
| Regra sem programa detectado | **não gera filtro** (nunca vira "qualquer programa") | evitar liberar tudo por acidente |
| Filtros | um filtro por programa e por camada | identificar a regra/programa no evento |
| Serviço do Windows | `svchost.exe` + `ALE_USER_ID` com SID do serviço | validado na VM com Dnscache e Dhcp |
| Alvo mínimo | **Windows 10 1809** (`NTDDI_WIN10_RS5`) | exigido por `FwpmNetEventSubscribe4` |
| Runtime C++ | **estático** (`/MT`, triplet `x64-windows-static`) | um `msvcp140.dll` antigo na VM derrubava o `fw.exe` (M3) |
| vcpkg | clone git (`VCPKG_ROOT` ou `C:\vcpkg`) com `builtin-baseline` | o vcpkg do VS não é clone e o git da máquina tem erro de SSL |
| `fw detect` | **acrescenta** os encontrados e **retira** só caminhos inexistentes; não mexe em serviço/"qualquer" nem em regras do usuário | não perder programas acrescentados à mão |
| Onde detectar | Program Files (x64/x86), `AppData\Local` de **cada perfil** (registro `ProfileList`) e App Paths do HKLM | o serviço roda como SYSTEM: `%LocalAppData%` seria o do sistema |
| Pastas com versão na detecção | componente `*` no candidato (ex.: `Opera\*\opera.exe`); `fw detect` troca o caminho velho pelo novo | o `opera.exe` da raiz é só o inicializador |
| Retenção de eventos | provisório: últimos 100.000 | SPEC 14 ainda em aberto |
| Coleta de eventos da WFP | liga se estiver desligada e restaura ao parar | é uma opção global da máquina |

## Descobertas nos testes em VM

- ICMP (ping) é atribuído ao processo **`System`**, não ao `ping.exe` → regras de ping valem para "qualquer
  programa".
- Broadcast NetBIOS (137/138) também aparece como `System`.
- Os caminhos nos eventos vêm da WFP em **minúsculas**.
- O Windows Defender roda de um caminho **com versão** (`...\Platform\4.18.26100.4-0\...`) — caso da SPEC 7.3.
- `nslookup` não usa o serviço DNS do Windows: com a regra DNS restrita ao `Dnscache`, ele é bloqueado
  (esperado); `Resolve-DnsName` funciona.

## Pendências e melhorias anotadas

- [ ] Mostrar a grafia real dos caminhos nos bloqueios (hoje em minúsculas).
- [ ] Identificar o serviço por trás de `svchost.exe` nos bloqueios (SID do evento).
- [ ] Caminhos com versão (Defender, Discord...) e pastas graváveis — M8.
- [ ] DHCP v4 também gera filtros nas camadas IPv6 (e DHCPv6 nas IPv4): inofensivo, mas dá para limitar
      por família.
- [ ] Cliente do pipe não verifica se o servidor é mesmo o serviço (ex.: PID/conta do servidor).
- [ ] Pontos em aberto da SPEC 14: lista final de ICMPv6, serviços sem SID próprio, retenção de eventos,
      idioma da interface, fase 2.

## Ambiente de desenvolvimento

- Visual Studio 2026 (toolset v145), Windows SDK 10.0.26100, .NET SDK 10.
- vcpkg em `C:\vcpkg`; dependências: `sqlite3`, `nlohmann-json`.
- `git push` exige `-c http.sslBackend=schannel` nesta máquina (certificado SSL não reconhecido pelo
  OpenSSL do git). Solução permanente: `git config --global http.sslBackend schannel`.
- Testes de rede só na VM (Windows x64): copiar `bin\x64\Release\fw.exe` e `FwService.exe` para `C:\fw`.
