# Roteiro de teste — "Bloquear tudo" e "Liberar tudo"

> **Somente em máquina virtual**, com checkpoint antes de começar. Fazer **um passo de cada vez**.
> Para recuperar a rede: **Voltar ao normal** na AtfwUI, `atfw lockdown off` (administrador) ou `atfw panic`.

**Critério de aceite:** com o bloqueio total ligado (botão, bandeja ou atalho), nem os programas liberados usam
a rede, inclusive em conexões já abertas; ligar não pede UAC, desligar pede; continua depois de reiniciar;
ao voltar, as regras valem como antes.

Prompts: **A** como administrador; **B** comum. Preparação: instalar os executáveis novos, abrir a AtfwUI e
liberar o Edge e o `curl.exe` (TCP 80, 443).

1. **Controle (B):** `curl -sI https://example.com` → responde `200`. Ícone azul.
2. **Atalho:** com o Edge em primeiro plano, `Ctrl+Alt+Shift+B` → sem UAC; balão "Tudo bloqueado", ícone
   vermelho, faixa vermelha na janela.
3. **Nada passa (B):** o `curl` falha; o Edge não abre páginas; `ping 127.0.0.1` funciona. Nenhum aviso de
   bloqueio aparece; os bloqueios estão na aba Bloqueios.
4. **Desligar exige administrador (B):** `atfw lockdown off` → recusado. Em **A**, `atfw status` →
   `LOCKDOWN is on` e `4 block (persistent) + 2 permit` (só o loopback; ver o número real).
5. **Voltar ao normal** pela janela → pede UAC; ícone azul; o `curl` responde de novo, sem criar regras.
6. **Conexão já aberta (B):** iniciar um download longo com o `curl` e usar o atalho no meio → o download para.
7. **Atalho com programa elevado em primeiro plano:** clicar no prompt **A** e usar o atalho → bloqueia.
8. **Reinício:** com o bloqueio ligado, reiniciar a VM → continua bloqueado, ícone vermelho. Voltar ao normal.
9. **Pela CLI:** `atfw lockdown` (B) e `atfw lockdown off` (A) → a AtfwUI acompanha em até ~1 s.
10. **Outro atalho:** na aba Status, trocar para `Ctrl+Shift+F12` → o novo funciona e o antigo não; "Nenhum" desliga.

## Liberar tudo

**Critério de aceite:** com tudo liberado, um programa sem regra usa a rede e não há avisos; ligar pede confirmação e
UAC, voltar não pede; reiniciar volta ao normal; bloquear tudo vence.

11. **Controle (B):** `powershell -c "Test-NetConnection example.com -Port 443"` (PowerShell sem regra) →
    `TcpTestSucceeded : False` e aparece o aviso.
12. **Ligar:** **Liberar tudo…** → confirmação e UAC; faixa e ícone laranja. O teste do passo 11 → `True`, sem aviso.
13. **Bloquear por cima:** o atalho → tudo bloqueado (vermelho); o teste → `False`. **Voltar ao normal** → regras, e o
    teste continua `False`.
14. **Voltar sem UAC:** **Liberar tudo…** e depois **Voltar ao normal** → não pede UAC; o teste → `False`.
15. **Reinício:** com tudo liberado, reiniciar a VM → volta ao normal (azul); o teste → `False`.
