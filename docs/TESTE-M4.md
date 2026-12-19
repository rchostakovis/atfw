# Roteiro de teste — M4 (serviço Windows + named pipe + CLI)

> **Somente em máquina virtual**, com checkpoint. Use o console da VM, não RDP/SSH.
> Com o serviço instalado, o firewall fica ativo **sempre**, inclusive depois de reiniciar a VM.
> Para desligar: `sc stop FwService` (prompt de administrador). Para remover: `FwService.exe uninstall`.

**Critério de aceite (SPEC 11):** `fw list/enable/disable/allow` funcionam contra o serviço;
alterações exigem administrador elevado.

## Preparação

1. Copie `bin\x64\Release\fw.exe` **e** `bin\x64\Release\FwService.exe` para `C:\fw` na VM.
2. Abra **dois** prompts:
   - **A** — "Executar como administrador" (o título começa com "Administrador:");
   - **B** — prompt comum.
3. No **A**, instale e inicie o serviço:
   ```
   cd C:\fw
   FwService.exe install
   fw.exe status
   ```
   Esperado: `Serviço FwService instalado`, `Serviço iniciado` e, no status, `Serviço: rodando`,
   `Regras: 10 ativas de 17`, `Filtros WFP: 4 de bloqueio + N de permissão`.

## 1. Proteção ativa (prompt B)

```
cd C:\fw
fw.exe status
curl.exe -m 10 -I https://example.com
```
Esperado: o status funciona sem administrador; o `curl` **falha**. O Edge continua navegando.

## 2. Leitura liberada, alteração recusada (prompt B, comum)

```
fw.exe list --all
fw.exe enable "Ping (IPv4)"
```
Esperado: a lista aparece; o `enable` é **recusado** com
`alterações exigem administrador com prompt elevado (UAC)`.

## 3. Alterações como administrador (prompt A)

```
fw.exe allow C:\Windows\System32\curl.exe tcp 443
```
Anote o id da regra criada (ex.: `Regra 18 "curl.exe tcp 443" criada e ativada.`).

No prompt B: `curl.exe -m 10 -I https://example.com` → agora **funciona**.

No prompt A (troque 18 pelo id anotado):
```
fw.exe disable 18
```
No B: o `curl` volta a **falhar**. No A:
```
fw.exe enable 18
fw.exe delete 18
```
No B: o `curl` **falha** (a regra foi excluída).

## 4. Regra do catálogo (prompt A)

```
fw.exe enable "Ping (IPv4)"
ping -n 2 8.8.8.8
fw.exe disable "Ping (IPv4)"
ping -n 2 8.8.8.8
```
Esperado: o primeiro ping **responde**, o segundo **falha**.

## 5. Bloqueios ao vivo (prompt A)

```
fw.exe events --follow
```
No B, rode `curl.exe -m 5 -I https://example.com`: a linha do bloqueio aparece no A. Ctrl+C no A para sair.
Também: `fw.exe events --last 10`.

## 6. Parar e reiniciar o serviço (prompt A)

```
sc stop FwService
netsh wfp show filters file=- | findstr atfw
```
Esperado: nada no `netsh` (sem filtros); no B o `curl` **funciona**. Depois:
```
sc start FwService
fw.exe status
```

## 7. Reinício da VM (opcional)

Reinicie a VM. Depois do login, no prompt B: `fw.exe status` → `Serviço: rodando`.
(Até a M7, a proteção só começa quando o serviço sobe — não desde o boot.)

## 8. Remoção (prompt A) — ao final

```
FwService.exe uninstall
fw.exe status
```
Esperado: `Serviço FwService removido.` e `Serviço: não instalado`. A rede volta ao normal.

## O que anotar

- Saída do `FwService.exe install` e do `fw.exe status`.
- Qualquer passo com resultado diferente do esperado.
- Se algo falhar no serviço: o log em `C:\ProgramData\Firewall\service.log`
  (no prompt A: `type C:\ProgramData\Firewall\service.log`).

## Resultado — 2026-12-18

**M4 aceita.** VM Windows x64: todos os passos do roteiro passaram, com o resultado esperado
(instalação do serviço, proteção ativa, leitura liberada e alteração recusada para usuário comum,
alterações como administrador, regra do catálogo, bloqueios ao vivo, parada/reinício do serviço e remoção).
