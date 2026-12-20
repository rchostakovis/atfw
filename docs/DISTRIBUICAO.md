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

Ideal: workflow do GitHub Actions que compila, roda os testes, gera o MSI, assina e publica na Release com o
SHA-256 dos arquivos. A confirmar: se os servidores do GitHub já têm o Visual Studio 2026 (toolset v145). Se não,
começar gerando o MSI na máquina de desenvolvimento e publicando a mão.

## Decisões em aberto

- [x] Instalador: **Inno Setup 7** (decidido em 2026-12-20). Script em `installer\atfw.iss`, gerado por
      `installer\build.ps1`; instalador de 64 bits. Teste: [TESTE-INSTALADOR.md](TESTE-INSTALADOR.md).
- [ ] Assinatura: tentar a **SignPath Foundation** agora, ou deixar para depois?
- [ ] AtfwUI: **autocontida (~70 MB)** ou dependente do .NET (~1 MB)?
- [ ] Build: GitHub Actions (se houver o toolset v145) ou local?
