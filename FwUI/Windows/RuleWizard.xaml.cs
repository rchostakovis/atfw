using System.IO;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using FwUI.Model;
using FwUI.Services;

namespace FwUI.Windows;

/// <summary>
/// Assistente de regra (SPEC 10): cria uma regra do usuário (ou altera uma existente).
/// Gravar pede UAC (Elevation). DialogResult = true quando gravou.
/// </summary>
public partial class RuleWizard : Window
{
    private readonly RuleItem? _editing;
    private bool _loading = true;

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
        var w = new RuleWizard(null) { Title = "Nova regra" };
        w.Intro.Text = "Libere um programa para usar a rede. Só o que estiver nesta regra passa.";
        return w;
    }

    /// <summary>Liberar o programa de um bloqueio, com a sugestão de portas (SPEC 7.2).</summary>
    public static RuleWizard FromEvent(BlockEventItem e)
    {
        var w = new RuleWizard(null) { Title = "Liberar programa" };
        var s = Policy.For(e);
        w.Intro.Text = $"{Fmt.FileName(e.AppPath)} foi bloqueado: {e.What}.\n" +
                       "Confira a sugestão abaixo e clique em Liberar.";
        if (e.AppPath.Length > 0 && !e.AppPath.Equals("System", StringComparison.OrdinalIgnoreCase))
        {
            if (Path.GetFileName(e.AppPath).Equals("svchost.exe", StringComparison.OrdinalIgnoreCase))
            {
                w.ServiceRadio.IsChecked = true;  // serviço do Windows: informe o nome
                w.Intro.Text += "\nO bloqueio veio de um serviço do Windows (svchost.exe): informe o nome do serviço.";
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
        w.Title = "Liberar programa";
        w.PathBox.Text = path;
        w.NameBox.Text = Path.GetFileNameWithoutExtension(path);
        return w;
    }

    /// <summary>Alterar uma regra do usuário.</summary>
    public static RuleWizard Edit(RuleItem rule)
    {
        var w = new RuleWizard(rule) { Title = "Alterar regra" };
        w.Intro.Text = $"Alterando a regra {rule.Id}.";
        w.SaveButton.Content = "Salvar";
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
            Filter = "Programas (*.exe)|*.exe|Todos os arquivos|*.*",
            Title = "Escolha o programa",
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
        RemotePortsLabel.Text = icmp ? "Tipos ICMP:" : "Portas remotas:";
        LocalPortsLabel.Visibility = icmp ? Visibility.Collapsed : Visibility.Visible;
        LocalPortsBox.Visibility = LocalPortsLabel.Visibility;
        PathBox.IsEnabled = PathRadio.IsChecked == true;
        ServiceBox.IsEnabled = ServiceRadio.IsChecked == true;

        var ports = RemotePortsBox.Text.Split(',', StringSplitOptions.TrimEntries);
        QuicBox.Visibility = _editing is null && protocol == "tcp" && SelectedTag(DirectionBox) == "out" &&
                             ports.Contains("443")
            ? Visibility.Visible
            : Visibility.Collapsed;

        var warnings = new List<string>();
        if (AnyRadio.IsChecked == true)
        {
            warnings.Add("A regra vale para QUALQUER programa: qualquer um, inclusive um malware, poderá usar estas portas.");
        }
        if (PathRadio.IsChecked == true && PathBox.Text.Trim().Length > 0)
        {
            var path = PathBox.Text.Trim().Trim('"');
            if (!File.Exists(Environment.ExpandEnvironmentVariables(path)))
            {
                warnings.Add("Arquivo não encontrado: a regra não terá efeito enquanto ele não existir.");
            }
            else if (Fmt.IsUserWritablePath(path))
            {
                warnings.Add("O programa fica numa pasta que o usuário pode alterar (perfil, Downloads, Temp): " +
                             "outro programa pode substituí-lo e herdar esta permissão.");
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
            Fail("Dê um nome à regra.");
            return null;
        }
        JsonObject program;
        if (PathRadio.IsChecked == true)
        {
            var path = PathBox.Text.Trim().Trim('"');
            if (path.Length == 0)
            {
                Fail("Informe o caminho do programa.");
                return null;
            }
            program = new JsonObject { ["kind"] = "path", ["path"] = path };
        }
        else if (ServiceRadio.IsChecked == true)
        {
            var service = ServiceBox.Text.Trim();
            if (service.Length == 0)
            {
                Fail("Informe o nome do serviço.");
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
