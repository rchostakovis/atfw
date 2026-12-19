# Roteiro de teste — M7a (`fw panic`)

> **Somente em máquina virtual**, com checkpoint. Use o console da VM, não RDP/SSH.

**Critério de aceite (SPEC 11, M7a):** com o firewall ativo, `fw panic` devolve a rede, deixa o serviço
parado e com inicialização manual, e remove da WFP todos os objetos do firewall, inclusive os que não
são do serviço. Repetir não dá erro. Sem administrador, recusa.

Até a M7b o serviço usa sessão dinâmica: ao ser parado, os filtros dele já somem sozinhos. Por isso o
passo 5 testa o `panic` contra os filtros de um `fw test-run` **ainda rodando**, que só o `panic` remove.

## Preparação

1. Copie `bin\x64\Release\fw.exe` para `C:\fw` na VM (só ele mudou desde a M6b).
2. O serviço deve estar instalado e rodando. Abra **três** prompts:
   - **A** e **C**: "Executar como administrador";
   - **B**: prompt comum.
3. No **A**:
   ```
   cd C:\fw
   fw.exe status
   sc qc FwService
   ```
   Esperado: `Serviço: rodando`; no `sc qc`, `START_TYPE : 2 AUTO_START`.

## 1. Controle: a rede está bloqueada (prompt B)

```
cd C:\fw
curl.exe -m 5 -I http://example.com:8080
```
Esperado: **falha** (nenhuma regra libera o curl na 8080).

## 2. Sem administrador, recusa (prompt B)

```
fw.exe panic
```
Esperado: `fw panic exige um prompt de administrador (elevado).` Nada muda: `fw.exe status` continua
`rodando` e o `curl` do passo 1 continua falhando.

## 3. Simulação (prompt A)

```
fw.exe panic --dry-run
```
Esperado:
- `Serviço FwService: seria parado; inicialização passaria a manual`;
- `WFP: N filtro(s), a sublayer e o provider seriam removidos:`, com a lista: 4 filtros de bloqueio
  (`ALE ... v4/v6`) e os de permissão das regras ativas.

Nada muda: `fw.exe status` → `rodando`; `sc qc FwService` → `AUTO_START`.

## 4. Pânico com o serviço ativo (prompt A)

```
fw.exe panic
```
Esperado:
- `Serviço FwService: parado; inicialização agora é manual`;
- uma linha `WFP: ...` (pode ser `nenhum objeto do firewall encontrado`, porque os filtros dinâmicos do
  serviço somem quando ele para);
- `A rede está liberada` e as instruções `sc config FwService start= auto` / `sc start FwService`.

Confira:
```
sc qc FwService
fw.exe status
netsh wfp show filters file=- | findstr /i atfw
```
Esperado: `START_TYPE : 3 DEMAND_START`; `Serviço: instalado, parado`; o `netsh` não mostra nada.

No **B**: `curl.exe -m 10 -I http://example.com` → **funciona** (a rede voltou). O Edge navega.

Repita no **A**: `fw.exe panic` → `já estava parado` e `nenhum objeto do firewall encontrado`, sem erro.

## 5. Pânico contra filtros que o serviço não controla (prompts C e A)

No **C**, com o serviço parado:
```
cd C:\fw
fw.exe test-run --timeout 600 --yes
```
Deixe rodando. No **B**: `curl.exe -m 5 -I http://example.com` → **falha** (o test-run bloqueia; no C
aparece a linha do bloqueio).

No **A**:
```
fw.exe panic
```
Esperado: `WFP: N filtro(s), a sublayer e o provider removidos:` com a lista (N > 0).

No **B**, com o test-run **ainda aberto** no C: `curl.exe -m 10 -I http://example.com` → **funciona**
(`HTTP/1.1 200 OK`), e o C não mostra bloqueio novo.
No **A**: `netsh wfp show filters file=- | findstr /i atfw` → nada.

No **C**, Ctrl+C no test-run. Ele pode mostrar avisos ao tentar remover filtros que já não existem;
é esperado. Anote o que aparecer.

## 6. Reiniciar não volta a bloquear (opcional)

Reinicie a VM. Depois do login, no **A**: `fw.exe status` → `parado` (não subiu sozinho); a rede funciona.

## 7. Voltar a proteger (prompt A)

```
sc config FwService start= auto
sc start FwService
fw.exe status
```
Esperado: `rodando`. No **B**, `curl.exe -m 5 -I http://example.com:8080` volta a **falhar**.

## O que anotar

- A saída dos passos 3, 4 e 5 (no **A**) e o que o test-run mostrou ao sair (passo 5).
- Qualquer passo com resultado diferente do esperado.

## Resultado — 2026-12-19

**M7a aceita.** VM Windows x64: todos os passos do roteiro passaram, com o resultado esperado
(recusa sem administrador; `--dry-run` sem mudanças; `panic` com o serviço ativo deixa o serviço parado
e com inicialização manual e devolve a rede; repetir não dá erro; `panic` remove os filtros de um
`fw test-run` ainda rodando; voltar a proteger com `sc config` / `sc start`).
