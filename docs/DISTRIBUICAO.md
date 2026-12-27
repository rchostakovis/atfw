# Distribuição do atfw

Discutido em 2026-12-20. Decidido até agora: o instalador (Inno Setup 7). O resto está em aberto, no fim.

Hoje a distribuição é manual: copiar `atfw.exe`, `AtfwService.exe` e `AtfwUI.exe` para uma pasta e rodar
`AtfwService.exe install`. Serve para os testes na VM, não para usuários.

## Requisitos (valem para qualquer instalador)

1. **Instalar em `C:\Program Files\atfw`**, nunca numa pasta criada na raiz do disco (como `C:\fw`). Pastas
   novas em `C:\` herdam permissão de modificação para usuários autenticados; como o `AtfwService.exe` roda como
   SYSTEM, quem trocasse o arquivo ganharia controle total da máquina. Em `Program Files` só administradores
   alteram.
2. **A desinstalação precisa remover os filtros da WFP.** O nega-tudo é persistente e de boot (SPEC 5.5): se o
   instalador só apagar o serviço e os arquivos, a máquina fica **sem rede**. A desinstalação deve rodar o
   equivalente a `AtfwService.exe uninstall` (já existe e foi testado).
3. **Primeiro uso bloqueia tudo**, inclusive o navegador (liberação sempre explícita, SPEC 2). O instalador deve
   avisar isso antes, abrir a AtfwUI no fim e ligar o início dela com o Windows.
4. **O banco fica na desinstalação** (`%ProgramData%\atfw`), para uma reinstalação manter as regras; opcional:
   caixa para apagá-lo.
5. **Atualização:** parar o serviço, trocar os arquivos e iniciar de novo. Durante a troca nada sai (só o
   nega-tudo fica, SPEC 5.5), o que é aceitável.

## Instalador

| Opção | Prós | Contras |
|---|---|---|
| **MSI com WiX Toolset** (recomendado) | Formato padrão: atualização, reparo, desinstalação pelo Painel de Controle, instalação silenciosa em empresas; projeto WiX na mesma solução | Curva de aprendizado maior |
| Inno Setup (`setup.exe`) | Script simples, telas fáceis de personalizar | Não é MSI (empresas preferem MSI) |
| MSIX | Instalação moderna | **Não serve:** restrições para serviços como SYSTEM e para a WFP |
| ZIP com instruções | Nenhum trabalho | Arrisca os requisitos 1 e 2 |

Depois do MSI: publicar no **winget** (manifesto apontando para o arquivo das Releases do GitHub).

## Assinatura digital

Sem assinatura: SmartScreen mostra "editor desconhecido", o UAC mostra o programa como não verificado, e o
usuário não tem como saber se o executável foi adulterado. Para um firewall, isso pesa.

- **SignPath Foundation**: gratuito para projetos de código aberto (o atfw é GPL v3); assina no build do GitHub
  Actions.
- **Azure Trusted Signing**: cerca de US$ 10/mês; disponibilidade para pessoa física depende do país (confirmar
  para o Brasil).
- **Certificado OV comprado**: caro, renovação anual.
- **Fase 2**: drivers só carregam assinados pela Microsoft (certificado EV + cadastro no Partner Center da
  Microsoft). Considerar no planejamento da fase 2.

## AtfwUI: autocontida ou dependente do .NET

- **Autocontida** (como hoje): `AtfwUI.exe` de cerca de 70 MB, funciona em qualquer Windows. Recomendada para
  começar.
- **Dependente do .NET**: cerca de 1 MB, exige o .NET 10 Desktop Runtime (o instalador teria de conferir ou
  baixar).

## Build das versões

Workflow do GitHub Actions: `.github/workflows/build.yml`.

| Quando | O que faz |
|---|---|
| Push na `main`, pull request ou à mão | compila, roda os testes e gera o instalador (sem assinatura, como artefato do build) |
| Tag `vX.Y.Z` | o mesmo; assina no SignPath, se configurado; cria a Release como **rascunho**, com o SHA-256 |

A tag precisa ser igual à versão do `VersionInfo.h`. Publicar o rascunho é manual. As notas de cada versão ficam em
`docs/releases/`; colar acima do texto gerado pelo build.

A assinatura são **dois pedidos**, cada um aprovado à mão no SignPath em até 2 horas: os três executáveis e,
depois, o instalador montado com eles. O desinstalador (`unins000.exe`, criado pelo Inno Setup) ainda fica
**sem assinatura**.

### Configurar o SignPath (depois de o projeto ser aceito)

Requisitos: <https://signpath.org/terms.html>. Entre eles: já haver uma versão publicada na forma que será
assinada, reputação verificável do projeto, autenticação em dois fatores no GitHub e no SignPath, e a seção
"Code signing policy" (com o texto pedido por eles) no README e na página de download.

1. Instalar o app do SignPath no repositório (<https://github.com/apps/signpath>) e ligar o *trusted build
   system* GitHub.com ao projeto.
2. No SignPath: projeto `atfw`, política `release-signing` e as configurações de artefato `executables` e
   `installer`, com o conteúdo de `installer/signpath/*.xml`.
3. No GitHub, em *Settings > Secrets and variables > Actions*: variável `SIGNPATH_ORGANIZATION_ID` e segredo
   `SIGNPATH_API_TOKEN` (usuário com permissão só de enviar pedidos). Sem a variável, a assinatura é pulada.

## Decisões em aberto

- [x] Instalador: **Inno Setup 7** (decidido em 2026-12-20). Script em `installer\atfw.iss`, gerado por
      `installer\build.ps1`; instalador de 64 bits. Teste: [TESTE-INSTALADOR.md](TESTE-INSTALADOR.md).
- [x] Assinatura: tentar a **SignPath Foundation** (decidido em 2026-12-26). Falta a inscrição.
- [ ] AtfwUI: **autocontida (~70 MB)** ou dependente do .NET (~1 MB)?
- [x] Build: **GitHub Actions**, na imagem `windows-2025-vs2026` (2026-12-26). Funcionando, menos a
      etapa de assinatura, que espera o SignPath.
