# Roteiro de teste: instalador (Inno Setup)

> **Somente em máquina virtual**, com checkpoint antes de começar. Fazer **um passo de cada vez**.

**Critério de aceite** (requisitos de [DISTRIBUICAO.md](DISTRIBUICAO.md)):
1. instala em `C:\Program Files\atfw`, sem escolher pasta;
2. a desinstalação remove os filtros da WFP (a rede volta);
3. a primeira instalação avisa que tudo fica bloqueado, liga a AtfwUI com o Windows e a abre no fim;
4. o banco fica na desinstalação, a não ser que o usuário peça para apagá-lo;
5. atualizar (instalar de novo por cima) mantém as regras.

Arquivo: `bin\installer\atfw-setup-0.0.1.exe` (gerado por `installer\build.ps1`). Copie para a VM,
por exemplo para `C:\setup\`.

Prompts: **A** como administrador; **B** comum.

## 1. Atualização sobre a instalação manual

A VM hoje tem o serviço instalado à mão (pasta `C:\fw`). Antes, no **A**:
```
sc qc AtfwService
C:\fw\atfw.exe list
```
Anote o `BINARY_PATH_NAME` e quantas regras existem.

Rode `C:\setup\atfw-setup-0.0.1.exe`. Esperado, na ordem:
1. UAC com o ícone do escudo azul;
2. **Selecionar idioma**, já com o idioma do Windows escolhido: escolha **Português do Brasil**;
3. **splash** (escudo, "atfw", "v0.0.1") por cerca de 2 segundos;
4. **Boas-vindas** com a imagem azul à esquerda e o texto sobre o atfw;
5. **Licença** (GPL v3): é preciso aceitar para avançar;
6. **Tarefas**: "Integração com o Windows" (início com o Windows e PATH, marcados) e "Ícones adicionais"
   (atalho na área de trabalho, desmarcado); **marque** o atalho;
7. **não** aparece a tela "Antes de instalar" (o serviço já existia); nenhuma tela de pasta;
8. **Pronto para instalar**: a pasta, as tarefas e "Serviço do firewall: Atualizar o AtfwService da versão ?…"
   (a instalação manual não registrou versão);
9. **Conclusão** com a imagem azul, o texto "já está protegendo este computador", "Abrir a AtfwUI"
   marcado e "Ler o manual do usuário" desmarcado; a AtfwUI abre conectada (ícone azul).

Se o Windows da VM estiver no modo escuro, as telas ficam escuras (o instalador segue o Windows).

Depois, no **A**:
```
sc qc AtfwService
"C:\Program Files\atfw\atfw.exe" status
"C:\Program Files\atfw\atfw.exe" list
```
Esperado: `BINARY_PATH_NAME` = `"C:\Program Files\atfw\AtfwService.exe"`, serviço rodando, as **mesmas**
regras de antes. No **B**: `powershell -c "Resolve-DnsName example.com"` funciona.

Abra um prompt **novo** (B) e rode `atfw status` (sem caminho): funciona (PATH). Na área de trabalho
e no menu Iniciar há o atalho **Another Tiny Firewall**; no menu Iniciar também
**Another Tiny Firewall - Manual do usuário**, que abre o manual em português no navegador (sem internet).
Na AtfwUI: o menu do ícone da bandeja tem **Manual do usuário**, e a aba Status tem o botão
**Manual do usuário**; os dois abrem o mesmo manual. Troque o idioma para English na aba Status e clique
de novo: abre o manual em inglês.

## 2. Desinstalação: a rede volta

Configurações → Aplicativos → **Another Tiny Firewall** → Desinstalar. Na pergunta "Apagar também as regras
e os registros?", escolha **Não**. Depois, no **A**:
```
sc query AtfwService
dir "C:\Program Files\atfw"
dir C:\ProgramData\atfw
```
Esperado: serviço **não existe** (1060); a pasta de Program Files **não existe**; `C:\ProgramData\atfw`
**existe** (banco mantido); o atalho da área de trabalho sumiu; num prompt novo, `atfw` não é reconhecido
(saiu do PATH). No **B**: o Edge abre https://example.com (nada bloqueia).
Na bandeja, a AtfwUI fechou.

Confira também que os filtros sumiram (no **A**, com o `atfw.exe` antigo):
```
C:\fw\atfw.exe panic --dry-run
```
Esperado: `WFP: no firewall objects found.`

## 3. Primeira instalação: tudo bloqueado

Apague o banco para simular uma máquina nova (no **A**): `rmdir /s /q C:\ProgramData\atfw`.
Apague também a escolha de idioma da AtfwUI (no **B**): `reg delete HKCU\Software\AnotherTinyFirewall /f`.

Rode o instalador, em **Português do Brasil**. Esperado:
- tarefa "Iniciar a AtfwUI com o Windows (na área de notificação)" **marcada**;
- aparece a tela **"Antes de instalar"**, com o aviso de bloqueio e o comando `atfw.exe panic`;
- no fim a AtfwUI abre **em português** (o idioma do instalador).

Depois, no **B**: o Edge **não** abre https://example.com, e aparece o aviso de bloqueio do Edge.
Clique em **Liberar…** e conclua: a página abre.

No **B**: `reg query HKCU\Software\Microsoft\Windows\CurrentVersion\Run /v AnotherTinyFirewall`
Esperado: `"C:\Program Files\atfw\AtfwUI.exe" --tray`. Na aba Status, "Iniciar com o Windows" marcado.

## 4. Reinício

`shutdown /r /t 0`. Depois do login: a AtfwUI está na bandeja (ícone azul) e o Edge continua abrindo
https://example.com (regra do passo 3 mantida).

## 5. Atualizar por cima (mesma versão)

Rode o instalador de novo e **desmarque** a tarefa de iniciar com o Windows. Esperado: sem a tela
"Antes de instalar"; a regra do Edge continua; o idioma da AtfwUI continua português; no **B**, o
`reg query` do passo 3 diz que o valor **não existe**.

## 6. Não volta para uma versão mais antiga

Simule uma versão mais nova instalada (no **A**):
```
reg add "HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\{961570D8-3869-48D2-8EDF-1841F1E64FEF}_is1" /v DisplayVersion /d 9.0.0 /f
```
Rode o instalador. Esperado: logo depois da escolha do idioma, a mensagem "Uma versão mais nova do Another
Tiny Firewall (9.0.0) já está instalada…", e o instalador fecha sem mudar nada. Desfaça:
```
reg add "HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\{961570D8-3869-48D2-8EDF-1841F1E64FEF}_is1" /v DisplayVersion /d 0.0.1 /f
```

## 7. Desinstalar apagando o banco

Desinstale e responda **Sim** a "Apagar também as regras e os registros?". Esperado:
`C:\ProgramData\atfw` **não existe**; a rede funciona.

## Resultado

(preencher)
