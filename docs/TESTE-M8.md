# Roteiro de teste — M8 (hash do executável liberado)

> **Somente em máquina virtual**, com checkpoint antes de começar. Fazer **um passo de cada vez**.

**Critério de aceite (SPEC 11, M8):** trocar o executável de uma regra faz a regra ser excluída em até
~1 s (e ao iniciar, se trocado com o serviço parado); "Liberar" no aviso cria uma regra nova.

O que mudou: cada programa liberado (caminho) guarda o **SHA-256** do executável. Se o arquivo mudar,
a liberação deixa de valer: a regra do usuário é excluída (ou perde só aquele programa), a de fábrica é
desativada. Não existe aprovação da mudança: o programa volta a ser um desconhecido (SPEC 7.3).

Para simular uma "nova versão" sem baixar nada: uma cópia do `curl.exe` com bytes a mais no fim (o
Windows ainda executa, mas o hash muda).

Prompts: **A** como administrador; **B** comum.

## Preparação (A)

```
cd C:\fw
sc stop FwService
```
Copie para `C:\fw`: `bin\x64\Release\fw.exe` e `bin\x64\Release\FwService.exe`.
```
sc start FwService
fw.exe status
fw.exe list
```
Esperado: `running`, sem avisos novos. O banco migra sozinho para o schema 3; regras de usuário que já
existiam mostram `(sha256 xxxxxxxxxxxx...)` (o hash foi gravado na primeira conferência). No log
(`type "%ProgramData%\atfw\service.log"`): `executable hash recorded` para cada uma.

## 1. Cópia do curl liberada (A, depois B)

No **A**:
```
mkdir C:\fwtest
copy C:\Windows\System32\curl.exe C:\fwtest\curl2.exe
echo x> C:\fwtest\extra.txt
fw.exe allow C:\fwtest\curl2.exe tcp 80,443
fw.exe list
```
Esperado: `Rule N "curl2.exe tcp 80, 443" created and enabled.`; no `list`, o programa com `(sha256 ...)`.

No **B**: `C:\fwtest\curl2.exe -m 10 -I http://example.com` → **funciona** (`HTTP/1.1 200 OK`).

## 2. "Nova versão" com o serviço rodando (A, depois B)

No **A**:
```
copy /b /y C:\Windows\System32\curl.exe + C:\fwtest\extra.txt C:\fwtest\curl2.exe
fw.exe list
fw.exe status
```
Esperado: a regra do `curl2.exe` **sumiu** do `list`; o `status` mostra
`warning: ... rule N "curl2.exe tcp 80, 443" deleted: executable changed: C:\fwtest\curl2.exe`.

No **B**: `C:\fwtest\curl2.exe -m 10 -I http://example.com` → **falha** (`Bad access`) e a FwUI mostra o
aviso de bloqueio do `curl2.exe`, como programa novo.

## 3. Liberar pelo aviso

No aviso da FwUI, clique **Liberar** (confirme o UAC). No **A**: `fw.exe list` → uma regra **nova** para o
`curl2.exe`, com outro hash. No **B**, repita o `curl2.exe` → **funciona**.

## 4. Troca com o serviço parado (A)

```
sc stop FwService
copy /b /y C:\fwtest\curl2.exe + C:\fwtest\extra.txt C:\fwtest\curl3.tmp
copy /y C:\fwtest\curl3.tmp C:\fwtest\curl2.exe
sc start FwService
fw.exe list
fw.exe status
```
Esperado: a regra do `curl2.exe` foi **excluída ao iniciar**; o `status` mostra o aviso `deleted: executable
changed`. No **B**, o `curl2.exe` → **falha** (`Bad access`).

## 5. Limpeza (A)

```
rmdir /s /q C:\fwtest
```

## O que anotar

- A saída do `fw.exe list` e do `fw.exe status` nos passos 2 e 4.
- Quanto tempo depois da troca a regra sumiu (passo 2: deve ser imediato ao rodar o `list`).
- Qualquer passo com resultado diferente do esperado.

## Resultado — 2026-12-19: M8 aceita

Todos os passos passaram na VM, um de cada vez:

- Preparação: as 3 regras do Edge criadas antes receberam o hash na primeira conferência (migração v3).
- 1: `fw allow C:\fwtest\curl2.exe tcp 80,443` criou a regra 16 com hash; o `curl2.exe` conectou.
- 2: com o serviço rodando, a "nova versão" (bytes a mais) fez a regra 16 sumir na hora; o `status` mostrou
  `rule 16 "curl2.exe tcp 80, 443" deleted: executable changed`; o `curl2.exe` deu `Bad access`.
- 3: o aviso da FwUI apareceu (depois de abrir a FwUI, que não estava rodando desde o reinício da VM);
  **Liberar** criou as regras 17 e 18 com o hash novo; o `curl2.exe` conectou.
- 4: troca com o serviço parado: ao subir, as regras 17 e 18 foram excluídas (avisos no `status`); o
  `curl2.exe` deu `Bad access` e o aviso apareceu de novo.

Observações:
- Com o serviço parado (e do boot até o serviço subir), ninguém confere os hashes: as permissões
  persistentes continuam valendo para o executável alterado até o serviço subir e conferir.
- O horário dos avisos no `fw status` aparece em UTC.
- A FwUI só sobe com o Windows se a opção estiver ligada; depois de reiniciar a VM ela não estava rodando.
