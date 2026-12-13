#include "fwcommon/BuiltinRules.h"

namespace fw {

std::vector<Rule> M1FixedRules() {
    using P = PortRange;
    std::vector<Rule> rules;

    rules.push_back({.name = L"Loopback",
                     .direction = Direction::Both,
                     .protocol = Protocol::Any,
                     .loopbackOnly = true});

    rules.push_back({.name = L"DHCP (saída)",
                     .direction = Direction::Out,
                     .protocol = Protocol::Udp,
                     .remotePorts = {P::Single(67)},
                     .localPorts = {P::Single(68)}});

    rules.push_back({.name = L"DHCP (entrada)",
                     .direction = Direction::In,
                     .protocol = Protocol::Udp,
                     .remotePorts = {P::Single(67)},
                     .localPorts = {P::Single(68)}});

    rules.push_back({.name = L"DHCPv6",
                     .direction = Direction::Both,
                     .protocol = Protocol::Udp,
                     .remotePorts = {P::Single(547)},
                     .localPorts = {P::Single(546)}});

    // 1 destino inalcançável, 2 pacote grande, 3 tempo excedido, 4 problema de parâmetro,
    // 133–137 neighbor discovery (RS, RA, NS, NA, redirect).
    rules.push_back({.name = L"ICMPv6 essencial",
                     .direction = Direction::Both,
                     .protocol = Protocol::IcmpV6,
                     .icmpTypes = {P::Range(1, 4), P::Range(133, 137)}});

    rules.push_back({.name = L"DNS",
                     .direction = Direction::Out,
                     .protocol = Protocol::TcpUdp,
                     .remotePorts = {P::Single(53)}});

    rules.push_back({.name = L"HTTP",
                     .direction = Direction::Out,
                     .protocol = Protocol::Tcp,
                     .remotePorts = {P::Single(80)}});

    // UDP 443 por causa do HTTP/3 (QUIC).
    rules.push_back({.name = L"HTTPS",
                     .direction = Direction::Out,
                     .protocol = Protocol::TcpUdp,
                     .remotePorts = {P::Single(443)}});

    return rules;
}

}  // namespace fw
