using System.Diagnostics;
using System.IO;
using AtfwUI.Model;

namespace AtfwUI.Services;

/// <summary>
/// Quem é o programa, pelo que o próprio executável declara (descrição e empresa da versão do
/// arquivo): "Background Task Host · Microsoft Corporation". Só informa: o texto vem do arquivo e
/// não é verificado (um programa qualquer pode se dizer da Microsoft).
/// </summary>
public static class ProgramInfo
{
    private static readonly Dictionary<string, string> Cache = [];
    private static readonly Lock Gate = new();

    /// <summary>"Descrição · Empresa", só um dos dois, ou "" (sem caminho, arquivo inexistente ou sem versão).</summary>
    public static string Describe(string path)
    {
        if (string.IsNullOrWhiteSpace(path) || path.Equals("System", StringComparison.OrdinalIgnoreCase))
        {
            return "";
        }
        var key = Fmt.ProgramKey(path);
        lock (Gate)
        {
            if (Cache.TryGetValue(key, out var cached))
            {
                return cached;
            }
        }
        var text = Read(key);
        lock (Gate)
        {
            Cache[key] = text;
        }
        return text;
    }

    private static string Read(string path)
    {
        try
        {
            if (!File.Exists(path))
            {
                return "";
            }
            var v = FileVersionInfo.GetVersionInfo(path);
            var description = Clean(v.FileDescription);
            if (description.Length == 0)
            {
                description = Clean(v.ProductName);
            }
            var company = Clean(v.CompanyName);
            if (description.Length > 0 && company.Length > 0 &&
                !description.Contains(company, StringComparison.OrdinalIgnoreCase))
            {
                return $"{description} · {company}";
            }
            return description.Length > 0 ? description : company;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException)
        {
            return "";
        }
    }

    private static string Clean(string? text) => text?.Trim() ?? "";
}
