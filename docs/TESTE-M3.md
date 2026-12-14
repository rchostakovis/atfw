# Roteiro de teste — M3 (registro de bloqueios)

> **Somente em máquina virtual**, com checkpoint. Use o console da VM, não RDP/SSH.

**Critério de aceite (SPEC 11):** o bloqueio de um programa não liberado aparece com caminho, direção,
protocolo e destino, ao vivo no `fw test-run` e depois em `fw events`.

## Preparação

1. Copie o novo `bin\x64\Release\fw.exe` para `C:\fw\fw.exe` na VM.
2. Abra um prompt **como administrador** e inicie:
   ```
   cd C:\fw
   fw.exe test-run --timeout 300
   ```
   Responda `s`. A janela fica mostrando linhas `BLOQUEIO ...` conforme algo for barrado.
   É normal aparecerem bloqueios de programas do próprio Windows (atualização, telemetria etc.).

## Provocar bloqueios (em outro prompt, comum)

| Comando | Linha esperada na janela do test-run |
|---|---|
| `curl.exe -m 10 -I https://example.com` | `saída TCP para <ip>:443  C:\Windows\System32\curl.exe` |
| `nslookup example.com` | `saída UDP para <servidor-dns>:53  C:\Windows\System32\nslookup.exe` |
| `powershell -c "Test-NetConnection portquiz.net -Port 8080"` | `saída TCP para <ip>:8080  ...\powershell.exe` |
| `ping -n 2 8.8.8.8` | `saída ICMP para 8.8.8.8 (tipo 8) ...` (anote qual programa aparece) |

Repita o mesmo `curl` 3 vezes seguidas: só a primeira linha deve aparecer; a próxima vez que ele aparecer
(depois de 10 s) vem com `(+N repetidos)`.

## Consultar o histórico

Com o test-run ainda ativo ou depois de encerrar, num prompt **de administrador**:

```
cd C:\fw
fw.exe events --last 20
```

Deve listar os bloqueios acima, com hora, direção, protocolo, destino e caminho do programa.

Opcional — acompanhar ao vivo em outra janela de administrador, enquanto o test-run roda:

```
fw.exe events --follow
```

## Encerramento

1. Ctrl+C no test-run → `Filtros removidos. N bloqueios registrados (veja: fw events).`
   Se apareceu `Coleta de eventos de rede da WFP ligada`, ela é desligada de novo ao sair.
2. No prompt de administrador, não deve aparecer nada:
   ```
   netsh wfp show filters file=- | findstr atfw
   ```

## O que anotar

- Algumas linhas de `BLOQUEIO` da janela do test-run e a saída do `fw events --last 20`.
- Se algum dos comandos da tabela **não** gerou linha de bloqueio.
- Qual programa aparece no `ping` (o ICMP pode ser atribuído a `ping.exe` ou ao `System`).

## Resultado — 2026-12-13

**M3 aceita.** VM Windows x64, `fw.exe test-run --timeout 300`:

- Primeira tentativa: o `fw.exe` terminava sem mensagem ao receber o primeiro evento. Causa: dependência do
  `msvcp140.dll` da VM (antigo) com código do VS 2026 (`std::mutex`). Corrigido com CRT estático (`/MT`).
- Bloqueios ao vivo com caminho, direção, protocolo e destino: `curl.exe` (443, IPv4 e IPv6),
  `powershell.exe` (8080), `nslookup.exe` (UDP 53), `msedge.exe` (SSDP 1900), Windows Defender (443).
- ICMP (ping e o ping do `Test-NetConnection`) é atribuído ao processo `System`, não ao `ping.exe`.
- Broadcast NetBIOS (137/138) aparece como `System`; repetições agrupadas (`+N repetidos`).
- `fw events --last 20` leu o histórico do banco, inclusive com o test-run ainda ativo.
- Após encerrar, `netsh wfp show filters` não mostrou nenhum filtro "atfw".

Observações para etapas futuras:
- Os caminhos vêm da WFP em minúsculas; mostrar a grafia real do arquivo.
- Para `svchost.exe`, identificar o serviço pelo SID do evento.
- O Windows Defender roda de um caminho com versão (`...\Platform\4.18.26100.4-0\...`): caso da SPEC 7.3 (M8).
