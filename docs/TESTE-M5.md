# Roteiro de teste — M5 (detecção de programas, `fw detect`)

> **Somente em máquina virtual**, com checkpoint. Use o console da VM, não RDP/SSH.
> Com o serviço instalado, o firewall fica ativo **sempre**. Para desligar: `sc stop FwService`
> (prompt de administrador). Para remover: `FwService.exe uninstall`.

**Critério de aceite (SPEC 11):** regras padrão preenchidas com os navegadores/clientes da VM.

O que `fw detect` faz: procura navegadores e clientes SSH/FTP/e-mail em Program Files, no
`AppData\Local` de cada perfil de usuário e nas "App Paths" do registro. Depois **acrescenta** os
encontrados às regras HTTP, HTTPS, SSH, FTP e E-mail e **retira** os caminhos que não existem mais.
Programas acrescentados à mão e que ainda existem ficam como estão.

## Preparação

1. Copie `bin\x64\Release\fw.exe` **e** `bin\x64\Release\FwService.exe` para `C:\fw` na VM
   (substitua os da M4).
2. Abra **dois** prompts:
   - **A**: "Executar como administrador" (o título começa com "Administrador:");
   - **B**: prompt comum.
3. **Antes de instalar o serviço** (a rede ainda está livre), instale o **Firefox** na VM: baixe pelo
   Edge em https://www.mozilla.org/firefox/ e instale com as opções padrão. Ele será o navegador
   "novo", que o banco ainda não conhece.
   > Se o serviço da M4 ainda estiver instalado, pare antes: `sc stop FwService` (no A).
4. No **A**:
   ```
   cd C:\fw
   FwService.exe install
   fw.exe status
   ```
   Esperado: `Serviço: rodando`.
   > O banco `C:\ProgramData\Firewall\firewall.db` da M4 continua lá. Ele foi criado antes do
   > Firefox, então as regras HTTP/HTTPS ainda **não** têm o Firefox.

## 1. Situação antes da detecção (prompt B)

```
cd C:\fw
fw.exe list --all
```
Anote os programas das regras **HTTP** e **HTTPS** (deve ter o `msedge.exe`, sem o `firefox.exe`).

Abra o Firefox e tente abrir https://example.com. Esperado: **não carrega** (bloqueado).
O Edge, como controle, **carrega**. Confirme o bloqueio:
```
fw.exe events --last 10
```
Esperado: linhas de bloqueio com `...\mozilla firefox\firefox.exe` na porta 443 (ou 80).

## 2. Detecção sem administrador é recusada (prompt B)

```
fw.exe detect
```
Esperado: recusado com `alterações exigem administrador com prompt elevado (UAC)`.

## 3. Detecção (prompt A)

```
fw.exe detect
```
Esperado:
- `Perfis de usuário verificados: N` com a pasta do seu usuário (ex.: `C:\Users\<você>`);
- em **Navegadores**: o `msedge.exe` **e** o `firefox.exe`;
- em **Clientes SSH**: `ssh.exe`, `scp.exe`, `sftp.exe` (se o OpenSSH Client estiver instalado);
- em **Regras**: `HTTP` e `HTTPS` com `atualizada` e a linha
  `+ C:\Program Files\Mozilla Firefox\firefox.exe`.

## 4. O Firefox navega

No Firefox, recarregue https://example.com. Esperado: **carrega**.

## 5. Segunda detecção não muda nada (prompt A)

```
fw.exe detect
```
Esperado: todas as regras com `sem alteração` (ou `nenhum programa` nas que não têm cliente na VM,
como FTP e E-mail).

## 6. Desinstalação (prompt A, opcional)

Desinstale o Firefox (Configurações → Aplicativos). Depois:
```
fw.exe detect
```
Esperado: em HTTP e HTTPS, `- C:\Program Files\Mozilla Firefox\firefox.exe (não existe mais)`.

## 7. Encerramento (prompt A), opcional

```
FwService.exe uninstall
```

## O que anotar

- A saída completa do `fw.exe detect` do passo 3.
- Se o Firefox navegou depois da detecção (passo 4).
- Qualquer passo com resultado diferente do esperado. Se algo falhar no serviço:
  `type C:\ProgramData\Firewall\service.log` (prompt A).
