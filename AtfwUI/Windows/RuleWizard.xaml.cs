using System.IO;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using AtfwUI.Localization;
using AtfwUI.Model;
using AtfwUI.Services;

namespace AtfwUI.Windows;

/// <summary>
/// Assistente de regra (SPEC 10): cria uma regra do usuário (ou altera uma existente).
/// Gravar pede UAC (Elevation). DialogResult = true quando gravou.
/// </summary>
public partial class RuleWizard : Window
{
    private readonly RuleItem? _editing;
    private bool _loading = true;
    private bool _offerDns;  // o programa também tentou DNS direto (UDP 53)

    private RuleWizard(RuleItem? editing)
    {
        InitializeComponent();
        _editing = editing;
        Loaded += (_, _) =>
        {
            _loading = false;
            Refresh();
        };
    }

    /// <summary>Regra nova, em branco.</summary>
    public static RuleWizard New()
    {
        var w = new RuleWizard(null) { Title = Loc.T("Wiz_NewTitle") };
        w.Intro.Text = Loc.T("Wiz_NewIntro");
        return w;
    }

    /// <summary>Liberar o programa de um bloqueio, com a sugestão de portas (SPEC 7.2).</summary>
    public static RuleWizard FromEvent(BlockEventItem e) => FromAttempts([e]);

    /// <summary>
    /// Liberar um programa a partir das tentativas bloqueadas: a sugestão vem da tentativa
    /// principal (web antes de DNS, Policy.Primary), e o DNS direto vira uma opção à parte.
    /// </summary>
    public static RuleWizard FromAttempts(IReadOnlyList<BlockEventItem> attempts)
    {
        var e = Policy.Primary(attempts);
        var w = new RuleWizard(null) { Title = Loc.T("Wiz_AllowTitle") };
        var s = Policy.For(e);
        w.Intro.Text = attempts.Count > 1
            ? Loc.T("Wiz_FromAttemptsIntro", Fmt.FileName(e.AppPath), Policy.Summary(attempts))
            : Loc.T("Wiz_FromEventIntro", Fmt.FileName(e.AppPath), e.What);
        if (ProgramInfo.Describe(e.AppPath) is { Length: > 0 } info)
        {
            w.Intro.Text = info + "\n" + w.Intro.Text;
        }
        w._offerDns = !Policy.IsDns(e) && attempts.Any(a => a.Direction == "out" && a.Protocol == 17 && a.RemotePort == 53);
        if (e.AppPath.Length > 0 && !e.AppPath.Equals("System", StringComparison.OrdinalIgnoreCase))
        {
            if (Path.GetFileName(e.AppPath).Equals("svchost.exe", StringComparison.OrdinalIgnoreCase))
            {
                w.ServiceRadio.IsChecked = true;  // serviço do Windows: informe o nome
                w.Intro.Text += "\n" + Loc.T("Wiz_SvchostIntro");
            }
            else
            {
                w.PathBox.Text = e.AppPath;
            }
        }
        w.Select(w.DirectionBox, e.Direction == "in" ? "in" : "out");
        w.Select(w.ProtocolBox, s.Protocol);
        if (e.Direction == "in")
        {
            w.LocalPortsBox.Text = s.Ports;
        }
        else
        {
            w.RemotePortsBox.Text = s.Ports;
        }
        w.QuicBox.IsChecked = s.AlsoQuic;
        w.NameBox.Text = $"{Path.GetFileNameWithoutExtension(Fmt.FileName(e.AppPath))} — {s.Label}";
        return w;
    }

    /// <summary>Liberar um programa da lista de negados (sem bloqueio de referência).</summary>
    public static RuleWizard ForProgram(string path, BlockEventItem? lastBlock)
    {
        if (lastBlock is not null)
        {
            return FromEvent(lastBlock);
        }
        var w = New();
        w.Title = Loc.T("Wiz_AllowTitle");
        w.PathBox.Text = path;
        w.NameBox.Text = Path.GetFileNameWithoutExtension(path);
        return w;
    }

    /// <summary>Alterar uma regra do usuário.</summary>
    public static RuleWizard Edit(RuleItem rule)
    {
        var w = new RuleWizard(rule) { Title = Loc.T("Wiz_EditTitle") };
        w.Intro.Text = Loc.T("Wiz_EditIntro", rule.Id);
        w.SaveButton.Content = Loc.T("Wiz_Save");
        w.NameBox.Text = rule.Name;
        var program = rule.Programs.FirstOrDefault();
        switch (program?.Kind)
        {
            case "service":
                w.ServiceRadio.IsChecked = true;
                w.ServiceBox.Text = program.ServiceName;
                break;
            case "any":
                w.AnyRadio.IsChecked = true;
                break;
            default:
                w.PathBox.Text = program?.Path ?? "";
                break;
        }
        w.Select(w.DirectionBox, rule.Direction);
        w.Select(w.ProtocolBox, rule.Protocol);
        w.RemotePortsBox.Text = rule.Protocol is "icmp" or "icmpv6" ? rule.IcmpTypes : rule.RemotePorts;
        w.LocalPortsBox.Text = rule.LocalPorts;
        w.AddressesBox.Text = rule.RemoteAddresses;
        return w;
    }

    private void Select(ComboBox box, string tag)
    {
        foreach (ComboBoxItem item in box.Items)
        {
            if ((string)item.Tag == tag)
            {
                box.SelectedItem = item;
                return;
            }
        }
    }

    private static string SelectedTag(ComboBox box) => (box.SelectedItem as ComboBoxItem)?.Tag as string ?? "";

    private void OnBrowse(object sender, RoutedEventArgs e)
    {
        var dialog = new Microsoft.Win32.OpenFileDialog
        {
            Filter = Loc.T("Wiz_BrowseFilter"),
            Title = Loc.T("Wiz_BrowseTitle"),
        };
        if (dialog.ShowDialog(this) == true)
        {
            PathBox.Text = dialog.FileName;
            PathRadio.IsChecked = true;
            if (NameBox.Text.Length == 0)
            {
                NameBox.Text = Path.GetFileNameWithoutExtension(dialog.FileName);
            }
        }
    }

    private void OnInputChanged(object sender, RoutedEventArgs e) => Refresh();

    private void Refresh()
    {
        if (_loading)
        {
            return;
        }
        var protocol = SelectedTag(ProtocolBox);
        var icmp = protocol is "icmp" or "icmpv6";
        RemotePortsLabel.Text = Loc.T(icmp ? "Wiz_IcmpTypes" : "Wiz_RemotePorts");
        LocalPortsLabel.Visibility = icmp ? Visibility.Collapsed : Visibility.Visible;
        LocalPortsBox.Visibility = LocalPortsLabel.Visibility;
        PathBox.IsEnabled = PathRadio.IsChecked == true;
        ServiceBox.IsEnabled = ServiceRadio.IsChecked == true;

        var ports = RemotePortsBox.Text.Split(',', StringSplitOptions.TrimEntries);
        QuicBox.Visibility = _editing is null && protocol == "tcp" && SelectedTag(DirectionBox) == "out" &&
                             ports.Contains("443")
            ? Visibility.Visible
            : Visibility.Collapsed;

        DnsBox.Visibility = _offerDns && _editing is null && SelectedTag(DirectionBox) == "out" &&
                            protocol is "tcp" or "udp" or "tcp_udp" && !(protocol != "tcp" && ports.Contains("53"))
            ? Visibility.Visible
            : Visibility.Collapsed;

        var warnings = new List<string>();
        if (AnyRadio.IsChecked == true)
        {
            warnings.Add(Loc.T("Wiz_WarnAny"));
        }
        if (PathRadio.IsChecked == true && PathBox.Text.Trim().Length > 0)
        {
            var path = PathBox.Text.Trim().Trim('"');
            if (!File.Exists(Environment.ExpandEnvironmentVariables(path)))
            {
                warnings.Add(Loc.T("Wiz_WarnNotFound"));
            }
        }
        WarningText.Text = string.Join("\n", warnings);
        WarningText.Visibility = warnings.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    private JsonObject? BuildRule()
    {
        var name = NameBox.Text.Trim();
        if (name.Length == 0)
        {
            Fail(Loc.T("Wiz_NeedName"));
            return null;
        }
        JsonObject program;
        if (PathRadio.IsChecked == true)
        {
            var path = PathBox.Text.Trim().Trim('"');
            if (path.Length == 0)
            {
                Fail(Loc.T("Wiz_NeedPath"));
                return null;
            }
            program = new JsonObject { ["kind"] = "path", ["path"] = path };
        }
        else if (ServiceRadio.IsChecked == true)
        {
            var service = ServiceBox.Text.Trim();
            if (service.Length == 0)
            {
                Fail(Loc.T("Wiz_NeedService"));
                return null;
            }
            program = new JsonObject { ["kind"] = "service", ["serviceName"] = service };
        }
        else
        {
            program = new JsonObject { ["kind"] = "any" };
        }

        var protocol = SelectedTag(ProtocolBox);
        var icmp = protocol is "icmp" or "icmpv6";
        return new JsonObject
        {
            ["name"] = name,
            ["description"] = _editing?.Description ?? "",
            ["category"] = "user",
            ["direction"] = SelectedTag(DirectionBox),
            ["protocol"] = protocol,
            ["programs"] = new JsonArray(program),
            ["remotePorts"] = icmp ? "" : RemotePortsBox.Text.Trim(),
            ["localPorts"] = icmp ? "" : LocalPortsBox.Text.Trim(),
            ["icmpTypes"] = icmp ? RemotePortsBox.Text.Trim() : "",
            ["remoteAddresses"] = AddressesBox.Text.Trim(),
            ["enabled"] = _editing?.Enabled ?? true,
        };
    }

    private void Fail(string message) =>
        MessageBox.Show(this, message, Title, MessageBoxButton.OK, MessageBoxImage.Warning);

    private async void OnSave(object sender, RoutedEventArgs e)
    {
        var rule = BuildRule();
        if (rule is null)
        {
            return;
        }
        var requests = new List<JsonObject>();
        if (_editing is not null)
        {
            rule["id"] = _editing.Id;
            requests.Add(Elevation.Request("updateRule", new JsonObject { ["rule"] = rule }));
        }
        else
        {
            requests.Add(Elevation.Request("addRule", new JsonObject { ["rule"] = rule.DeepClone() }));
            if (QuicBox.Visibility == Visibility.Visible && QuicBox.IsChecked == true)
            {
                var quic = rule.DeepClone().AsObject();
                quic["name"] = rule["name"]!.GetValue<string>() + " (QUIC)";
                quic["protocol"] = "udp";
                quic["remotePorts"] = "443";
                quic["localPorts"] = "";
                requests.Add(Elevation.Request("addRule", new JsonObject { ["rule"] = quic }));
            }
            if (DnsBox.Visibility == Visibility.Visible && DnsBox.IsChecked == true)
            {
                var dns = rule.DeepClone().AsObject();
                dns["name"] = rule["name"]!.GetValue<string>() + " (DNS)";
                dns["protocol"] = "udp";
                dns["remotePorts"] = "53";
                dns["localPorts"] = "";
                dns["remoteAddresses"] = "";
                requests.Add(Elevation.Request("addRule", new JsonObject { ["rule"] = dns }));
            }
        }

        SaveButton.IsEnabled = false;
        try
        {
            if (await Elevation.ApplyAsync(requests.ToArray()))
            {
                DialogResult = true;
            }
        }
        finally
        {
            SaveButton.IsEnabled = true;
        }
    }
}
