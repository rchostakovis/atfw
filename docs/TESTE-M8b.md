# Roteiro de teste — M8b (permissões só com o serviço rodando)

> **Somente em máquina virtual**, com checkpoint antes de começar. Fazer **um passo de cada vez**.
> A partir desta etapa, **com o serviço parado nada sai** (nem DNS). Para recuperar a rede: iniciar o
> serviço ou `fw panic`.

**Critério de aceite (SPEC 11, M8b):** serviço parado ou do boot até ele subir: nada sai (nem DNS);
serviço rodando: as regras valem; `fw panic` restaura a rede.

O que mudou: as permissões ficam numa sessão **dinâmica** do serviço (somem quando ele para ou cai); o
nega-tudo continua persistente e de boot. Motivo: sem o serviço ninguém confere o hash dos executáveis
(M8). Versões antigas deixaram permissões persistentes na WFP: a primeira reconciliação as apaga.

Prompts: **A** como administrador; **B** comum.

## Preparação (A)

```
cd C:\fw
sc stop FwService
```
Feche a FwUI pela bandeja. Copie para `C:\fw`: `bin\x64\Release\fw.exe`, `bin\x64\Release\FwService.exe`
e `bin\x64\Release\FwUI-publish\FwUI.exe`.
```
sc start FwService
fw.exe status
```
Esperado: `WFP filters: 4 block (persistent) + N permit (while the service runs); 4 boot-time`. Abra a FwUI.

## 1. Serviço rodando: as regras valem (B)

`powershell -c "Resolve-DnsName example.com"` → **funciona**; o Edge abre https://example.com.

## 2. Serviço parado: nada sai

No **A**: `sc stop FwService` e `fw.exe status`. Esperado: `stopped` e
`Firewall filters in WFP: 4 persistent, 4 boot-time: the network is BLOCKED.`

No **B**: `powershell -c "Resolve-DnsName example.com"` → **falha**; o Edge **não** abre a página.
A FwUI fica na bandeja sem conexão (aba Status: a rede fica bloqueada até o serviço voltar).

## 3. Serviço volta: as regras voltam (A, depois B)

No **A**: `sc start FwService`. No **B**: o DNS e o Edge **funcionam** de novo.

## 4. Reinício sem o serviço (A)

```
sc config FwService start= demand
shutdown /r /t 0
```
Depois do login, no **B**: `powershell -c "Resolve-DnsName example.com"` → **falha** (nada sai).
No **A**:
```
cd C:\fw
sc config FwService start= auto
sc start FwService
```
No **B**: o DNS **funciona**.

## 5. `fw panic` restaura a rede (A)

```
fw.exe panic
```
No **B**: `curl.exe -m 10 -I http://example.com:8080` → **sem** `Bad access`. Para proteger de novo:
`sc config FwService start= auto` e `sc start FwService`.

## O que anotar

- A saída do `fw.exe status` na preparação e no passo 2.
- Qualquer passo com resultado diferente do esperado.

## Resultado — 2026-12-19: M8b aceita

| Passo | Resultado |
|---|---|
| Preparação | `4 block (persistent) + 22 permit (while the service runs); 4 boot-time`; ícone da bandeja azul |
| 1. Serviço rodando | DNS responde, Edge carrega |
| 2. Serviço parado | `status`: `4 persistent, 4 boot-time: the network is BLOCKED`; DNS falha, Edge não carrega, ícone cinza |
| 3. Serviço volta | DNS e Edge funcionam, ícone azul |
| 4. Reinício sem o serviço | DNS falha |
| 5. Serviço religado | DNS responde |
| 6. `fw panic` | removeu só os 8 nega-tudo (nenhuma permissão restava); `curl` na 8080 deu timeout, sem `Bad access` |

Observação: os nega-tudo ainda tinham o nome antigo em português (`atfw: nega tudo`), criados antes da tradução:
a reconciliação mantém os de chave fixa sem conferir o nome. Recriados em inglês depois do panic.
