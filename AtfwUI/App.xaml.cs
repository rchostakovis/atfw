using System.Windows;
using AtfwUI.Localization;
using AtfwUI.Model;
using AtfwUI.Services;
using Forms = System.Windows.Forms;

namespace AtfwUI;

/// <summary>
/// AtfwUI: roda na sessão do usuário, sem elevação, com ícone na bandeja; assina os bloqueios do
/// serviço e mostra o aviso "Liberar / Não liberar" (SPEC 10).
///
/// Linha de comando:
///   AtfwUI.exe                 abre a janela (ou mostra a que já está aberta)
///   AtfwUI.exe --tray          só na bandeja (início com o Windows)
///   AtfwUI.exe --apply &lt;b64&gt;   cópia elevada que grava uma alteração (Elevation) e sai
///   AtfwUI.exe --setup &lt;idioma&gt; &lt;0|1&gt;   (instalador) idioma, se ainda não escolhido, e início com o Windows; sai
///   --pipe &lt;nome&gt;            outro pipe (desenvolvimento; o mesmo que ATFW_PIPE)
///   --lang &lt;código&gt;          idioma só desta execução (en, pt-BR, es); a cópia elevada recebe o da interface
/// </summary>
public partial class App : Application
{
    private const string InstanceName = @"Local\atfw-AtfwUI";
    private const string ShowEventName = @"Local\atfw-AtfwUI-show";

    private Mutex? _instance;
    private EventWaitHandle? _showEvent;
    private RegisteredWaitHandle? _showWait;
    private Forms.NotifyIcon? _tray;
    private System.Drawing.Icon? _trayIconOn;
    private System.Drawing.Icon? _trayIconOff;
    private System.Drawing.Icon? _trayIconLocked;
    private System.Drawing.Icon? _trayIconOpen;
    private MainWindow? _main;
    private Forms.ToolStripItem? _trayOpen;
    private Forms.ToolStripItem? _trayExit;
    private Forms.ToolStripItem? _trayManual;
    private Forms.ToolStripMenuItem? _trayLockdown;
    private Forms.ToolStripItem? _trayAllowAll;
    private Forms.ToolStripItem? _trayNormal;
    private LockdownHotkey? _hotkey;
    private bool _connected;

    public Notifier Notifier { get; } = new();
    public EventSubscription Subscription { get; } = new();
    public bool Exiting { get; private set; }
    /// <summary>Normal, bloquear tudo ou liberar tudo, segundo o serviço.</summary>
    public FirewallMode Mode { get; private set; }
    public LockdownHotkey Hotkey => _hotkey!;

    protected override void OnStartup(StartupEventArgs e)
    {
        base.OnStartup(e);
        var args = e.Args;

        var pipe = Array.IndexOf(args, "--pipe");
        if (pipe >= 0 && pipe + 1 < args.Length)
        {
            Environment.SetEnvironmentVariable("ATFW_PIPE", args[pipe + 1]);
        }

        // Idioma: o escolhido na aba Status (padrão: inglês); --lang vale só para esta execução.
        var lang = Array.IndexOf(args, "--lang");
        Loc.Instance.SetLanguage(lang >= 0 && lang + 1 < args.Length ? args[lang + 1] : Loc.Saved(), save: false);

        var apply = Array.IndexOf(args, "--apply");
        if (apply >= 0)
        {
            Shutdown(apply + 1 < args.Length ? Elevation.ApplyFromArgument(args[apply + 1]) : 2);
            return;
        }

        // Chamado pelo instalador como o usuário original (não o administrador): grava o idioma do
        // instalador, se o usuário ainda não escolheu um, e liga/desliga o início com o Windows.
        var setup = Array.IndexOf(args, "--setup");
        if (setup >= 0)
        {
            Shutdown(SetupUser(args.Skip(setup + 1).ToArray()));
            return;
        }

        // Uma instância por sessão: a segunda só pede à primeira para mostrar a janela.
        _instance = new Mutex(true, InstanceName, out var first);
        if (!first)
        {
            try
            {
                using var show = EventWaitHandle.OpenExisting(ShowEventName);
                show.Set();
            }
            catch (WaitHandleCannotBeOpenedException)
            {
            }
            Shutdown(0);
            return;
        }
        _showEvent = new EventWaitHandle(false, EventResetMode.AutoReset, ShowEventName);
        _showWait = ThreadPool.RegisterWaitForSingleObject(
            _showEvent, (_, _) => Dispatcher.BeginInvoke(ShowMain), null, Timeout.Infinite, false);

        Autostart.Refresh();
        _hotkey = new LockdownHotkey();
        _hotkey.Pressed += OnHotkey;
        CreateTray();
        _main = new MainWindow(this);
        Notifier.DecisionMade += () => _ = _main.RefreshCurrentAsync();
        Loc.Instance.LanguageChanged += OnLanguageChanged;
        Subscription.EventReceived += ev => Dispatcher.BeginInvoke(() => OnBlock(ev));
        Subscription.ConnectionChanged += connected => Dispatcher.BeginInvoke(() => SetTrayState(connected));
        Subscription.ModeReceived += mode => Dispatcher.BeginInvoke(() => SetMode(mode));
        Subscription.Start();

        if (!args.Contains("--tray"))
        {
            ShowMain();
        }
#if DEBUG
        // Só no build Debug: injeta bloqueios falsos para ver o aviso sem a WFP.
        if (args.Contains("--demo-block"))
        {
            foreach (var (path, port) in new[] { (@"C:\Program Files\Mozilla Firefox\firefox.exe", 443),
                                                 (@"C:\Tools\app.exe", 8080) })
            {
                OnBlock(new BlockEventItem(new System.Text.Json.Nodes.JsonObject
                {
                    ["id"] = 0, ["time"] = DateTime.UtcNow.ToString("yyyy-MM-ddTHH:mm:ss.fffZ"),
                    ["direction"] = "out", ["appPath"] = path, ["protocol"] = 6,
                    ["remoteAddress"] = "93.184.215.14", ["remotePort"] = port,
                }));
            }
        }
#endif
    }

    /// <summary>--setup &lt;idioma&gt; &lt;0|1&gt;: retorna 0 se gravou tudo, 1 se algo falhou, 2 se faltam argumentos.</summary>
    private static int SetupUser(string[] args)
    {
        if (args.Length < 2 || args[1] is not ("0" or "1"))
        {
            return 2;
        }
        var code = 0;
        if (!Loc.HasSaved())
        {
            Loc.Instance.SetLanguage(args[0], save: true);
        }
        try
        {
            Autostart.Enabled = args[1] == "1";
        }
        catch (Exception ex) when (ex is System.Security.SecurityException or UnauthorizedAccessException
                                       or System.IO.IOException)
        {
            code = 1;
        }
        return code;
    }

    private void OnBlock(BlockEventItem e)
    {
        Notifier.OnBlock(e);
        _main?.OnBlock(e);
    }

    // --- Bloquear tudo e liberar tudo ---------------------------------------------------------------

    /// <summary>Bloqueia tudo, na hora e sem UAC. Uma falha não pode passar despercebida.</summary>
    public async Task StartLockdownAsync()
    {
        try
        {
            await Task.Run(() => PipeClient.Call("lockdown"));
            SetMode(FirewallMode.Lockdown);
        }
        catch (ServiceException ex)
        {
            ShowMain();
            MessageBox.Show(_main!, Loc.T("Lockdown_Failed", ex.Message), "Firewall",
                            MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }

    /// <summary>Libera tudo até voltar ao normal ou o serviço parar (confirmação e UAC).</summary>
    public async Task StartAllowAllAsync()
    {
        ShowMain();
        if (MessageBox.Show(_main!, Loc.T("AllowAll_Confirm"), "Firewall", MessageBoxButton.YesNo,
                            MessageBoxImage.Warning, MessageBoxResult.No) == MessageBoxResult.Yes &&
            await Elevation.ApplyAsync(Elevation.Request("allowAll", new System.Text.Json.Nodes.JsonObject())))
        {
            SetMode(FirewallMode.AllowAll);
        }
    }

    /// <summary>Volta ao normal. Só desfazer o bloqueio total exige administrador (UAC).</summary>
    public async Task BackToNormalAsync()
    {
        if (Mode == FirewallMode.Lockdown)
        {
            if (await Elevation.ApplyAsync(Elevation.Request("endLockdown", new System.Text.Json.Nodes.JsonObject())))
            {
                SetMode(FirewallMode.Normal);
            }
            return;
        }
        try
        {
            await Task.Run(() => PipeClient.Call("endAllowAll"));
            SetMode(FirewallMode.Normal);
        }
        catch (ServiceException ex)
        {
            ShowMain();
            MessageBox.Show(_main!, Loc.T("Apply_Failed", ex.Message), "Firewall",
                            MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }

    // O atalho só bloqueia; já bloqueado, mostra a janela, onde está o botão de voltar ao normal.
    private void OnHotkey()
    {
        if (Mode == FirewallMode.Lockdown)
        {
            ShowMain();
        }
        else
        {
            _ = StartLockdownAsync();
        }
    }

    private void SetMode(FirewallMode mode)
    {
        if (Mode == mode)
        {
            return;
        }
        Mode = mode;
        Notifier.Paused = mode != FirewallMode.Normal;
        SetTrayState(_connected);
        _main?.UpdateMode();
        _tray?.ShowBalloonTip(5000, "Another Tiny Firewall", Loc.T(mode switch
                              {
                                  FirewallMode.Lockdown => "Lockdown_On",
                                  FirewallMode.AllowAll => "AllowAll_On",
                                  _ => "Mode_Normal",
                              }),
                              mode == FirewallMode.Normal ? Forms.ToolTipIcon.Info : Forms.ToolTipIcon.Warning);
    }

    /// <summary>Atalho trocado: atualiza o texto do menu.</summary>
    public void RefreshHotkeyText()
    {
        if (_trayLockdown is not null)
        {
            _trayLockdown.ShortcutKeyDisplayString = Hotkey.DisplayText;
        }
    }

    private void CreateTray()
    {
        var menu = new Forms.ContextMenuStrip();
        _trayOpen = menu.Items.Add(Loc.T("Tray_Open"), null, (_, _) => ShowMain());
        _trayManual = menu.Items.Add(Loc.T("Menu_Manual"), null, (_, _) => Manual.Open());
        menu.Items.Add(new Forms.ToolStripSeparator());
        _trayLockdown = new Forms.ToolStripMenuItem(Loc.T("Btn_Lockdown"), null, (_, _) => _ = StartLockdownAsync());
        menu.Items.Add(_trayLockdown);
        _trayAllowAll = menu.Items.Add(Loc.T("Btn_AllowAll"), null, (_, _) => _ = StartAllowAllAsync());
        _trayNormal = menu.Items.Add(Loc.T("Btn_BackToNormal"), null, (_, _) => _ = BackToNormalAsync());
        RefreshHotkeyText();
        menu.Items.Add(new Forms.ToolStripSeparator());
        _trayExit = menu.Items.Add(Loc.T("Tray_Exit"), null, (_, _) => ExitApp());
        _trayIconOn = LoadTrayIcon("AtfwUI.Tray.ico");
        _trayIconOff = LoadTrayIcon("AtfwUI.TrayOff.ico");
        _trayIconLocked = LoadTrayIcon("AtfwUI.TrayLocked.ico");
        _trayIconOpen = LoadTrayIcon("AtfwUI.TrayOpen.ico");
        _tray = new Forms.NotifyIcon
        {
            Icon = _trayIconOff,
            Text = "Another Tiny Firewall",
            ContextMenuStrip = menu,
            Visible = true,
        };
        _tray.DoubleClick += (_, _) => ShowMain();
        SetTrayState(false);
    }

    private void SetTrayState(bool connected)
    {
        _connected = connected;
        if (_tray is not null)
        {
            (_tray.Text, _tray.Icon) = (connected, Mode) switch
            {
                (false, _) => (Loc.T("Tray_NoService"), _trayIconOff),
                (_, FirewallMode.Lockdown) => (Loc.T("Tray_Lockdown"), _trayIconLocked),
                (_, FirewallMode.AllowAll) => (Loc.T("Tray_AllowAll"), _trayIconOpen),
                _ => (Loc.T("Tray_Active"), _trayIconOn),
            };
        }
        if (_trayLockdown is not null) _trayLockdown.Enabled = Mode != FirewallMode.Lockdown;
        if (_trayAllowAll is not null) _trayAllowAll.Enabled = Mode == FirewallMode.Normal;
        if (_trayNormal is not null) _trayNormal.Enabled = Mode != FirewallMode.Normal;
    }

    // Ícone embutido no tamanho pequeno do sistema (16 px a 100%, maior com DPI alto).
    private static System.Drawing.Icon LoadTrayIcon(string name)
    {
        using var stream = typeof(App).Assembly.GetManifestResourceStream(name)
            ?? throw new InvalidOperationException("missing resource " + name);
        return new System.Drawing.Icon(stream, Forms.SystemInformation.SmallIconSize);
    }

    private void OnLanguageChanged()
    {
        if (_trayOpen is not null) _trayOpen.Text = Loc.T("Tray_Open");
        if (_trayExit is not null) _trayExit.Text = Loc.T("Tray_Exit");
        if (_trayManual is not null) _trayManual.Text = Loc.T("Menu_Manual");
        if (_trayLockdown is not null) _trayLockdown.Text = Loc.T("Btn_Lockdown");
        if (_trayAllowAll is not null) _trayAllowAll.Text = Loc.T("Btn_AllowAll");
        if (_trayNormal is not null) _trayNormal.Text = Loc.T("Btn_BackToNormal");
        SetTrayState(_connected);
        Notifier.RefreshTexts();
    }

    private async void ShowMain()
    {
        if (_main is null)
        {
            return;
        }
        if (!_main.IsVisible)
        {
            _main.Show();
        }
        if (_main.WindowState == WindowState.Minimized)
        {
            _main.WindowState = WindowState.Normal;
        }
        _main.Activate();
        await _main.RefreshCurrentAsync();
    }

    private void ExitApp()
    {
        Exiting = true;
        Shutdown(0);
    }

    protected override void OnExit(ExitEventArgs e)
    {
        Exiting = true;
        _showWait?.Unregister(null);
        _showEvent?.Dispose();
        _hotkey?.Dispose();
        Subscription.Dispose();
        Notifier.Close();
        if (_tray is not null)
        {
            _tray.Visible = false;
            _tray.Dispose();
        }
        _trayIconOn?.Dispose();
        _trayIconOff?.Dispose();
        _trayIconLocked?.Dispose();
        _trayIconOpen?.Dispose();
        _main?.Close();
        _instance?.Dispose();
        base.OnExit(e);
    }
}
