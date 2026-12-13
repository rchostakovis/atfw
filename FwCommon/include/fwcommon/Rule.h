#pragma once
// Modelo de regra (SPEC seção 6). Na M1 só os campos necessários para as regras fixas;
// programa, serviço e endereços remotos chegam na M2.

#include <cstdint>
#include <string>
#include <vector>

namespace fw {

enum class Direction { Out, In, Both };

enum class Protocol { Any, Tcp, Udp, TcpUdp, Icmp, IcmpV6 };

// Faixa inclusiva [first, last]; valor único quando first == last.
struct PortRange {
    std::uint16_t first = 0;
    std::uint16_t last = 0;

    static constexpr PortRange Single(std::uint16_t v) { return {v, v}; }
    static constexpr PortRange Range(std::uint16_t a, std::uint16_t b) { return {a, b}; }
};

struct Rule {
    std::wstring name;
    Direction direction = Direction::Out;
    Protocol protocol = Protocol::Any;
    std::vector<PortRange> remotePorts;  // vazio = qualquer
    std::vector<PortRange> localPorts;   // vazio = qualquer
    std::vector<PortRange> icmpTypes;    // só com Icmp/IcmpV6; vazio = qualquer
    bool loopbackOnly = false;           // casa apenas tráfego de loopback
};

}  // namespace fw
