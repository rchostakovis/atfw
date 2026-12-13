# Roteiro de teste — M1 (`fw test-run`)

> Execute **somente em máquina virtual** (Hyper-V), com **checkpoint** feito antes.
> Use a sessão do console do Hyper-V (conexão de VM / sessão avançada), não RDP nem SSH:
> conexões de entrada para a VM ficam bloqueadas enquanto o `test-run` está ativo.

## Preparação

1. Copie `bin\x64\Release\fw.exe` para a VM (por exemplo, `C:\atfw\fw.exe`).
2. Abra um **PowerShell como administrador** na VM.
3. Confira os filtros sem aplicar nada:
   ```
   C:\atfw\fw.exe test-run --dry-run
   ```

## Execução

Primeira vez: use um timeout como rede de segurança (a sessão termina sozinha):

```
C:\atfw\fw.exe test-run --timeout 300
```

Responda `s` à confirmação. A saída lista os filtros criados com seus `filterId`.

## Verificações (em OUTRO PowerShell, com o test-run ativo)

| Teste | Comando | Esperado |
|---|---|---|
| DNS | `nslookup example.com` | resolve |
| HTTP | `curl.exe -I http://example.com` | responde |
| HTTPS | `curl.exe -I https://example.com` | responde |
| Navegador | abrir um site no Edge | carrega (inclusive HTTP/3) |
| Porta não liberada | `curl.exe -m 10 telnet://portquiz.net:8080` | **falha** (timeout ou recusa) |
| Porta não liberada | `Test-NetConnection portquiz.net -Port 8080` | `TcpTestSucceeded : False` |
| Loopback | `Test-NetConnection 127.0.0.1 -Port 135` | `True` |
| DHCP v4 | `ipconfig /release; ipconfig /renew` | obtém IP |
| DHCP v6 | `ipconfig /renew6` | obtém IPv6 (se a rede tiver DHCPv6) |
| Filtros ativos | `netsh wfp show filters file=- \| Select-String "atfw"` | aparecem os filtros "atfw: ..." |
| Entrada | de outra máquina: `Test-NetConnection <ip-da-vm> -Port 3389` (com RDP habilitado na VM) | `False` |

## Encerramento

1. Pressione **Ctrl+C** na janela do test-run (ou aguarde o timeout).
   A saída deve terminar com `Filtros removidos.`
2. Confirme que nada ficou para trás:
   ```
   netsh wfp show filters file=- | Select-String "atfw"
   ```
   **Não deve aparecer nada.** Também pode procurar pelo GUID do provider:
   `552d98ee-1224-4339-a7e6-84d5be1fcd43`.
3. Repita o `curl` para a porta 8080: deve voltar a funcionar.

## Se a rede não voltar

A sessão é dinâmica: matar o processo `fw.exe` (Gerenciador de Tarefas) remove todos os filtros.
Em último caso, volte o checkpoint da VM.

## O que anotar

- Saída completa do `test-run` (lista de filtros).
- Qualquer verificação que deu diferente do esperado — principalmente DHCP/DHCPv6 e ICMPv6
  (pontos em aberto da SPEC, seção 14).

## Resultado — 2026-12-13

**M1 aceita.** VM Windows x64, `fw.exe test-run --timeout 300`:

- 24 filtros criados numa transação (IDs 68063–68086).
- `nslookup`, `curl` HTTP e HTTPS: funcionaram.
- `Test-NetConnection portquiz.net -Port 8080`: `False` com o firewall ativo e `True` depois de encerrar
  (controle: o bloqueio era do atfw, não da rede).
- Ping (ICMPv4 echo) bloqueado, como esperado.
- Após encerrar, `netsh wfp show filters` não mostrou nenhum filtro "atfw".
