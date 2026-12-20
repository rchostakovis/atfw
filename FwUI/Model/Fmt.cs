using System.Globalization;
using System.IO;
using FwUI.Localization;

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
            ? t.ToLocalTime().ToString("G", Loc.Instance.Culture)
            : isoUtc;
    }

    /// <summary>
    /// Aviso do serviço que começa com o horário ISO UTC ("2026-12-19T20:23:01Z texto"): troca esse
    /// horário pela hora local (igual a fw::LocalizeLeadingTime no C++).
    /// </summary>
    public static string LocalizeLeadingTime(string text)
    {
        const int length = 20;  // "AAAA-MM-DDTHH:MM:SSZ"
        if (text.Length <= length || text[4] != '-' || text[10] != 'T' || text[19] != 'Z' || text[length] != ' ')
        {
            return text;
        }
        var stamp = text[..length];
        var local = LocalTime(stamp);
        return local == stamp ? text : local + text[length..];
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
        "out" => Loc.T("Dir_Out"),
        "in" => Loc.T("Dir_In"),
        "both" => Loc.T("Dir_Both"),
        _ => direction,
    };

    public static string ProtocolLabel(string protocol) => protocol switch
    {
        "any" => Loc.T("Proto_Any"),
        "tcp" => "TCP",
        "udp" => "UDP",
        "tcp_udp" => "TCP+UDP",
        "icmp" => "ICMP",
        "icmpv6" => "ICMPv6",
        _ => protocol,
    };

    public static string CategoryLabel(string category) => category switch
    {
        "system" => Loc.T("Cat_System"),
        "default" => Loc.T("Cat_Default"),
        "catalog" => Loc.T("Cat_Catalog"),
        _ => Loc.T("Cat_User"),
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
            return Loc.T("Program_Unknown");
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
