using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using AtfwUI.Localization;

namespace AtfwUI.Services;

/// <summary>
/// Manual do usuário no idioma da interface: o HTML instalado em &lt;pasta do programa&gt;\manual
/// (funciona sem internet: a rede pode estar bloqueada). Sem ele (build de desenvolvimento), o do GitHub.
/// </summary>
public static class Manual
{
    private const string OnlineUrl = "https://github.com/rchostakovis/atfw/blob/main/docs/manual/";

    public static void Open()
    {
        var language = Loc.Instance.Language;
        var dir = Path.Combine(Path.GetDirectoryName(Environment.ProcessPath) ?? AppContext.BaseDirectory, "manual");
        var target = new[] { $"manual.{language}.html", "manual.en.html" }
                         .Select(name => Path.Combine(dir, name))
                         .FirstOrDefault(File.Exists)
                     ?? OnlineUrl + language + ".md";
        try
        {
            Process.Start(new ProcessStartInfo(target) { UseShellExecute = true })?.Dispose();
        }
        catch (Win32Exception)
        {
            // sem programa associado a .html: nada a fazer
        }
    }
}
