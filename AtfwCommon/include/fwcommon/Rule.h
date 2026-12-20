#pragma once
// Modelo de regra (SPEC seção 6.1).
//
// Diferença em relação à tabela 6.1: os campos program_kind / program_path / service_name / sha256
// ficam em `programs` (tabela rule_programs), porque uma regra pode ter vários programas
// (ex.: HTTPS para vários navegadores). Uma regra para "qualquer programa" tem um único
// Program{Any}. Uma regra com `programs` vazio não gera filtros (nunca vira "qualquer programa").

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace fw {

enum class Category { System, Default, Catalog, User };

enum class Direction { Out, In, Both };

enum class Protocol { Any, Tcp, Udp, TcpUdp, Icmp, IcmpV6 };

enum class ProgramKind {
    Any,      // qualquer programa
    Path,     // executável pelo caminho completo
    Service,  // serviço do Windows (svchost + SID do serviço)
    System,   // o processo "System" (kernel: SMB, etc.)
};

struct Program {
    ProgramKind kind = ProgramKind::Any;
    std::wstring path;         // Path: caminho completo (pode conter %VARIÁVEIS%)
    std::wstring serviceName;  // Service: nome curto, ex.: Dnscache
    std::wstring sha256;       // Path: hash do executável liberado (M8); vazio = ainda não gravado

    static Program AnyProgram() { return {ProgramKind::Any, {}, {}, {}}; }
    static Program FromPath(std::wstring p) { return {ProgramKind::Path, std::move(p), {}, {}}; }
    static Program FromService(std::wstring s) {
        return {ProgramKind::Service, {}, std::move(s), {}};
    }
    static Program SystemProcess() { return {ProgramKind::System, {}, {}, {}}; }
};

// Faixa inclusiva [first, last]; valor único quando first == last.
struct PortRange {
    std::uint16_t first = 0;
    std::uint16_t last = 0;

    static constexpr PortRange Single(std::uint16_t v) { return {v, v}; }
    static constexpr PortRange Range(std::uint16_t a, std::uint16_t b) { return {a, b}; }
    friend bool operator==(const PortRange&, const PortRange&) = default;
};

// Endereço IP com prefixo (CIDR). Bytes em ordem de rede; IPv4 usa bytes[0..3].
struct IpNetwork {
    bool v6 = false;
    std::array<std::uint8_t, 16> bytes{};
    std::uint8_t prefix = 0;
    friend bool operator==(const IpNetwork&, const IpNetwork&) = default;
};

struct Rule {
    std::int64_t id = 0;       // 0 = ainda não gravada
    std::wstring builtinKey;   // identificador estável das regras do produto (ex.: "dns")
    std::wstring name;
    std::wstring description;
    Category category = Category::User;
    Direction direction = Direction::Out;
    std::vector<Program> programs;
    Protocol protocol = Protocol::Any;
    std::vector<PortRange> remotePorts;      // vazio = qualquer
    std::vector<PortRange> localPorts;       // vazio = qualquer
    std::vector<IpNetwork> remoteAddresses;  // vazio = qualquer
    std::vector<PortRange> icmpTypes;        // só com Icmp/IcmpV6; vazio = qualquer
    bool loopbackOnly = false;               // casa apenas tráfego de loopback
    bool enabled = false;
    bool builtin = false;
    std::wstring createdAt;  // ISO 8601 UTC, preenchido pelo banco
    std::wstring updatedAt;
};

}  // namespace fw
