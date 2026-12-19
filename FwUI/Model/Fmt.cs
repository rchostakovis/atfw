using System.Globalization;
using System.IO;

namespace FwUI.Model;

/// <summary>Formatação para exibição e normalização de caminhos.</summary>
public static class Fmt
{
    public static string LocalTime(string isoUtc)
    {
        if (string.IsNullOrEmpty(isoUtc))
        {
            return "";
        }
        return DateTimeOffset.TryParse(isoUtc, CultureInfo.InvariantCulture,
                                       DateTimeStyles.AssumeUniversal, out var t)
            ? t.ToLocalTime().ToString("dd/MM/yyyy HH:mm:ss", CultureInfo.InvariantCulture)
            : isoUtc;
    }

    public static string ProtocolName(int protocol) => protocol switch
    {
        1 => "ICMP",
        6 => "TCP",
        17 => "UDP",
        58 => "ICMPv6",
        _ => protocol.ToString(CultureInfo.InvariantCulture),
    };

    public static string DirectionLabel(string direction) => direction switch
    {
        "out" => "saída",
        "in" => "entrada",
        "both" => "ambas",
        _ => direction,
    };

    public static string ProtocolLabel(string protocol) => protocol switch
    {
        "any" => "qualquer",
        "tcp" => "TCP",
        "udp" => "UDP",
        "tcp_udp" => "TCP+UDP",
        "icmp" => "ICMP",
        "icmpv6" => "ICMPv6",
        _ => protocol,
    };

    public static string CategoryLabel(string category) => category switch
    {
        "system" => "Sistema",
        "default" => "Padrão",
        "catalog" => "Catálogo",
        _ => "Usuário",
    };

    /// <summary>
    /// Chave de comparação de um caminho de programa, igual à fw::ProgramKey do C++: sem aspas
    /// e espaços nas pontas, variáveis expandidas, "/" trocada por "\" e em minúsculas.
    /// </summary>
    public static string ProgramKey(string path)
    {
        var key = Environment.ExpandEnvironmentVariables(path.Trim(' ', '\t', '"')).Replace('/', '\\');
        return key.ToLowerInvariant();
    }

    public static string FileName(string path)
    {
        if (string.IsNullOrEmpty(path))
        {
            return "(programa desconhecido)";
        }
        var name = Path.GetFileName(path);
        return string.IsNullOrEmpty(name) ? path : name;
    }

    /// <summary>
    /// Pasta gravável por usuários comuns (perfis, Temp): outro programa pode substituir o
    /// executável e herdar a permissão (SPEC 7.3).
    /// </summary>
    public static bool IsUserWritablePath(string path)
    {
        var p = ProgramKey(path);
        var drive = (Environment.GetEnvironmentVariable("SystemDrive") ?? "C:").ToLowerInvariant();
        string[] prefixes =
        [
            drive + @"\users\",
            ProgramKey(Path.GetTempPath()),
            ProgramKey(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile)) + "\\",
        ];
        return prefixes.Any(prefix => prefix.Length > 3 && p.StartsWith(prefix, StringComparison.Ordinal));
    }
}
