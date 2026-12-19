# Roteiro de teste — M6a (programas negados: `fw deny`, `fw undeny`, `fw denied`)

> **Somente em máquina virtual**, com checkpoint. Use o console da VM, não RDP/SSH.
> Com o serviço instalado, o firewall fica ativo **sempre**. Para desligar: `sc stop FwService`
> (prompt de administrador). Para remover: `FwService.exe uninstall`.

**Critério de aceite (M6a):** "Não liberar" funciona pela CLI: o programa negado continua bloqueado,
os bloqueios dele aparecem marcados `[negado]`, e ao criar uma regra para ele (liberar) ele sai da
lista. Negar não exige administrador; liberar exige.

Mudança desde a M4: **nenhum programa vem liberado de fábrica**. Com um banco novo, nem o Edge navega
até você liberar. Isso é esperado.

## Preparação

1. Se o serviço da M4 ainda estiver instalado, no prompt de administrador: `sc stop FwService`.
2. Copie `bin\x64\Release\fw.exe` **e** `bin\x64\Release\FwService.exe` para `C:\fw` na VM
   (substitua os antigos).
3. Abra **dois** prompts:
   - **A**: "Executar como administrador" (o título começa com "Administrador:");
   - **B**: prompt comum.
4. No **A**:
   ```
   cd C:\fw
   FwService.exe install
   fw.exe status
   ```
   Se o serviço ainda estava instalado, troque `FwService.exe install` por `sc start FwService`.
   Esperado: `Serviço: rodando`.

## 1. Migração do banco antigo (prompt B)

O banco da M4 (`C:\ProgramData\Firewall\firewall.db`) é atualizado sozinho para o schema 2.

```
cd C:\fw
fw.exe list --all
fw.exe denied
```
Esperado: as regras antigas aparecem como antes, e `Nenhum programa negado.`
(Se não havia banco antigo, as 12 regras novas aparecem. Siga para o passo 2 do mesmo jeito.)

## 2. Banco novo: nada liberado de fábrica (prompt A)

```
sc stop FwService
del C:\ProgramData\Firewall\firewall.db*
sc start FwService
fw.exe list --all
```
Esperado: **12 regras**. Sistema: Loopback, DHCP (saída), DHCP (entrada), DHCPv6, ICMPv6 essencial.
Padrão: DNS. Catálogo, desativadas: NTP, Ping (IPv4), Ping (IPv6), Área de Trabalho Remota,
Servidor SSH, Compartilhamento (SMB). **Não** há HTTP, HTTPS, SSH, FTP nem E-mail.

No **B**:
```
powershell -c "Resolve-DnsName example.com"
curl.exe -m 5 -I https://example.com
```
Esperado: o `Resolve-DnsName` **funciona** (regra DNS); o `curl` **falha**. Abra o Edge: ele também
**não carrega** páginas.

## 3. Bloqueio aparece sem marca (prompt B)

```
fw.exe events --last 5
```
Esperado: linhas com `c:\windows\system32\curl.exe` na porta 443, **sem** `[negado]`.

## 4. "Não liberar" sem administrador (prompt B)

```
fw.exe deny C:\Windows\System32\curl.exe
fw.exe deny C:\Windows\System32\curl.exe
curl.exe -m 5 -I https://example.com
fw.exe events --last 3
fw.exe denied
```
Esperado:
- o primeiro `deny`: `Programa negado: c:\windows\system32\curl.exe`;
- o segundo: `Já estava na lista de negados`;
- o `curl` continua **falhando**;
- as linhas novas do `events` terminam com `[negado]`;
- o `denied` lista o curl com `1 bloqueio(s) desde então` (ou mais) e o horário do último.

## 5. Acompanhar ao vivo (prompt A)

```
fw.exe events --follow
```
No **B**: `curl.exe -m 5 -I https://example.com`. Esperado: a linha aparece no **A** com `[negado]`.
Ctrl+C no A para sair.

## 6. Tirar da lista sem liberar (prompt B)

```
fw.exe undeny C:\Windows\System32\curl.exe
fw.exe denied
curl.exe -m 5 -I https://example.com
fw.exe events --last 2
```
Esperado: `Retirado da lista de negados`, depois `Nenhum programa negado.`; o `curl` continua
**falhando**, agora **sem** `[negado]`.

## 7. Liberar tira da lista (prompts B e A)

No **B**: `fw.exe deny C:\Windows\System32\curl.exe`

No **A**:
```
fw.exe allow C:\Windows\System32\curl.exe tcp 443
```
Esperado: `Regra N "curl.exe tcp 443" criada e ativada.` e
`Retirado da lista de negados: c:\windows\system32\curl.exe`. Anote o N.

No **B**:
```
curl.exe -m 10 -I https://example.com
fw.exe denied
```
Esperado: o `curl` **funciona**; `Nenhum programa negado.`

## 8. Liberar precisa de administrador (prompt B)

```
fw.exe allow C:\Windows\System32\curl.exe tcp 80
```
Esperado: recusado com `alterações exigem administrador com prompt elevado (UAC)`.

## 9. Encerramento (prompt A)

```
fw.exe delete N
```
(troque N pelo id anotado). Opcional: `FwService.exe uninstall`.

## O que anotar

- A saída dos passos 2, 4 e 7.
- Qualquer passo com resultado diferente do esperado. Se algo falhar no serviço:
  `type C:\ProgramData\Firewall\service.log` (prompt A).

## Resultado — 2026-12-19

**M6a aceita.** VM Windows x64: todos os passos do roteiro passaram, com o resultado esperado
(migração do banco antigo, banco novo sem nada liberado, `deny` sem administrador, bloqueios marcados
`[negado]` no histórico e ao vivo, `undeny`, `allow` tirando o programa da lista, `allow` recusado sem
administrador).
