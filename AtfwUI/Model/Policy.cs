using System.IO;
using System.Net;
using System.Net.Sockets;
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
    /// negado, e não System nem svchost.exe (decidido em 2026-12-19). Destino multicast ou
    /// broadcast (descoberta na rede local: mDNS, SSDP, LLMNR) também não gera aviso: continua
    /// bloqueado e aparece na aba Bloqueios (decidido em 2026-12-20).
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
        if (IsMulticastOrBroadcast(e.RemoteAddress))
        {
            return false;
        }
        return !Path.GetFileName(e.AppPath).Equals("svchost.exe", StringComparison.OrdinalIgnoreCase);
    }

    /// <summary>IPv4 224.0.0.0/4 ou 255.255.255.255; IPv6 ff00::/8.</summary>
    public static bool IsMulticastOrBroadcast(string address)
    {
        if (!IPAddress.TryParse(address, out var ip))
        {
            return false;
        }
        if (ip.IsIPv4MappedToIPv6)
        {
            ip = ip.MapToIPv4();
        }
        if (ip.AddressFamily == AddressFamily.InterNetworkV6)
        {
            return ip.IsIPv6Multicast;
        }
        var b = ip.GetAddressBytes();
        return b[0] is >= 224 and <= 239 || b.All(x => x == 255);
    }

    /// <summary>
    /// Das tentativas bloqueadas de um programa, a que dá a melhor sugestão: web primeiro, DNS
    /// por último. Um navegador tenta DNS, TCP 443 e UDP 443 quase ao mesmo tempo, e a regra
    /// útil é a web, não a do último bloqueio que chegou.
    /// </summary>
    public static BlockEventItem Primary(IReadOnlyList<BlockEventItem> attempts) =>
        attempts.OrderBy(Rank).ThenBy(e => e.RemotePort).First();

    /// <summary>Tentativas distintas, para o aviso e o assistente: "TCP 443, UDP 443, UDP 53".</summary>
    public static string Summary(IEnumerable<BlockEventItem> attempts) =>
        string.Join(", ", attempts.OrderBy(Rank).ThenBy(e => e.RemotePort).Select(Short).Distinct());

    public static bool IsDns(BlockEventItem e) => e.Protocol is 6 or 17 && e.RemotePort == 53;

    private static string Short(BlockEventItem e) =>
        e.IsIcmp || e.RemotePort == 0 ? Fmt.ProtocolName(e.Protocol) : $"{Fmt.ProtocolName(e.Protocol)} {e.RemotePort}";

    private static int Rank(BlockEventItem e) => (e.Protocol, e.RemotePort) switch
    {
        (6, 80 or 443) or (17, 443) => 0,
        (6, 21 or 22 or 465 or 587 or 993 or 995) => 1,
        (6 or 17, 53) => 4,
        (6, _) => 2,
        (17, _) => 3,
        (1 or 58, _) => 5,
        _ => 6,
    };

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
