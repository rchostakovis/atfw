#include "fwcommon/DefaultRules.h"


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
    r = Make(L"loopback", L"Loopback", L"Tráfego local da própria máquina (127.0.0.1, ::1).",
             Category::System, Direction::Both, any, Protocol::Any);
    r.loopbackOnly = true;
    rules.push_back(r);

    r = Make(L"dhcp-out", L"DHCP (saída)", L"Pedidos de endereço IPv4 ao servidor DHCP.",
             Category::System, Direction::Out, dhcp, Protocol::Udp);
    r.remotePorts = {P::Single(67)};
    r.localPorts = {P::Single(68)};
    rules.push_back(r);

    r = Make(L"dhcp-in", L"DHCP (entrada)",
             L"Respostas do servidor DHCP (broadcast podem não casar com o fluxo de saída).",
             Category::System, Direction::In, dhcp, Protocol::Udp);
    r.remotePorts = {P::Single(67)};
    r.localPorts = {P::Single(68)};
    rules.push_back(r);

    r = Make(L"dhcpv6", L"DHCPv6", L"Configuração de endereço IPv6 via DHCPv6.", Category::System,
             Direction::Both, dhcp, Protocol::Udp);
    r.remotePorts = {P::Single(547)};
    r.localPorts = {P::Single(546)};
    rules.push_back(r);

    r = Make(L"icmpv6", L"ICMPv6 essencial",
             L"Erros (1–4) e neighbor discovery (133–137); sem eles o IPv6 não funciona.",
             Category::System, Direction::Both, any, Protocol::IcmpV6);
    r.icmpTypes = {P::Range(1, 4), P::Range(133, 137)};
    rules.push_back(r);

    // --- Padrão ---
    r = Make(L"dns", L"DNS", L"Resolução de nomes pelo cliente DNS do Windows.", Category::Default,
             Direction::Out, {Program::FromService(L"Dnscache")}, Protocol::TcpUdp);
    r.remotePorts = {P::Single(53)};
    rules.push_back(r);


    // --- Catálogo (desativadas) ---
    r = Make(L"ntp", L"NTP (hora)", L"Sincronização do relógio pelo serviço de hora do Windows.",
             Category::Catalog, Direction::Out, {Program::FromService(L"W32Time")},
             Protocol::Udp);
    r.remotePorts = {P::Single(123)};
    rules.push_back(r);

    r = Make(L"ping-v4", L"Ping (IPv4)", L"Envio de echo request ICMP.", Category::Catalog,
             Direction::Out, any, Protocol::Icmp);
    r.icmpTypes = {P::Single(8)};
    rules.push_back(r);

    r = Make(L"ping-v6", L"Ping (IPv6)", L"Envio de echo request ICMPv6.", Category::Catalog,
             Direction::Out, any, Protocol::IcmpV6);
    r.icmpTypes = {P::Single(128)};
    rules.push_back(r);

    r = Make(L"rdp-in", L"Área de Trabalho Remota", L"Aceita conexões RDP nesta máquina.",
             Category::Catalog, Direction::In, {Program::FromService(L"TermService")},
             Protocol::Tcp);
    r.localPorts = {P::Single(3389)};
    rules.push_back(r);

    r = Make(L"sshd-in", L"Servidor SSH", L"Aceita conexões SSH nesta máquina (OpenSSH Server).",
             Category::Catalog, Direction::In,
             {Program::FromPath(L"%SystemRoot%\\System32\\OpenSSH\\sshd.exe")}, Protocol::Tcp);
    r.localPorts = {P::Single(22)};
    rules.push_back(r);

    r = Make(L"smb-in", L"Compartilhamento (SMB)", L"Aceita acesso a pastas compartilhadas.",
             Category::Catalog, Direction::In, {Program::SystemProcess()}, Protocol::Tcp);
    r.localPorts = {P::Single(445)};
    rules.push_back(r);

    return rules;
}

}  // namespace fw
