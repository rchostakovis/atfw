# Roteiro de teste — M6b (FwUI: aviso de bloqueio, Liberar / Não liberar)

> **Somente em máquina virtual**, com checkpoint. Use o console da VM, não RDP/SSH.
> Com o serviço instalado, o firewall fica ativo **sempre**. Para desligar: `sc stop FwService`
> (prompt de administrador). Para remover: `FwService.exe uninstall`.

**Critério de aceite (SPEC 11, M6b):** fluxo "programa bloqueado → aviso → Liberar → regra criada → nova
tentativa funciona"; "Não liberar" mantém o bloqueio sem repetir o aviso; a interface roda sem
elevação e pede UAC só para gravar.

## Preparação

1. Copie para `C:\fw` na VM (substitua os antigos):
   - `bin\x64\Release\fw.exe`
   - `bin\x64\Release\FwService.exe`
   - `bin\x64\Release\FwUI-publish\FwUI.exe` (72 MB; já traz o .NET, não precisa instalar nada)
2. O serviço da M6a deve estar instalado e rodando. No prompt de **administrador** (A):
   ```
   cd C:\fw
   sc stop FwService
   ```
   (copie os arquivos agora, se o Windows reclamar de arquivo em uso)
   ```
   sc start FwService
   fw.exe status
   ```
   Esperado: `Serviço: rodando`. Se não estiver instalado: `FwService.exe install`.
3. Abra também um prompt **comum** (B).

## 1. Abrir a FwUI sem administrador

No Explorer, dê **duplo clique** em `C:\fw\FwUI.exe` (não use "Executar como administrador").

Esperado:
- abre a janela "Another Tiny Firewall" e aparece um **escudo** na bandeja (perto do relógio; pode
  estar dentro da setinha `^`);
- aba **Status**: `Serviço: rodando`, `Avisos de bloqueio: recebendo do serviço.`;
- aba **Regras**: as 12 regras em grupos Sistema / Padrão / Catálogo (mais as suas, se houver).

## 2. Aviso e "Liberar" (Edge)

Abra o **Edge** e tente abrir https://example.com.

Esperado: no canto inferior direito aparece o aviso **Conexão bloqueada** com `msedge.exe`, o caminho e
`Tentou conectar a <ip>:443 (TCP).` Se houver outros programas esperando, aparece `+N aguardando`.

Clique **Liberar…**. Esperado: o assistente abre preenchido com nome `msedge — web`, o caminho do Edge,
Saída, TCP, portas remotas `80, 443` e a opção **"Também liberar UDP 443 (HTTP/3, QUIC)"** marcada.
Nenhum aviso em laranja.

Clique **Liberar**. Esperado: aparece o **UAC** (clique Sim). O assistente fecha.

Recarregue a página no Edge. Esperado: **carrega**. Na aba **Regras**, grupo Usuário: `msedge — web`
(TCP) e `msedge — web (QUIC)` (UDP 443).

## 3. "Não liberar" (curl)

No **B**:
```
curl.exe -m 5 -I https://example.com
```
Esperado: o aviso aparece para `curl.exe`. Clique **Não liberar** (não pede UAC).

Repita o `curl` duas vezes. Esperado: **nenhum** aviso novo; o `curl` continua falhando.

Na FwUI:
- aba **Programas negados**: `c:\windows\system32\curl.exe`, com a data e os bloqueios desde então
  (clique Atualizar);
- aba **Bloqueios**: linhas do `curl.exe` com a marca `negado`.

## 4. "Decidir depois" (PowerShell)

No **B**:
```
powershell -c "Invoke-WebRequest -UseBasicParsing https://example.com"
```
Esperado: aviso para `powershell.exe`. Clique **Decidir depois**. Repita o comando: **nenhum** aviso
(fica em silêncio por 30 minutos; o programa **não** vai para a lista de negados).

## 5. Liberar um programa negado (curl)

Aba **Programas negados** → selecione o curl → **Liberar…**. Esperado: assistente com TCP `80, 443`.
Desmarque a opção do QUIC e clique **Liberar** → UAC (Sim). Esperado: mensagem
`Retirado da lista de negados: c:\windows\system32\curl.exe`.

No **B**: `curl.exe -m 10 -I https://example.com` → **funciona**. A aba Programas negados fica vazia.

## 6. UAC recusado não muda nada

Aba **Regras** → selecione `curl — web` → **Ativar / desativar** → no UAC clique **Não**.
Esperado: a regra continua ativa (✔), sem mensagem de erro.

## 7. Regra de sistema pede confirmação

Aba **Regras** → selecione `DNS` (ou `Loopback`) → **Ativar / desativar**. Esperado: pergunta se quer
mesmo desativar ("pode cortar a rede"). Clique **Não**.

## 8. System não gera aviso

No **B**: `ping -n 2 8.8.8.8`. Esperado: o ping falha e **nenhum** aviso aparece (o ICMP é do processo
System). Na aba **Bloqueios** (Atualizar), aparece uma linha `System` ICMP.

## 9. Serviço parado e de volta (prompt A)

```
sc stop FwService
```
Esperado: em alguns segundos, a aba **Status** (Atualizar) diz que o serviço não está rodando; o texto do
escudo na bandeja (passe o mouse) diz `sem conexão com o serviço`.
```
sc start FwService
```
Esperado: em até ~5 s volta a `recebendo do serviço`. No B, `curl.exe -m 5 -I http://example.com:8080`
gera um aviso de novo (prova de que a assinatura reconectou).

## 10. Bandeja e instância única

- Feche a janela no **X**: o escudo continua na bandeja. Duplo clique no escudo: a janela volta.
- Dê duplo clique de novo em `C:\fw\FwUI.exe`: **não** abre uma segunda cópia; a janela existente
  aparece.
- Botão direito no escudo → **Sair**: o escudo some.

## 11. Início com o Windows (opcional)

Abra a FwUI → aba **Status** → marque **Iniciar com o Windows**. Reinicie a VM. Esperado: depois do
login, o escudo aparece na bandeja (sem a janela) e os avisos funcionam.

## 12. Limpeza

Aba **Regras**: exclua `msedge — web`, `msedge — web (QUIC)` e `curl — web` (cada uma pede UAC).

## O que anotar

- Se o aviso apareceu e se o fluxo Liberar → UAC → página carrega funcionou (passo 2).
- Qualquer passo com resultado diferente do esperado (uma captura de tela ajuda).
- Se algo falhar no serviço: `type C:\ProgramData\Firewall\service.log` (prompt A).

## Resultado — 2026-12-19

**M6b aceita.** VM Windows x64: todos os passos do roteiro passaram, com o resultado esperado
(FwUI sem elevação na bandeja; aviso do Edge → Liberar → UAC → página carrega, com as regras web e QUIC;
"Não liberar" do curl sem repetir aviso; "Decidir depois"; liberar a partir da lista de negados; UAC
recusado sem mudança; confirmação ao desativar regra de sistema; ping do System sem aviso; reconexão
depois de parar e iniciar o serviço; bandeja, instância única e início com o Windows).
