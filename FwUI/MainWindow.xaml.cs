using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using FwUI.Model;
using FwUI.Services;
using FwUI.Windows;

namespace FwUI;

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
        Closing += OnClosing;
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
        StatusText.Text = "Selecione uma regra.";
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
                            $"\"{rule.Name}\" é uma regra de sistema. Desativá-la pode cortar a rede deste computador.\n\nDesativar mesmo assim?",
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
            MessageBox.Show(this, "Regras que vêm com o firewall só podem ser ativadas ou desativadas.",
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
            MessageBox.Show(this, "Regras que vêm com o firewall não podem ser excluídas; desative-as.",
                            "Firewall", MessageBoxButton.OK, MessageBoxImage.Information);
            return;
        }
        if (MessageBox.Show(this, $"Excluir a regra \"{rule.Name}\"?", "Firewall",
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
        StatusText.Text = "Selecione um programa.";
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
            StatusText.Text = "Removido da lista: o próximo bloqueio volta a gerar aviso.";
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
        StatusText.Text = "Selecione um bloqueio.";
        return null;
    }

    private async void OnAllowBlock(object sender, RoutedEventArgs e)
    {
        if (SelectedBlock() is { } block && Owned(RuleWizard.FromEvent(block.Last)).ShowDialog() == true)
        {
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
            StatusText.Text = "Programa desconhecido: não dá para negar.";
            return;
        }
        if (await CallAsync("denyProgram", new JsonObject { ["path"] = block.AppPath }) is not null)
        {
            StatusText.Text = $"{block.Program} negado: continua bloqueado e não gera mais aviso.";
            await LoadBlocksAsync();
        }
    }

    // --- Status -------------------------------------------------------------------

    private async Task LoadStatusAsync()
    {
        var connection = _app.Subscription.Connected
            ? "Avisos de bloqueio: recebendo do serviço."
            : "Avisos de bloqueio: sem conexão com o serviço.";
        if (await CallAsync("status") is not JsonObject s)
        {
            StatusDetails.Text = "Serviço: não está rodando. A rede NÃO está protegida pelo firewall.\n" + connection;
            return;
        }
        var lines = new List<string>
        {
            $"Serviço:     rodando (versão {Json.Str(s, "version")}, desde {Fmt.LocalTime(Json.Str(s, "startedAt"))})",
            $"Regras:      {Json.Int(s, "rulesEnabled")} ativas de {Json.Int(s, "rulesTotal")}",
            Json.Bool(s, "wfp")
                ? $"Filtros WFP: {Json.Int(s, "blockFilters")} de bloqueio + {Json.Int(s, "permitFilters")} de permissão"
                : "Filtros WFP: nenhum (serviço em modo de teste sem WFP)",
            $"Bloqueios:   {Json.Int(s, "events")} registrados",
            connection,
        };
        lines.AddRange(Json.Strings(s, "warnings").Select(w => "Aviso: " + w));
        StatusDetails.Text = string.Join("\n", lines);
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
            StatusText.Text = "Não foi possível alterar o início automático: " + ex.Message;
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
