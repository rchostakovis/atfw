# Roteiro de teste — M7b (filtros persistentes, de boot e reconciliação)

> **Somente em máquina virtual**, com checkpoint **antes de começar**. Use o console da VM, não RDP/SSH.
> A partir desta etapa, parar o serviço **não** libera a rede: o botão de desligar é o `fw panic`.

**Critério de aceite (SPEC 11, M7b):** depois de reiniciar a VM, a proteção vale antes do serviço subir;
parar o serviço mantém o bloqueio; `fw panic` restaura a rede.

O que mudou: o serviço cria o nega-tudo e as permissões como filtros **persistentes** (ficam com o serviço
parado e depois de reiniciar) e o nega-tudo também como filtro de **boot** (vale enquanto o Windows
inicia, até o BFE subir). Ao iniciar, e a cada alteração, o serviço **reconcilia**: mantém os nega-tudo,
apaga o resto e recria as permissões a partir do banco.

## Preparação

1. Checkpoint da VM.
2. Abra **três** prompts: **A** e **C** com "Executar como administrador"; **B** comum.
3. No **A**, pare o serviço antigo (com a versão da M7a, os filtros somem ao parar):
   ```
   cd C:\fw
   sc stop FwService
   ```
4. Copie para `C:\fw` (substituindo): `bin\x64\Release\fw.exe`, `bin\x64\Release\FwService.exe` e
   `bin\x64\Release\FwUI-publish\FwUI.exe` (feche a FwUI pela bandeja antes de substituí-la).
5. No **A**:
   ```
   sc start FwService
   fw.exe status
   ```
   Esperado: `Serviço: rodando`; `Filtros WFP (persistent): 4 de bloqueio + N de permissão; 4 de boot`,
   **sem** aviso sobre filtros de boot. Anote o N.
6. Abra a FwUI de novo (`C:\fw\FwUI.exe`). Na aba Status: `4 de bloqueio + N de permissão; 4 de boot`.

## 1. Os filtros estão na WFP (prompt A)

```
netsh wfp show boottimepolicy file=C:\fw\boot.xml
powershell -c "Select-String -Path C:\fw\boot.xml -Pattern '0ab3437d','c4517d1e','2f0ef91f','0feccca5' | ForEach-Object { $_.Line.Trim() }"
type "%ProgramData%\Firewall\service.log" | findstr /i "nega-tudo boot aviso"
```
Esperado: o `Select-String` mostra **4** linhas `<valueName>{...}</valueName>` com as chaves fixas dos
filtros de boot (`kBootBlockKeys` em `Guids.h`). A política de boot fica no formato do kernel, sem nomes:
procurar por `atfw` não acha nada. No log, as linhas de hoje:
`nega-tudo persistente: 4 filtros` e `nega-tudo de boot: 4 filtros criados`, sem `aviso: filtros de boot`.

> Se o log disser `aviso: filtros de boot não criados`, anote a mensagem inteira: a WFP recusou o filtro
> de boot na nossa sublayer, e o resto da etapa segue (a proteção começa quando o BFE sobe).

## 2. Controle com o serviço rodando (prompt B)

```
curl.exe -m 5 -I http://example.com:8080
powershell -c "Resolve-DnsName example.com"
```
Esperado: o `curl` **falha** (nenhuma regra libera); o DNS **funciona**. O Edge abre https://example.com
(regra `msedge — web` da M6b).

## 3. Serviço parado continua bloqueando

No **A**:
```
sc stop FwService
fw.exe status
```
Esperado: `Serviço: instalado, parado` e `Filtros do firewall na WFP: X persistentes, 4 de boot: CONTINUAM
valendo` (X = 4 + N; os de boot são contados à parte).

No **B**, repita o passo 2. Esperado: **o mesmo resultado** (curl falha, DNS e Edge funcionam).
A FwUI mostra na bandeja "no connection to the service" (ou "sem conexão com o serviço").

## 4. Reconciliação não duplica (prompt A)

```
sc start FwService
fw.exe status
sc stop FwService
sc start FwService
fw.exe status
```
Esperado: os dois `status` mostram **os mesmos números** do passo 5 da preparação. No log, a cada início:
`nega-tudo persistente: 4 filtros (M filtros antigos removidos)`, com M = N (as permissões são recriadas;
os nega-tudo ficam).

## 5. Alteração com o serviço rodando vale depois de parar

Use a regra do `curl` (`curl — web`, portas 80/443): com o Edge, a regra de QUIC ainda deixaria a
página carregar. No **B**, `curl.exe -m 10 -I http://example.com` → **funciona** (controle).

No **A**, ache o id da regra e desative-a:
```
fw.exe list
fw.exe disable <id da regra curl — web>
```
No **B**, repita o `curl` → **falha** (`Bad access`; se aparecer o aviso da FwUI, clique **Decidir depois**).

No **A**: `sc stop FwService`. No **B**, repita → continua **falhando**.

No **A**:
```
sc start FwService
fw.exe enable <id da regra curl — web>
```
No **B**, repita → **funciona**.

## 6. Reiniciar sem o serviço: a proteção vale sozinha

No **A**:
```
sc config FwService start= demand
shutdown /r /t 0
```
Depois do login, abra de novo os prompts **A** (administrador) e **B**:
```
cd C:\fw
fw.exe status
```
Esperado: `parado` e `... persistentes, 4 de boot: CONTINUAM valendo`.

No **B**, repita o passo 2. Esperado: curl **falha**; DNS e Edge **funcionam** (as permissões persistentes
valem sem o serviço).

No **A**, deixe o serviço como antes:
```
sc config FwService start= auto
sc start FwService
```

## 7. `fw test-run` recusa com o firewall instalado (prompt C)

```
cd C:\fw
fw.exe test-run --timeout 60 --yes
```
Esperado: `os filtros persistentes do firewall estão instalados ...` e `para usar o test-run, remova-os
antes com: fw panic`. Nada muda (`fw.exe status` no A continua `rodando`).

## 8. `fw panic` remove tudo, inclusive o boot (prompt A)

```
fw.exe panic
netsh wfp show boottimepolicy file=- | findstr /i "atfw"
fw.exe status
```
Esperado: o `panic` lista os filtros removidos (os 4 + N persistentes e os 4 de boot), para o serviço e
deixa a inicialização manual; o `netsh` não mostra nada; o `status` diz `parado` e `Nenhum filtro
persistente do firewall: a rede NÃO está protegida.`

No **B**: `curl.exe -m 10 -I http://example.com` → **funciona** (`HTTP/1.1 200 OK`).

Reinicie a VM (`shutdown /r /t 0`). Depois do login: a rede funciona e `fw.exe status` → `parado`.

## 9. Desinstalar remove os filtros; reinstalar protege de novo (prompt A)

```
cd C:\fw
sc config FwService start= auto
sc start FwService
fw.exe status
FwService.exe uninstall
fw.exe status
```
Esperado: depois do `sc start`, os filtros voltam (mesmos números). O `uninstall` mostra
`Filtros do firewall removidos da WFP: X.` e `Serviço FwService removido.`; o `status` seguinte diz
`não instalado`. No **B**, `curl.exe -m 10 -I http://example.com` → **funciona**.

Reinstale:
```
FwService.exe install
fw.exe status
```
Esperado: `rodando` com os mesmos números de antes (o banco foi mantido). No **B**,
`curl.exe -m 5 -I http://example.com:8080` → **falha**.

## O que anotar

- A saída do `fw.exe status` nos passos 3, 6 e 8, e a do `uninstall` no passo 9.
- O resultado do passo 1 (filtros de boot criados ou o aviso).
- Qualquer passo com resultado diferente do esperado.

## Resultado — 2026-12-19: M7b aceita

Todos os passos passaram na VM, feitos um de cada vez:

1. A WFP **aceitou** os 4 filtros de boot (as 4 chaves fixas estão na `boottimepolicy`); sem aviso no log.
   O `findstr "atfw"` original não achava nada: a política de boot não guarda nomes (roteiro corrigido).
2. Controle: `curl` na 8080 → `Bad access`; DNS e Edge funcionam.
3. Serviço parado: `30 persistentes, 4 de boot: CONTINUAM valendo`; mesmo bloqueio.
4. Dois reinícios do serviço: sempre `4 de bloqueio + 26 de permissão; 4 de boot`; log
   `nega-tudo persistente: 4 filtros (26 filtros antigos removidos)`.
5. Regra do `curl` desativada com o serviço rodando → bloqueado; continua bloqueado com o serviço parado;
   reativada → libera (roteiro trocado do Edge para o `curl`, por causa da regra de QUIC).
6. Reinício da VM com o serviço em manual: filtros valem sozinhos (8080 bloqueada, `curl` liberado).
7. `test-run` recusou e mandou rodar `fw panic`.
8. `panic` removeu 34 filtros (30 + 4 de boot), sublayer e provider; a `boottimepolicy` ficou sem as
   chaves; rede liberada, também depois de reiniciar.
9. `uninstall` removeu 34 filtros e o serviço; rede liberada; `install` voltou a bloquear (`Bad access`).
