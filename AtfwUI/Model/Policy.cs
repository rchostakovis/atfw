using System.IO;
using AtfwUI.Localization;

namespace AtfwUI.Model;

/// <summary>Sugestão de portas do assistente (SPEC 7.2).</summary>
/// <param name="Protocol">tcp, udp, icmp, icmpv6 ou any (texto do protocolo).</param>
/// <param name="Ports">portas (ou tipos ICMP) no formato de fw::ParsePortList.</param>
/// <param name="AlsoQuic">oferecer também UDP 443 (HTTP/3).</param>
/// <param name="Label">nome curto do uso, para o nome da regra.</param>
public sealed record Suggestion(string Protocol, string Ports, bool AlsoQuic, string Label);

/// <summary>Decisões de quando avisar e o que sugerir (SPEC 7.2 e 10).</summary>
public static class Policy
{
    /// <summary>
    /// Bloqueio que gera o aviso "Liberar / Não liberar": só saída, programa conhecido, não
    /// negado, e não System nem svchost.exe (decidido em 2026-12-19).
    /// </summary>
    public static bool ShouldNotify(BlockEventItem e)
    {
        if (e.Direction != "out" || e.Denied || string.IsNullOrWhiteSpace(e.AppPath))
        {
            return false;
        }
        if (e.AppPath.Equals("System", StringComparison.OrdinalIgnoreCase))
        {
            return false;
        }
        return !Path.GetFileName(e.AppPath).Equals("svchost.exe", StringComparison.OrdinalIgnoreCase);
    }

    public static Suggestion For(BlockEventItem e)
    {
        // Entrada: a porta que importa é a local; saída: a remota. ICMP: o tipo vem na porta local.
        var port = e.Direction == "in" ? e.LocalPort : e.RemotePort;
        return e.Protocol switch
        {
            6 => port switch
            {
                80 or 443 => new Suggestion("tcp", "80, 443", true, "web"),
                22 => new Suggestion("tcp", "22", false, "SSH"),
                21 => new Suggestion("tcp", "21, 1024-65535", false, Loc.T("Sugg_PassiveFtp")),
                465 or 587 or 993 or 995 => new Suggestion("tcp", "465, 587, 993, 995", false, Loc.T("Sugg_Email")),
                _ => new Suggestion("tcp", Port(port), false, "TCP " + Port(port)),
            },
            17 => port switch
            {
                443 => new Suggestion("tcp", "80, 443", true, "web"),
                _ => new Suggestion("udp", Port(port), false, "UDP " + Port(port)),
            },
            1 => new Suggestion("icmp", Port(e.LocalPort), false, "ICMP"),
            58 => new Suggestion("icmpv6", Port(e.LocalPort), false, "ICMPv6"),
            _ => new Suggestion("any", "", false, Loc.T("Sugg_Network")),
        };
    }

    private static string Port(int port) => port > 0 ? port.ToString(System.Globalization.CultureInfo.InvariantCulture) : "";
}
