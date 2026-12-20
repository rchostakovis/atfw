#include "fwcommon/DefaultRules.h"

#include "fwcommon/RuleText.h"


namespace fw {

namespace {

using P = PortRange;

Rule Make(const wchar_t* key, const wchar_t* name, const wchar_t* description, Category category,
          Direction direction, std::vector<Program> programs, Protocol protocol) {
    Rule r;
    r.builtinKey = key;
    r.name = name;
    r.description = description;
    r.category = category;
    r.direction = direction;
    r.programs = std::move(programs);
    r.protocol = protocol;
    r.builtin = true;
    r.enabled = category != Category::Catalog;
    return r;
}

}  // namespace

std::vector<Rule> DefaultRules() {
    const auto any = std::vector<Program>{Program::AnyProgram()};
    const auto dhcp = std::vector<Program>{Program::FromService(L"Dhcp")};
    std::vector<Rule> rules;
    Rule r;

    // --- Sistema ---
    r = Make(L"loopback", L"Loopback", L"Local traffic on this machine (127.0.0.1, ::1).",
             Category::System, Direction::Both, any, Protocol::Any);
    r.loopbackOnly = true;
    rules.push_back(r);

    r = Make(L"dhcp-out", L"DHCP (out)", L"IPv4 address requests to the DHCP server.",
             Category::System, Direction::Out, dhcp, Protocol::Udp);
    r.remotePorts = {P::Single(67)};
    r.localPorts = {P::Single(68)};
    r.remoteAddresses = {ParseIpNetwork(L"0.0.0.0/0")};  // só IPv4: sem filtros nas camadas IPv6
    rules.push_back(r);

    r = Make(L"dhcp-in", L"DHCP (in)",
             L"DHCP server replies (broadcasts may not match the outbound flow).",
             Category::System, Direction::In, dhcp, Protocol::Udp);
    r.remotePorts = {P::Single(67)};
    r.localPorts = {P::Single(68)};
    r.remoteAddresses = {ParseIpNetwork(L"0.0.0.0/0")};  // só IPv4
    rules.push_back(r);

    r = Make(L"dhcpv6", L"DHCPv6", L"IPv6 address configuration via DHCPv6.", Category::System,
             Direction::Both, dhcp, Protocol::Udp);
    r.remotePorts = {P::Single(547)};
    r.localPorts = {P::Single(546)};
    r.remoteAddresses = {ParseIpNetwork(L"::/0")};  // só IPv6: sem filtros nas camadas IPv4
    rules.push_back(r);

    r = Make(L"icmpv6", L"Essential ICMPv6",
             L"Errors (1–4) and neighbor discovery (133–137); IPv6 does not work without them.",
             Category::System, Direction::Both, any, Protocol::IcmpV6);
    r.icmpTypes = {P::Range(1, 4), P::Range(133, 137)};
    rules.push_back(r);

    // --- Padrão ---
    r = Make(L"dns", L"DNS", L"Name resolution by the Windows DNS client.", Category::Default,
             Direction::Out, {Program::FromService(L"Dnscache")}, Protocol::TcpUdp);
    r.remotePorts = {P::Single(53)};
    rules.push_back(r);


    // --- Catálogo (desativadas) ---
    r = Make(L"ntp", L"NTP (time)", L"Clock synchronization by the Windows Time service.",
             Category::Catalog, Direction::Out, {Program::FromService(L"W32Time")},
             Protocol::Udp);
    r.remotePorts = {P::Single(123)};
    rules.push_back(r);

    r = Make(L"ping-v4", L"Ping (IPv4)", L"Sends ICMP echo requests.", Category::Catalog,
             Direction::Out, any, Protocol::Icmp);
    r.icmpTypes = {P::Single(8)};
    rules.push_back(r);

    r = Make(L"ping-v6", L"Ping (IPv6)", L"Sends ICMPv6 echo requests.", Category::Catalog,
             Direction::Out, any, Protocol::IcmpV6);
    r.icmpTypes = {P::Single(128)};
    rules.push_back(r);

    r = Make(L"rdp-in", L"Remote Desktop", L"Accepts RDP connections to this machine.",
             Category::Catalog, Direction::In, {Program::FromService(L"TermService")},
             Protocol::Tcp);
    r.localPorts = {P::Single(3389)};
    rules.push_back(r);

    r = Make(L"sshd-in", L"SSH server", L"Accepts SSH connections to this machine (OpenSSH Server).",
             Category::Catalog, Direction::In,
             {Program::FromPath(L"%SystemRoot%\\System32\\OpenSSH\\sshd.exe")}, Protocol::Tcp);
    r.localPorts = {P::Single(22)};
    rules.push_back(r);

    r = Make(L"smb-in", L"File sharing (SMB)", L"Accepts access to shared folders.",
             Category::Catalog, Direction::In, {Program::SystemProcess()}, Protocol::Tcp);
    r.localPorts = {P::Single(445)};
    rules.push_back(r);

    return rules;
}

}  // namespace fw
