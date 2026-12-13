# Roteiro de teste — M2 (regras do banco, por programa e por serviço)

> **Somente em máquina virtual**, com checkpoint. Use o console da VM, não RDP/SSH.

**Critério de aceite (SPEC 11):** as regras da tabela 7.1 são carregadas do banco; HTTPS só funciona nos
navegadores listados.

## Preparação

1. Copie o novo `bin\x64\Release\fw.exe` para `C:\fw\fw.exe` na VM (substituindo o da M1).
2. Abra um prompt **como administrador** (Iniciar → `cmd` → botão direito → "Executar como administrador").
3. Crie o banco e veja as regras:
   ```
   cd C:\fw
   fw.exe list --all
   ```
   A primeira execução mostra `Banco criado com as regras padrão: C:\ProgramData\Firewall\firewall.db`.
   Confira se as regras HTTP/HTTPS listam o **msedge.exe** (e outros navegadores instalados).
4. Veja os filtros que serão criados:
   ```
   fw.exe test-run --dry-run
   ```
   Anote os `aviso:` que aparecerem (programa ou serviço não encontrado).

## Execução

No prompt de administrador:

```
fw.exe test-run --timeout 300
```

Responda `s`.

## Verificações (em outro prompt, comum, com o test-run ativo)

| Teste | Comando | Esperado | Por quê |
|---|---|---|---|
| Navegador | abrir `https://example.com` no **Edge** | **carrega** | msedge.exe está na regra HTTPS |
| curl HTTPS | `curl.exe -m 10 -I https://example.com` | **falha** | curl.exe não é navegador |
| curl HTTP | `curl.exe -m 10 -I http://example.com` | **falha** | idem |
| DNS do Windows | `powershell -c "Resolve-DnsName example.com"` | resolve | vai pelo serviço Dnscache |
| nslookup | `nslookup example.com` | **falha** (timeout) | nslookup fala direto com o servidor DNS, sem o Dnscache |
| DHCP | `ipconfig /renew` (prompt **admin**) | obtém IP | valida a regra por **serviço** (Dhcp) |

## Encerramento e controle

1. Ctrl+C (ou aguarde o timeout) → `Filtros removidos.`
2. Controle — agora deve funcionar:
   ```
   curl.exe -m 10 -I https://example.com
   nslookup example.com
   ```
3. No prompt de administrador, não deve aparecer nada:
   ```
   netsh wfp show filters file=- | findstr atfw
   ```

## O que anotar

- Saída do `fw.exe list --all` e do `test-run` (principalmente os `aviso:`).
- Qualquer resultado diferente do esperado. Em especial o **DHCP** e o **DNS**: eles validam a identificação
  de serviço por SID (`ALE_USER_ID`), ponto em aberto da SPEC (seção 5.4).
- Se o `test-run` falhar ao criar os filtros, a mensagem de erro completa.

## Resultado — 2026-12-13

**M2 aceita.** VM Windows x64, `fw.exe test-run --timeout 300` com o banco padrão:

- Edge carregou `https://example.com`; `curl.exe` (HTTPS) falhou → HTTPS só para os navegadores listados.
- `Resolve-DnsName` resolveu (regra por serviço `Dnscache`); `nslookup` falhou, como esperado.
- `ipconfig /renew` obteve IP (regra por serviço `Dhcp`).
- Identificação de serviço por `svchost.exe` + `ALE_USER_ID` (SID do serviço) validada para `Dnscache` e `Dhcp`.
