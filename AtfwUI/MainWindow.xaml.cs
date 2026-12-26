using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Media;
using AtfwUI.Localization;
using AtfwUI.Model;
using AtfwUI.Services;
using AtfwUI.Windows;

namespace AtfwUI;

/// <summary>Janela principal (SPEC 10): Regras, Programas negados, Bloqueios e Status.</summary>
public partial class MainWindow : Window
{
    private readonly App _app;
    private readonly ObservableCollection<BlockGroup> _blocks = [];
    private readonly Dictionary<string, BlockGroup> _blockIndex = [];
    private bool _blocksLoaded;

    public MainWindow(App app)
    {
        InitializeComponent();
        _app = app;

        var blocksView = new ListCollectionView(_blocks);
        blocksView.SortDescriptions.Add(new SortDescription(nameof(BlockGroup.LastTime), ListSortDirection.Descending));
        blocksView.IsLiveSorting = true;
        blocksView.LiveSortingProperties.Add(nameof(BlockGroup.LastTime));
        BlocksGrid.ItemsSource = blocksView;

        NotifyBox.IsChecked = _app.Notifier.Enabled;
        AutostartBox.IsChecked = Autostart.Enabled;
        LanguageBox.ItemsSource = Loc.Languages;
        LanguageBox.SelectedItem = Loc.Languages.First(l => l.Code == Loc.Instance.Language);
        Loc.Instance.LanguageChanged += OnLanguageApplied;
        Closing += OnClosing;
        FillHotkeys();
        UpdateMode();
    }

    // --- Bloquear tudo e liberar tudo ---------------------------------------------------

    private static readonly Brush LockdownBrush = new SolidColorBrush(Color.FromRgb(0xC6, 0x28, 0x28));
    private static readonly Brush AllowAllBrush = new SolidColorBrush(Color.FromRgb(0xB4, 0x53, 0x09));

    /// <summary>Faixa do topo: o que vale no momento e os botões para mudar.</summary>
    public void UpdateMode()
    {
        var mode = _app.Mode;
        var hotkey = _app.Hotkey.DisplayText;
        ModeBar.Background = mode switch
        {
            FirewallMode.Lockdown => LockdownBrush,
            FirewallMode.AllowAll => AllowAllBrush,
            _ => Brushes.Transparent,
        };
        ModeText.Foreground = mode == FirewallMode.Normal ? Brushes.Gray : Brushes.White;
        ModeText.Text = mode switch
        {
            FirewallMode.Lockdown => Loc.T("Lockdown_On"),
            FirewallMode.AllowAll => Loc.T("AllowAll_On"),
            _ => hotkey.Length > 0 ? Loc.T("Lockdown_HelpHotkey", hotkey) : Loc.T("Lockdown_Help"),
        };
        static Visibility When(bool visible) => visible ? Visibility.Visible : Visibility.Collapsed;
        NormalButton.Visibility = When(mode != FirewallMode.Normal);
        AllowAllButton.Visibility = When(mode == FirewallMode.Normal);
        LockdownButton.Visibility = When(mode != FirewallMode.Lockdown);
    }

    private async void OnLockdown(object sender, RoutedEventArgs e) => await ChangeModeAsync(_app.StartLockdownAsync);
    private async void OnAllowAll(object sender, RoutedEventArgs e) => await ChangeModeAsync(_app.StartAllowAllAsync);
    private async void OnBackToNormal(object sender, RoutedEventArgs e) => await ChangeModeAsync(_app.BackToNormalAsync);

    private async Task ChangeModeAsync(Func<Task> change)
    {
        ModeButtons.IsEnabled = false;
        try
        {
            await change();
        }
        finally
        {
            ModeButtons.IsEnabled = true;
        }
        await RefreshCurrentAsync();
    }

    private bool _fillingHotkeys;

    private void FillHotkeys()
    {
        _fillingHotkeys = true;  // refeita ao trocar o idioma ("Nenhum")
        HotkeyBox.ItemsSource = null;
        HotkeyBox.ItemsSource = LockdownHotkey.Options;
        HotkeyBox.SelectedItem = _app.Hotkey.Current;
        _fillingHotkeys = false;
        UpdateHotkeyError();
    }

    private void UpdateHotkeyError() =>
        HotkeyError.Visibility = _app.Hotkey.Active || _app.Hotkey.Current.Key == 0 ? Visibility.Collapsed
                                                                                   : Visibility.Visible;

    private void OnHotkeyChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_fillingHotkeys || HotkeyBox.SelectedItem is not HotkeyOption option)
        {
            return;
        }
        _app.Hotkey.Select(option);
        _app.RefreshHotkeyText();
        UpdateHotkeyError();
        UpdateMode();
    }

    private void OnClosing(object? sender, CancelEventArgs e)
    {
        if (!_app.Exiting)
        {
            e.Cancel = true;  // fechar = esconder; o programa continua na bandeja
            Hide();
        }
    }

    // --- Comunicação com o serviço ---------------------------------------------------

    private async Task<JsonNode?> CallAsync(string cmd, JsonObject? args = null)
    {
        try
        {
            var result = await Task.Run(() => PipeClient.Call(cmd, args));
            StatusText.Text = "";
            return result;
        }
        catch (ServiceException ex)
        {
            StatusText.Text = ex.Message;
            return null;
        }
    }

    private async Task ApplyAsync(params JsonObject[] requests)
    {
        if (await Elevation.ApplyAsync(requests))
        {
            await RefreshCurrentAsync();
        }
    }

    public async Task RefreshCurrentAsync()
    {
        if (Tabs.SelectedItem == RulesTab) await LoadRulesAsync();
        else if (Tabs.SelectedItem == DeniedTab) await LoadDeniedAsync();
        else if (Tabs.SelectedItem == BlocksTab) await LoadBlocksAsync();
        else await LoadStatusAsync();
    }

    private async void OnTabChanged(object sender, SelectionChangedEventArgs e)
    {
        if (e.Source == Tabs)
        {
            await RefreshCurrentAsync();
        }
    }

    private async void OnRefresh(object sender, RoutedEventArgs e) => await RefreshCurrentAsync();

    private void OnManual(object sender, RoutedEventArgs e) => Services.Manual.Open();

    // --- Regras ------------------------------------------------------------------

    private async Task LoadRulesAsync()
    {
        if (await CallAsync("listRules", new JsonObject { ["all"] = true }) is not JsonArray array)
        {
            return;
        }
        var rules = array.Where(n => n is not null).Select(n => new RuleItem(n!))
                         .OrderBy(r => r.CategoryOrder).ThenBy(r => r.Id).ToList();
        var view = new ListCollectionView(rules);
        view.GroupDescriptions.Add(new PropertyGroupDescription(nameof(RuleItem.CategoryLabel)));
        RulesGrid.ItemsSource = view;
    }

    private RuleItem? SelectedRule()
    {
        if (RulesGrid.SelectedItem is RuleItem rule)
        {
            return rule;
        }
        StatusText.Text = Loc.T("Msg_SelectRule");
        return null;
    }

    private async void OnToggleRule(object sender, RoutedEventArgs e)
    {
        if (SelectedRule() is not { } rule)
        {
            return;
        }
        if (rule.Enabled && rule.Category == "system" &&
            MessageBox.Show(this,
                            Loc.T("Msg_DisableSystemRule", rule.Name),
                            "Firewall", MessageBoxButton.YesNo, MessageBoxImage.Warning) != MessageBoxResult.Yes)
        {
            return;
        }
        await ApplyAsync(Elevation.Request("setRuleEnabled",
                                           new JsonObject { ["id"] = rule.Id, ["enabled"] = !rule.Enabled }));
    }

    private async void OnNewRule(object sender, RoutedEventArgs e)
    {
        if (RuleWizard.New() is { } w && Owned(w).ShowDialog() == true)
        {
            await RefreshCurrentAsync();
        }
    }

    private async void OnEditRule(object sender, RoutedEventArgs e)
    {
        if (SelectedRule() is not { } rule)
        {
            return;
        }
        if (rule.Builtin)
        {
            MessageBox.Show(this, Loc.T("Msg_BuiltinToggleOnly"),
                            "Firewall", MessageBoxButton.OK, MessageBoxImage.Information);
            return;
        }
        if (Owned(RuleWizard.Edit(rule)).ShowDialog() == true)
        {
            await RefreshCurrentAsync();
        }
    }

    private async void OnDeleteRule(object sender, RoutedEventArgs e)
    {
        if (SelectedRule() is not { } rule)
        {
            return;
        }
        if (rule.Builtin)
        {
            MessageBox.Show(this, Loc.T("Msg_BuiltinNoDelete"),
                            "Firewall", MessageBoxButton.OK, MessageBoxImage.Information);
            return;
        }
        if (MessageBox.Show(this, Loc.T("Msg_DeleteRule", rule.Name), "Firewall",
                            MessageBoxButton.YesNo, MessageBoxImage.Question) == MessageBoxResult.Yes)
        {
            await ApplyAsync(Elevation.Request("deleteRule", new JsonObject { ["id"] = rule.Id }));
        }
    }

    // --- Programas negados --------------------------------------------------------

    private async Task LoadDeniedAsync()
    {
        if (await CallAsync("listDenied") is JsonArray array)
        {
            DeniedGrid.ItemsSource = array.Where(n => n is not null).Select(n => new DeniedItem(n!)).ToList();
        }
    }

    private DeniedItem? SelectedDenied()
    {
        if (DeniedGrid.SelectedItem is DeniedItem d)
        {
            return d;
        }
        StatusText.Text = Loc.T("Msg_SelectProgram");
        return null;
    }

    private async void OnAllowDenied(object sender, RoutedEventArgs e)
    {
        if (SelectedDenied() is not { } denied)
        {
            return;
        }
        // O último bloqueio do programa serve de base para a sugestão de portas.
        BlockEventItem? last = null;
        if (await CallAsync("listEvents", new JsonObject { ["last"] = 2000 }) is JsonArray events)
        {
            last = events.Where(n => n is not null).Select(n => new BlockEventItem(n!))
                         .LastOrDefault(ev => ev.Direction == "out" && Fmt.ProgramKey(ev.AppPath) == denied.Path);
        }
        // Criar a regra tira o programa da lista (o serviço faz isso).
        if (Owned(RuleWizard.ForProgram(denied.Path, last)).ShowDialog() == true)
        {
            _app.Notifier.OnRuleSaved(denied.Path);
            await RefreshCurrentAsync();
        }
    }

    private async void OnUndeny(object sender, RoutedEventArgs e)
    {
        if (SelectedDenied() is not { } denied)
        {
            return;
        }
        if (await CallAsync("undenyProgram", new JsonObject { ["path"] = denied.Path }) is not null)
        {
            StatusText.Text = Loc.T("Msg_Undenied");
            await LoadDeniedAsync();
        }
    }

    // --- Bloqueios ------------------------------------------------------------------

    private async Task LoadBlocksAsync()
    {
        if (await CallAsync("listEvents", new JsonObject { ["last"] = 5000 }) is not JsonArray array)
        {
            return;
        }
        _blocks.Clear();
        _blockIndex.Clear();
        foreach (var node in array)
        {
            if (node is not null)
            {
                AddBlock(new BlockEventItem(node));
            }
        }
        _blocksLoaded = true;
    }

    private void AddBlock(BlockEventItem e)
    {
        var key = BlockGroup.KeyOf(e);
        if (_blockIndex.TryGetValue(key, out var group))
        {
            group.Add(e);
        }
        else
        {
            group = new BlockGroup(e);
            _blockIndex[key] = group;
            _blocks.Add(group);
        }
    }

    /// <summary>Bloqueio recebido ao vivo (thread da interface).</summary>
    public void OnBlock(BlockEventItem e)
    {
        if (_blocksLoaded)
        {
            AddBlock(e);
        }
    }

    private BlockGroup? SelectedBlock()
    {
        if (BlocksGrid.SelectedItem is BlockGroup g)
        {
            return g;
        }
        StatusText.Text = Loc.T("Msg_SelectBlock");
        return null;
    }

    private async void OnAllowBlock(object sender, RoutedEventArgs e)
    {
        if (SelectedBlock() is { } block && Owned(RuleWizard.FromEvent(block.Last)).ShowDialog() == true)
        {
            _app.Notifier.OnRuleSaved(block.AppPath);
            await RefreshCurrentAsync();
        }
    }

    private async void OnDenyBlock(object sender, RoutedEventArgs e)
    {
        if (SelectedBlock() is not { } block)
        {
            return;
        }
        if (string.IsNullOrEmpty(block.AppPath))
        {
            StatusText.Text = Loc.T("Msg_UnknownProgramCantDeny");
            return;
        }
        if (await CallAsync("denyProgram", new JsonObject { ["path"] = block.AppPath }) is not null)
        {
            StatusText.Text = Loc.T("Msg_Denied", block.Program);
            await LoadBlocksAsync();
        }
    }

    /// <summary>Apaga todos os bloqueios registrados no banco (exige administrador: UAC).</summary>
    private async void OnClearBlocks(object sender, RoutedEventArgs e)
    {
        if (MessageBox.Show(this, Loc.T("Msg_ClearBlocks"), "Firewall",
                            MessageBoxButton.YesNo, MessageBoxImage.Warning, MessageBoxResult.No) != MessageBoxResult.Yes)
        {
            return;
        }
        if (await Elevation.ApplyAsync(Elevation.Request("clearEvents", new JsonObject())))
        {
            await LoadBlocksAsync();
            StatusText.Text = Loc.T("Msg_BlocksCleared");
        }
    }

    // --- Status -------------------------------------------------------------------

    private async Task LoadStatusAsync()
    {
        var connection = Loc.T(_app.Subscription.Connected ? "Status_Receiving" : "Status_NoConnection");
        // Rótulos alinhados (fonte de largura fixa); o tamanho muda com o idioma.
        string[] labelKeys = ["Status_Service", "Status_Rules", "Status_Filters", "Status_Blocks"];
        var width = labelKeys.Max(k => Loc.T(k).Length) + 1;
        string Line(string labelKey, string value) => Loc.T(labelKey).PadRight(width) + value;

        if (await CallAsync("status") is not JsonObject s)
        {
            StatusDetails.Text = Line("Status_Service", Loc.T("Status_ServiceNotRunning")) + "\n" + connection;
            return;
        }
        var lines = new List<string>
        {
            Line("Status_Service", Loc.T("Status_ServiceRunning", Json.Str(s, "version"),
                                         Fmt.LocalTime(Json.Str(s, "startedAt")))),
            Line("Status_Rules", Loc.T("Status_RulesValue", Json.Int(s, "rulesEnabled"), Json.Int(s, "rulesTotal"))),
            Line("Status_Filters", Json.Bool(s, "wfp")
                ? Loc.T("Status_FiltersValue", Json.Int(s, "blockFilters"), Json.Int(s, "permitFilters"),
                        Json.Int(s, "bootFilters"))
                : Loc.T("Status_FiltersNone")),
            Line("Status_Blocks", Loc.T("Status_BlocksValue", Json.Int(s, "events"))),
            connection,
        };
        lines.AddRange(ServiceText.Warnings(s).Select(w => Loc.T("Status_Warning", w)));
        StatusDetails.Text = string.Join("\n", lines);
    }

    private void OnLanguageChanged(object sender, SelectionChangedEventArgs e)
    {
        if (LanguageBox.SelectedItem is LanguageOption option && option.Code != Loc.Instance.Language)
        {
            Loc.Instance.SetLanguage(option.Code, save: true);
        }
    }

    /// <summary>
    /// Idioma trocado: o XAML se atualiza sozinho; os textos montados no código (grades, status)
    /// são refeitos recarregando as listas.
    /// </summary>
    private async void OnLanguageApplied()
    {
        StatusText.Text = "";
        FillHotkeys();
        UpdateMode();
        RulesGrid.ItemsSource = null;
        DeniedGrid.ItemsSource = null;
        _blocks.Clear();
        _blockIndex.Clear();
        _blocksLoaded = false;
        await RefreshCurrentAsync();
    }

    private void OnNotifyChanged(object sender, RoutedEventArgs e) =>
        _app.Notifier.Enabled = NotifyBox.IsChecked == true;

    private void OnAutostartChanged(object sender, RoutedEventArgs e)
    {
        try
        {
            Autostart.Enabled = AutostartBox.IsChecked == true;
        }
        catch (Exception ex) when (ex is UnauthorizedAccessException or System.Security.SecurityException)
        {
            StatusText.Text = Loc.T("Msg_AutostartFailed", ex.Message);
            AutostartBox.IsChecked = Autostart.Enabled;
        }
    }

    private T Owned<T>(T window) where T : Window
    {
        if (IsVisible)
        {
            window.Owner = this;
            window.WindowStartupLocation = WindowStartupLocation.CenterOwner;
        }
        return window;
    }
}
