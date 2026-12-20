; Instalador do atfw (Inno Setup 7). Requisitos em docs/DISTRIBUICAO.md.
;
; Gerar: installer\build.ps1 (compila, testa, publica a AtfwUI, gera a arte e roda o ISCC).
; Saída: bin\installer\atfw-setup-<versão>.exe
;
; Instalação silenciosa (empresas):
;   atfw-setup-<versão>.exe /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LANG=ptbr /TASKS="autostart,addtopath"
; Desinstalação silenciosa (mantém o banco):
;   "C:\Program Files\atfw\unins000.exe" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART

#define Root AddBackslash(SourcePath) + ".."
#define BinDir Root + "\bin\x64\Release"
#define UiExe BinDir + "\AtfwUI-publish\AtfwUI.exe"
#define ArtDir Root + "\bin\installer\art"
#define ManualDir Root + "\bin\manual"

#if !FileExists(BinDir + "\atfw.exe") || !FileExists(BinDir + "\AtfwService.exe") || !FileExists(UiExe) || !FileExists(ArtDir + "\splash.png") || !FileExists(ManualDir + "\manual.en.html")
  #error Faltam arquivos: rode installer\build.ps1 (executáveis em Release x64, AtfwUI publicada, a arte e o manual).
#endif

; Versão: a dos executáveis (fonte única: AtfwCommon\include\fwcommon\VersionInfo.h).
#define AppVersion GetStringFileInfo(BinDir + "\atfw.exe", "ProductVersion")
#define AppVersionFull GetVersionNumbersString(BinDir + "\atfw.exe")
#define AppName "Another Tiny Firewall"
#define AppIdGuid "961570D8-3869-48D2-8EDF-1841F1E64FEF"

; Arte em vários tamanhos (installer\make-art.ps1): o Setup escolhe a que combina com o DPI.
#define WizardImages ArtDir + "\wizard-202x386.png," + ArtDir + "\wizard-269x515.png," + ArtDir + "\wizard-336x643.png," + ArtDir + "\wizard-403x772.png," + ArtDir + "\wizard-430x824.png," + ArtDir + "\wizard-498x953.png," + ArtDir + "\wizard-534x1022.png"
#define SmallImages ArtDir + "\small-58.png," + ArtDir + "\small-77.png," + ArtDir + "\small-97.png," + ArtDir + "\small-116.png," + ArtDir + "\small-124.png," + ArtDir + "\small-143.png," + ArtDir + "\small-159.png"

[Setup]
; Nunca mudar o AppId: é ele que faz uma versão nova atualizar a anterior.
AppId={{{#AppIdGuid}}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Roberto Chostakovis
AppPublisherURL=https://github.com/rchostakovis/atfw
AppSupportURL=https://github.com/rchostakovis/atfw/issues
AppUpdatesURL=https://github.com/rchostakovis/atfw/releases
AppCopyright=Copyright (C) 2026 Roberto Chostakovis. GNU GPL v3.
AppComments=Firewall: every program is blocked until you allow it.
VersionInfoVersion={#AppVersionFull}
VersionInfoProductName={#AppName}
VersionInfoDescription={#AppName} Setup
VersionInfoCompany=Roberto Chostakovis

; Requisito 1: sempre em Program Files (só administradores alteram), sem escolher pasta.
SetupArchitecture=x64
DefaultDirName={autopf}\atfw
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
MinVersion=10.0
; Um instalador por vez (também entre sessões).
SetupMutex=atfwSetup,Global\atfwSetup
; PATH (tarefa addtopath): avisa os programas abertos que o ambiente mudou.
ChangesEnvironment=yes
; A AtfwUI e o serviço são parados no PrepareToInstall: o Restart Manager não é necessário.
CloseApplications=no
RestartApplications=no

; Aparência: telas de boas-vindas e de conclusão, claro/escuro conforme o Windows, arte própria.
WizardStyle=modern dynamic
DisableWelcomePage=no
WizardImageFile={#WizardImages}
WizardImageFileDynamicDark={#WizardImages}
WizardSmallImageFile={#SmallImages}
WizardSmallImageFileDynamicDark={#SmallImages}
SetupIconFile={#Root}\assets\icons\AtfwUI.ico
UninstallDisplayIcon={app}\AtfwUI.exe
UninstallDisplayName={#AppName}
LicenseFile={#Root}\LICENSE

; Idioma: sempre pergunta, já com o idioma do Windows (ou o da instalação anterior) escolhido.
ShowLanguageDialog=yes
LanguageDetectionMethod=uilanguage

OutputDir={#Root}\bin\installer
OutputBaseFilename=atfw-setup-{#AppVersion}
Compression=lzma2/max
SolidCompression=yes
SetupLogging=yes

; Assinatura digital (docs/DISTRIBUICAO.md), quando houver certificado: definir a ferramenta no ISCC
;   ISCC /Satfwsign="signtool sign /fd sha256 /tr <servidor de carimbo de tempo> /td sha256 $f" atfw.iss
; e descomentar:
;SignTool=atfwsign
;SignedUninstaller=yes

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "ptbr"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"

[Messages]
en.WelcomeLabel2=This will install [name/ver] on your computer.%n%natfw blocks every program from reaching the network until you allow it. You decide, program by program, who may connect.%n%nIt is recommended that you close all other applications before continuing.
ptbr.WelcomeLabel2=Este assistente vai instalar o [name/ver] no seu computador.%n%nO atfw bloqueia o acesso de todo programa à rede até você liberá-lo. Você decide, programa por programa, quem pode se conectar.%n%nRecomenda-se fechar os outros programas antes de continuar.
es.WelcomeLabel2=Este asistente instalará [name/ver] en su equipo.%n%natfw bloquea el acceso a la red de todo programa hasta que usted lo permita. Usted decide, programa por programa, quién puede conectarse.%n%nSe recomienda cerrar las demás aplicaciones antes de continuar.

en.FinishedLabel=[name] is now protecting this computer.%n%nIts icon is in the notification area. When a program is blocked, AtfwUI shows a notice so you can allow it.
ptbr.FinishedLabel=O [name] já está protegendo este computador.%n%nO ícone dele fica na área de notificação. Quando um programa for bloqueado, a AtfwUI mostra um aviso para você liberá-lo.
es.FinishedLabel=[name] ya está protegiendo este equipo.%n%nSu icono está en el área de notificación. Cuando se bloquee un programa, AtfwUI mostrará un aviso para que pueda permitirlo.

[CustomMessages]
; Código do idioma passado à AtfwUI (os mesmos da aba Status).
en.UiLanguage=en
ptbr.UiLanguage=pt-BR
es.UiLanguage=es

en.TaskGroupWindows=Windows integration:
ptbr.TaskGroupWindows=Integração com o Windows:
es.TaskGroupWindows=Integración con Windows:

en.TaskAutostart=Start AtfwUI with Windows (in the notification area)
ptbr.TaskAutostart=Iniciar a AtfwUI com o Windows (na área de notificação)
es.TaskAutostart=Iniciar AtfwUI con Windows (en el área de notificación)

en.TaskAddToPath=Add atfw.exe to the PATH (use "atfw" in any command prompt)
ptbr.TaskAddToPath=Adicionar o atfw.exe ao PATH (usar "atfw" em qualquer prompt)
es.TaskAddToPath=Agregar atfw.exe al PATH (usar "atfw" en cualquier símbolo del sistema)

en.ManualShortcut={#AppName} - User guide
ptbr.ManualShortcut={#AppName} - Manual do usuário
es.ManualShortcut={#AppName} - Manual del usuario

en.ReadManual=Read the user guide
ptbr.ReadManual=Ler o manual do usuário
es.ReadManual=Leer el manual del usuario

en.LaunchUI=Open AtfwUI
ptbr.LaunchUI=Abrir a AtfwUI
es.LaunchUI=Abrir AtfwUI

en.BlockAllTitle=Before you install
ptbr.BlockAllTitle=Antes de instalar
es.BlockAllTitle=Antes de instalar

en.BlockAllSubtitle=At first, every connection will be blocked.
ptbr.BlockAllSubtitle=No início, todas as conexões ficam bloqueadas.
es.BlockAllSubtitle=Al principio, todas las conexiones quedan bloqueadas.

en.BlockAllText=atfw blocks every program you have not allowed, including your web browser. Right after the installation, nothing will reach the network.%n%nWhen a program is blocked, AtfwUI shows a notice: click "Allow…" for the programs you trust. You can also allow programs in the AtfwUI window.%n%nIn an emergency, to turn the firewall off, run in an administrator prompt:%n"%1\atfw.exe" panic
ptbr.BlockAllText=O atfw bloqueia todo programa que você não liberou, inclusive o navegador. Logo depois da instalação, nada vai chegar à rede.%n%nQuando um programa for bloqueado, a AtfwUI mostra um aviso: clique em "Liberar…" nos programas em que você confia. Também dá para liberar programas na janela da AtfwUI.%n%nNuma emergência, para desligar o firewall, rode num prompt de administrador:%n"%1\atfw.exe" panic
es.BlockAllText=atfw bloquea todo programa que usted no haya permitido, incluido el navegador. Justo después de la instalación, nada llegará a la red.%n%nCuando se bloquee un programa, AtfwUI mostrará un aviso: haga clic en "Permitir…" en los programas en los que confía. También puede permitir programas en la ventana de AtfwUI.%n%nEn una emergencia, para desactivar el firewall, ejecute en un símbolo del sistema de administrador:%n"%1\atfw.exe" panic

en.ReadyService=Firewall service:
ptbr.ReadyService=Serviço do firewall:
es.ReadyService=Servicio del firewall:

en.ReadyServiceInstall=Install and start AtfwService (every connection blocked until you allow it)
ptbr.ReadyServiceInstall=Instalar e iniciar o AtfwService (todas as conexões bloqueadas até você liberar)
es.ReadyServiceInstall=Instalar e iniciar AtfwService (todas las conexiones bloqueadas hasta que las permita)

en.ReadyServiceUpdate=Update AtfwService from version %1 (your rules are kept; the network stays blocked during the update)
ptbr.ReadyServiceUpdate=Atualizar o AtfwService da versão %1 (as regras ficam; a rede fica bloqueada durante a atualização)
es.ReadyServiceUpdate=Actualizar AtfwService desde la versión %1 (las reglas se conservan; la red queda bloqueada durante la actualización)

en.NewerInstalled=A newer version of {#AppName} (%1) is already installed.%n%nTo install version %2, uninstall the current one first.
ptbr.NewerInstalled=Uma versão mais nova do {#AppName} (%1) já está instalada.%n%nPara instalar a versão %2, desinstale a atual primeiro.
es.NewerInstalled=Ya hay instalada una versión más reciente de {#AppName} (%1).%n%nPara instalar la versión %2, desinstale primero la actual.

en.StopServiceFailed=Could not stop the %1 service (code %2). Try again, or restart Windows and run Setup again.
ptbr.StopServiceFailed=Não foi possível parar o serviço %1 (código %2). Tente de novo, ou reinicie o Windows e rode o instalador outra vez.
es.StopServiceFailed=No se pudo detener el servicio %1 (código %2). Inténtelo de nuevo, o reinicie Windows y vuelva a ejecutar el instalador.

en.ServiceFailed=The firewall service could not be installed or started (code %1).%n%nSee the log: %2
ptbr.ServiceFailed=Não foi possível instalar ou iniciar o serviço do firewall (código %1).%n%nVeja o registro: %2
es.ServiceFailed=No se pudo instalar o iniciar el servicio del firewall (código %1).%n%nConsulte el registro: %2

en.UninstallFailed=Could not remove the firewall service and its filters (code %1). Without this, the network could stay blocked, so the uninstall was cancelled and atfw.exe was kept.%n%nTry again. If it keeps failing, run in an administrator prompt:%n"%2\atfw.exe" panic
ptbr.UninstallFailed=Não foi possível remover o serviço do firewall e os filtros dele (código %1). Sem isso a rede poderia ficar bloqueada, então a desinstalação foi cancelada e o atfw.exe foi mantido.%n%nTente de novo. Se continuar falhando, rode num prompt de administrador:%n"%2\atfw.exe" panic
es.UninstallFailed=No se pudo quitar el servicio del firewall ni sus filtros (código %1). Sin esto, la red podría quedar bloqueada, así que la desinstalación se canceló y se conservó atfw.exe.%n%nInténtelo de nuevo. Si sigue fallando, ejecute en un símbolo del sistema de administrador:%n"%2\atfw.exe" panic

en.DeleteData=Also delete the rules and logs?%n%n%1%n%nChoose No to keep them for a future installation.
ptbr.DeleteData=Apagar também as regras e os registros?%n%n%1%n%nEscolha Não para mantê-los para uma instalação futura.
es.DeleteData=¿Eliminar también las reglas y los registros?%n%n%1%n%nElija No para conservarlos para una instalación futura.

[Tasks]
Name: "autostart"; Description: "{cm:TaskAutostart}"; GroupDescription: "{cm:TaskGroupWindows}"
Name: "addtopath"; Description: "{cm:TaskAddToPath}"; GroupDescription: "{cm:TaskGroupWindows}"
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#BinDir}\atfw.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\AtfwService.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#UiExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Root}\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"
; Manual do usuário em HTML (tools\manual\build-manual.ps1), um por idioma: abre sem internet.
Source: "{#ManualDir}\manual.*.html"; DestDir: "{app}\manual"; Flags: ignoreversion
; Só para o splash (não é instalado).
Source: "{#ArtDir}\splash.png"; Flags: dontcopy

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\AtfwUI.exe"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\AtfwUI.exe"; Tasks: desktopicon
Name: "{autoprograms}\{cm:ManualShortcut}"; Filename: "{app}\manual\manual.{cm:UiLanguage}.html"

[Run]
; Idioma e início com o Windows: gravados pela AtfwUI no HKCU do usuário que abriu o instalador
; (runasoriginaluser), não no do administrador que autorizou a elevação.
Filename: "{app}\AtfwUI.exe"; Parameters: "--setup {cm:UiLanguage} 1"; Tasks: autostart; Flags: runasoriginaluser waituntilterminated
Filename: "{app}\AtfwUI.exe"; Parameters: "--setup {cm:UiLanguage} 0"; Tasks: not autostart; Flags: runasoriginaluser waituntilterminated
Filename: "{app}\AtfwUI.exe"; Description: "{cm:LaunchUI}"; Flags: postinstall nowait runasoriginaluser skipifsilent
Filename: "{app}\manual\manual.{cm:UiLanguage}.html"; Description: "{cm:ReadManual}"; Flags: postinstall shellexec nowait runasoriginaluser skipifsilent unchecked

[Code]
const
  ServiceName = 'AtfwService';
  UninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{{#AppIdGuid}}_is1';
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';
  RunValue = 'AnotherTinyFirewall';
  EnvKey = 'SYSTEM\CurrentControlSet\Control\Session Manager\Environment';
  SplashMs = 1800;

var
  ServiceWasInstalled: Boolean;
  InstalledVersion: String;
  BlockAllPage: TWizardPage;

// --- Auxiliares ----------------------------------------------------------------------------------

function SysExe(const Name: String): String;
begin
  Result := ExpandConstant('{sys}\') + Name;
end;

function DataDir: String;
begin
  Result := ExpandConstant('{commonappdata}\atfw');
end;

// O serviço existe (parado ou rodando): sc query sai com 1060 se não existe.
function ServiceExists: Boolean;
var
  Code: Integer;
begin
  Result := Exec(SysExe('sc.exe'), 'query ' + ServiceName, '', SW_HIDE, ewWaitUntilTerminated, Code)
            and (Code = 0);
end;

// A AtfwUI (de qualquer sessão) segura o AtfwUI.exe: fecha antes de trocar ou apagar os arquivos.
procedure CloseUi;
var
  Code: Integer;
begin
  Exec(SysExe('taskkill.exe'), '/F /IM AtfwUI.exe', '', SW_HIDE, ewWaitUntilTerminated, Code);
end;

// --- PATH (tarefa addtopath) ---------------------------------------------------------------------

function SamePathEntry(const A, B: String): Boolean;
begin
  Result := CompareText(RemoveBackslashUnlessRoot(Trim(A)), RemoveBackslashUnlessRoot(Trim(B))) = 0;
end;

procedure SetInPath(const Dir: String; Present: Boolean);
var
  OldPath, NewPath, Entry: String;
  Parts: TArrayOfString;
  I: Integer;
  Found: Boolean;
begin
  if not RegQueryStringValue(HKLM, EnvKey, 'Path', OldPath) then
    OldPath := '';
  Parts := StringSplit(OldPath, [';'], stExcludeEmpty);
  NewPath := '';
  Found := False;
  for I := 0 to GetArrayLength(Parts) - 1 do
  begin
    Entry := Parts[I];
    if SamePathEntry(Entry, Dir) then
    begin
      Found := True;
      if not Present then
        Continue;
    end;
    if NewPath <> '' then
      NewPath := NewPath + ';';
    NewPath := NewPath + Entry;
  end;
  if Present and not Found then
  begin
    if NewPath <> '' then
      NewPath := NewPath + ';';
    NewPath := NewPath + Dir;
  end;
  if Found <> Present then
    RegWriteExpandStringValue(HKLM, EnvKey, 'Path', NewPath);
end;

// --- Início: versão instalada e splash ----------------------------------------------------------

function InitializeSetup: Boolean;
var
  Installed, ThisOne: Int64;
begin
  Result := True;
  if not RegQueryStringValue(HKLM, UninstallKey, 'DisplayVersion', InstalledVersion) then
    InstalledVersion := '';
  // Não volta para uma versão mais antiga por cima (o banco pode estar num formato mais novo).
  if (InstalledVersion <> '') and StrToVersion(InstalledVersion, Installed) and
     StrToVersion('{#AppVersion}', ThisOne) and (ComparePackedVersion(Installed, ThisOne) > 0) then
  begin
    SuppressibleMsgBox(FmtMessage(CustomMessage('NewerInstalled'), [InstalledVersion, '{#AppVersion}']),
                       mbError, MB_OK, IDOK);
    Result := False;
  end;
end;

procedure ShowSplash;
var
  Splash: TSetupForm;
  Image: TBitmapImage;
begin
  ExtractTemporaryFile('splash.png');
  Splash := CreateCustomForm(480, 270, True, True);
  try
    Splash.BorderStyle := bsNone;
    Splash.Position := poScreenCenter;
    Image := TBitmapImage.Create(Splash);
    Image.Parent := Splash;
    Image.Align := alClient;
    Image.Stretch := True;
    Image.PngImage.LoadFromFile(ExpandConstant('{tmp}\splash.png'));
    Splash.Show;
    Splash.Update;
    Sleep(SplashMs);
  finally
    Splash.Free;
  end;
end;

// Requisito 3: avisar que tudo fica bloqueado (só na primeira instalação).
procedure CreateBlockAllPage;
var
  Icon: TBitmapImage;
  Text: TNewStaticText;
begin
  BlockAllPage := CreateCustomPage(wpSelectTasks, CustomMessage('BlockAllTitle'),
                                   CustomMessage('BlockAllSubtitle'));
  Icon := TBitmapImage.Create(BlockAllPage);
  Icon.Parent := BlockAllPage.Surface;
  Icon.Width := ScaleX(32);
  Icon.Height := ScaleY(32);
  InitializeBitmapImageFromStockIcon(Icon, SIID_WARNING, clNone, []);

  Text := TNewStaticText.Create(BlockAllPage);
  Text.Parent := BlockAllPage.Surface;
  Text.AutoSize := False;
  Text.WordWrap := True;
  Text.Left := Icon.Width + ScaleX(12);
  Text.Top := 0;
  Text.Width := BlockAllPage.SurfaceWidth - Text.Left;
  Text.Height := BlockAllPage.SurfaceHeight;
  Text.Caption := FmtMessage(CustomMessage('BlockAllText'), [ExpandConstant('{autopf}\atfw')]);
end;

procedure InitializeWizard;
begin
  ServiceWasInstalled := ServiceExists;
  CreateBlockAllPage;
  if not WizardSilent then
    ShowSplash;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = BlockAllPage.ID) and ServiceWasInstalled;
end;

// Tela "Pronto para instalar": o que acontece com o serviço.
function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo,
  MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
var
  Service: String;
begin
  Result := MemoDirInfo;
  if MemoTasksInfo <> '' then
    Result := Result + NewLine + NewLine + MemoTasksInfo;
  if ServiceWasInstalled then
  begin
    if InstalledVersion <> '' then
      Service := FmtMessage(CustomMessage('ReadyServiceUpdate'), [InstalledVersion])
    else
      Service := FmtMessage(CustomMessage('ReadyServiceUpdate'), ['?']);
  end
  else
    Service := CustomMessage('ReadyServiceInstall');
  Result := Result + NewLine + NewLine + CustomMessage('ReadyService') + NewLine + Space + Service;
end;

// --- Instalação ----------------------------------------------------------------------------------

// Requisito 5 (atualização): para o serviço antes de trocar os arquivos. Enquanto ele está parado,
// o nega-tudo persistente continua valendo (SPEC 5.5): nada sai durante a troca.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Code: Integer;
begin
  Result := '';
  CloseUi;
  if ServiceExists then
  begin
    // net stop espera o serviço parar; sai com 2 se ele já estava parado.
    if not Exec(SysExe('net.exe'), 'stop ' + ServiceName, '', SW_HIDE, ewWaitUntilTerminated, Code) then
      Code := -1;
    if (Code <> 0) and (Code <> 2) then
      Result := FmtMessage(CustomMessage('StopServiceFailed'), [ServiceName, IntToStr(Code)]);
  end;
end;

procedure ReportServiceError(Code: Integer);
begin
  // (uma linha do [Code] que começa com "[" seria lida como seção: o array fica na mesma linha)
  SuppressibleMsgBox(FmtMessage(CustomMessage('ServiceFailed'), [IntToStr(Code), DataDir + '\service.log']),
                     mbError, MB_OK, IDOK);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Code: Integer;
begin
  if CurStep <> ssPostInstall then
    Exit;
  SetInPath(ExpandConstant('{app}'), WizardIsTaskSelected('addtopath'));
  if ServiceExists then
  begin
    // Atualização (ou instalação manual anterior em outra pasta): aponta o serviço para esta pasta
    // e o inicia de novo. Os filtros persistentes ficam o tempo todo.
    Exec(SysExe('sc.exe'),
         'config ' + ServiceName + ' binPath= "\"' + ExpandConstant('{app}\AtfwService.exe') + '\""',
         '', SW_HIDE, ewWaitUntilTerminated, Code);
    if not Exec(SysExe('net.exe'), 'start ' + ServiceName, '', SW_HIDE, ewWaitUntilTerminated, Code) then
      Code := -1;
    if (Code <> 0) and (Code <> 2) then
      ReportServiceError(Code);
  end
  else
  begin
    if not Exec(ExpandConstant('{app}\AtfwService.exe'), 'install', '', SW_HIDE,
                ewWaitUntilTerminated, Code) then
      Code := -1;
    if Code <> 0 then
      ReportServiceError(Code);
  end;
end;

// --- Desinstalação -------------------------------------------------------------------------------

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Code: Integer;
  Ok: Boolean;
begin
  if CurUninstallStep = usUninstall then
  begin
    CloseUi;
    // Requisito 2: remover os filtros da WFP; o nega-tudo é persistente e de boot, e sem isso a
    // máquina ficaria sem rede. Sem o serviço (removido à mão), o atfw panic remove o que sobrou.
    if ServiceExists then
      Ok := Exec(ExpandConstant('{app}\AtfwService.exe'), 'uninstall', '', SW_HIDE,
                 ewWaitUntilTerminated, Code)
    else
      Ok := Exec(ExpandConstant('{app}\atfw.exe'), 'panic', '', SW_HIDE, ewWaitUntilTerminated, Code);
    if not Ok then
      Code := -1;
    if Code <> 0 then
    begin
      SuppressibleMsgBox(FmtMessage(CustomMessage('UninstallFailed'), [IntToStr(Code), ExpandConstant('{app}')]),
                         mbCriticalError, MB_OK, IDOK);
      Abort;
    end;
    SetInPath(ExpandConstant('{app}'), False);
    // Início com o Windows do usuário atual (o de outro usuário, se a elevação foi com outra conta,
    // fica apontando para um arquivo que não existe: o Windows só o ignora).
    RegDeleteValue(HKCU, RunKey, RunValue);
  end
  else if CurUninstallStep = usPostUninstall then
  begin
    // Requisito 4: o banco fica, a não ser que o usuário peça para apagar.
    if DirExists(DataDir) and not UninstallSilent and
       (MsgBox(FmtMessage(CustomMessage('DeleteData'), [DataDir]), mbConfirmation,
               MB_YESNO or MB_DEFBUTTON2) = IDYES) then
      DelTree(DataDir, True, True, True);
  end;
end;
