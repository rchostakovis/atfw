using System.ComponentModel;
using System.Diagnostics;
using System.Security.Principal;
using System.Text;
using System.Text.Json.Nodes;
using System.Windows;
using FwUI.Localization;
using FwUI.Model;

namespace FwUI.Services;

/// <summary>
/// Alterações exigem administrador elevado (SPEC 8). A FwUI roda sem elevação; para gravar,
/// abre uma cópia de si mesma elevada (UAC) com os pedidos na linha de comando:
/// <c>FwUI.exe --apply &lt;base64 de [{"cmd":..,"args":..}, ...]&gt;</c>.
/// A cópia envia os pedidos ao serviço, mostra erros e avisos e termina (0 = gravado).
/// </summary>
public static class Elevation
{
    public static bool IsElevated
    {
        get
        {
            using var identity = WindowsIdentity.GetCurrent();
            return new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator);
        }
    }

    public static JsonObject Request(string cmd, JsonObject args) => new() { ["cmd"] = cmd, ["args"] = args };

    /// <summary>Grava os pedidos com elevação. false se o usuário recusou o UAC ou houve erro.</summary>
    public static async Task<bool> ApplyAsync(params JsonObject[] requests)
    {
        var array = new JsonArray(requests.Select(r => (JsonNode)r.DeepClone()).ToArray());
        if (IsElevated)
        {
            return Apply(array) == 0;
        }
        var payload = Convert.ToBase64String(Encoding.UTF8.GetBytes(array.ToJsonString()));
        // A cópia elevada pode ler outro HKCU (outro administrador): leva o idioma junto.
        var arguments = "--lang " + Loc.Instance.Language + " --apply " + payload;
        var pipe = Environment.GetEnvironmentVariable("ATFW_PIPE");
        if (!string.IsNullOrWhiteSpace(pipe))
        {
            arguments += " --pipe \"" + pipe + "\"";
        }
        var psi = new ProcessStartInfo(Environment.ProcessPath!, arguments)
        {
            UseShellExecute = true,
            Verb = "runas",
        };
        try
        {
            using var process = Process.Start(psi);
            if (process is null)
            {
                return false;
            }
            await process.WaitForExitAsync();
            return process.ExitCode == 0;
        }
        catch (Win32Exception ex) when (ex.NativeErrorCode == 1223)
        {
            return false;  // o usuário recusou o UAC
        }
    }

    /// <summary>Ponto de entrada da cópia elevada (--apply). Devolve o código de saída.</summary>
    public static int ApplyFromArgument(string payload)
    {
        JsonArray? requests;
        try
        {
            requests = JsonNode.Parse(Encoding.UTF8.GetString(Convert.FromBase64String(payload))) as JsonArray;
        }
        catch (Exception ex) when (ex is FormatException or System.Text.Json.JsonException)
        {
            requests = null;
        }
        if (requests is null)
        {
            MessageBox.Show(Loc.T("Apply_InvalidRequest"), "Firewall", MessageBoxButton.OK, MessageBoxImage.Error);
            return 2;
        }
        return Apply(requests);
    }

    private static int Apply(JsonArray requests)
    {
        var notes = new List<string>();
        var done = 0;
        try
        {
            using var client = new PipeClient();
            client.Connect();
            foreach (var request in requests)
            {
                var cmd = Json.Str(request, "cmd");
                var args = request?["args"] as JsonObject ?? new JsonObject();
                var result = client.Request(cmd, args);
                done++;
                notes.AddRange(Json.Strings(result, "warnings").Select(w => Loc.T("Status_Warning", Fmt.LocalizeLeadingTime(w))));
                notes.AddRange(Json.Strings(result, "undenied")
                                   .Select(p => Loc.T("Apply_Undenied", p)));
            }
        }
        catch (ServiceException ex)
        {
            var text = Loc.T("Apply_Failed", ex.Message);
            if (done > 0)
            {
                text += "\n\n" + Loc.T("Apply_Partial", done, requests.Count);
            }
            MessageBox.Show(text, "Firewall", MessageBoxButton.OK, MessageBoxImage.Error);
            return 1;
        }
        if (notes.Count > 0)
        {
            MessageBox.Show(string.Join("\n", notes), "Firewall", MessageBoxButton.OK,
                            MessageBoxImage.Information);
        }
        return 0;
    }
}
