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
| ~~M5~~ — detecção de programas | ❌ cancelada (2026-12-18) | `f572cca`, revertido | — |
| **M6a** — programas negados (serviço + CLI) | 🟡 **implementada, falta testar na VM** | — | [TESTE-M6a.md](TESTE-M6a.md) |
| M6b — interface WPF + aviso de bloqueio | ⬜ | | |
| M7 — persistência, filtro de boot, `fw panic` | ⬜ | | |
| M8 — caminhos graváveis/versionados, assinatura | ⬜ | | |

## Próximo passo

1. Rodar o roteiro [TESTE-M6a.md](TESTE-M6a.md) na VM (copiar `fw.exe` **e** `FwService.exe`).
   O roteiro testa a migração do banco antigo e depois o apaga (o banco antigo ainda tem as regras
   HTTP/HTTPS/SSH/FTP/E-mail; um banco novo tem só as 12 atuais).
2. Registrar o resultado no fim do TESTE-M6a.md e seguir para a M6b (FwUI).

## O que existe hoje

- **Banco**: schema **v2** (M6a: tabela `denied_programs`; migração automática do v1).
- **FwCommon** (lib): GUIDs do provider/sublayer; RAII da WFP (engine, transação); modelo de regra
  e conversão texto/JSON; tradução regra → filtros (app id, serviço por SID, portas, endereços, ICMP);
  banco SQLite (schema v1, regras padrão da tabela 7.1, eventos); monitor de eventos de rede;
  cliente do named pipe.
- **FwService**: serviço Windows (`install`, `uninstall`, `console`); dono da WFP e do banco;
  pipe `\\.\pipe\FwService` com autorização por token; log em `%ProgramData%\Firewall\service.log`.
- **FwCli** (`fw.exe`): `status`, `list`, `enable`, `disable`, `allow`, `delete`, `events [--follow]`, `deny`, `undeny`, `denied`,
  `test-run` (modo de teste sem serviço), `version`.
- **FwTests**: testes de unidade sem administrador nem WFP (237 verificações).
- **FwUI**: só a janela provisória (WPF, .NET 10).

## Decisões tomadas

| Assunto | Decisão | Por quê |
|---|---|---|
| Interface | **WPF** | mais simples de distribuir que WinUI 3 (sem MSIX) |
| Autorização do pipe | leitura para usuários autenticados; alteração só com **admin elevado** | malware como usuário comum não consegue se liberar (SPEC 8) |
| Programas da regra | tabela `rule_programs` (vários por regra) em vez de campos na `rules` | um programa e seu atualizador, por exemplo; sugerido na SPEC 6.1 |
| Regra sem programa | **não gera filtro** (nunca vira "qualquer programa") | evitar liberar tudo por acidente |
| Liberação de programas | **sempre explícita** (2026-12-18): sem detecção automática; sem regras HTTP/HTTPS/SSH/FTP/E-mail de fábrica; o usuário é avisado do bloqueio e decide | nada sai sem o usuário saber; M5 cancelada |
| "Não liberar" no aviso | **para sempre** (lista de programas negados no banco); a interface lista os negados e permite liberar depois | decisão do usuário em 2026-12-18 |
| Filtros | um filtro por programa e por camada | identificar a regra/programa no evento |
| Serviço do Windows | `svchost.exe` + `ALE_USER_ID` com SID do serviço | validado na VM com Dnscache e Dhcp |
| Alvo mínimo | **Windows 10 1809** (`NTDDI_WIN10_RS5`) | exigido por `FwpmNetEventSubscribe4` |
| Runtime C++ | **estático** (`/MT`, triplet `x64-windows-static`) | um `msvcp140.dll` antigo na VM derrubava o `fw.exe` (M3) |
| vcpkg | clone git (`VCPKG_ROOT` ou `C:\vcpkg`) com `builtin-baseline` | o vcpkg do VS não é clone e o git da máquina tem erro de SSL |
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
