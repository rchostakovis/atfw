#include "fwcommon/RuleText.h"

#include "fwcommon/Text.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <cstring>
#include <cwctype>
#include <format>
#include <stdexcept>

#pragma comment(lib, "Ws2_32.lib")

namespace fw {

namespace {

std::wstring_view Trim(std::wstring_view s) {
    while (!s.empty() && std::iswspace(s.front())) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::iswspace(s.back())) {
        s.remove_suffix(1);
    }
    return s;
}

std::vector<std::wstring_view> SplitList(std::wstring_view text) {
    std::vector<std::wstring_view> items;
    while (true) {
        const size_t comma = text.find(L',');
        const std::wstring_view item = Trim(text.substr(0, comma));
        if (!item.empty()) {
            items.push_back(item);
        } else if (comma != std::wstring_view::npos || !Trim(text).empty()) {
            throw std::invalid_argument("item vazio na lista");
        }
        if (comma == std::wstring_view::npos) {
            break;
        }
        text.remove_prefix(comma + 1);
    }
    return items;
}

[[noreturn]] void Invalid(std::wstring_view what, std::wstring_view value) {
    throw std::invalid_argument(ToUtf8(std::format(L"{} inválido: \"{}\"", what, value)));
}

unsigned ParseUnsigned(std::wstring_view s, unsigned max, std::wstring_view what) {
    if (s.empty() || s.size() > 5) {
        Invalid(what, s);
    }
    unsigned v = 0;
    for (wchar_t c : s) {
        if (c < L'0' || c > L'9') {
            Invalid(what, s);
        }
        v = v * 10 + static_cast<unsigned>(c - L'0');
    }
    if (v > max) {
        Invalid(what, s);
    }
    return v;
}

template <typename E, size_t N>
E ParseEnum(std::wstring_view text, const std::pair<E, const wchar_t*> (&table)[N],
            std::wstring_view what) {
    for (const auto& [value, name] : table) {
        if (text == name) {
            return value;
        }
    }
    Invalid(what, text);
}

template <typename E, size_t N>
const wchar_t* EnumText(E v, const std::pair<E, const wchar_t*> (&table)[N]) {
    for (const auto& [value, name] : table) {
        if (value == v) {
            return name;
        }
    }
    return L"?";
}

constexpr std::pair<Category, const wchar_t*> kCategories[] = {
    {Category::System, L"system"},
    {Category::Default, L"default"},
    {Category::Catalog, L"catalog"},
    {Category::User, L"user"},
};
constexpr std::pair<Direction, const wchar_t*> kDirections[] = {
    {Direction::Out, L"out"},
    {Direction::In, L"in"},
    {Direction::Both, L"both"},
};
constexpr std::pair<Protocol, const wchar_t*> kProtocols[] = {
    {Protocol::Any, L"any"},       {Protocol::Tcp, L"tcp"},   {Protocol::Udp, L"udp"},
    {Protocol::TcpUdp, L"tcp_udp"}, {Protocol::Icmp, L"icmp"}, {Protocol::IcmpV6, L"icmpv6"},
};
constexpr std::pair<ProgramKind, const wchar_t*> kProgramKinds[] = {
    {ProgramKind::Any, L"any"},
    {ProgramKind::Path, L"path"},
    {ProgramKind::Service, L"service"},
    {ProgramKind::System, L"system"},
};

}  // namespace

const wchar_t* ToText(Category v) { return EnumText(v, kCategories); }
const wchar_t* ToText(Direction v) { return EnumText(v, kDirections); }
const wchar_t* ToText(Protocol v) { return EnumText(v, kProtocols); }
const wchar_t* ToText(ProgramKind v) { return EnumText(v, kProgramKinds); }

Category ParseCategory(std::wstring_view t) { return ParseEnum(t, kCategories, L"categoria"); }
Direction ParseDirection(std::wstring_view t) { return ParseEnum(t, kDirections, L"direção"); }
Protocol ParseProtocol(std::wstring_view t) { return ParseEnum(t, kProtocols, L"protocolo"); }
ProgramKind ParseProgramKind(std::wstring_view t) {
    return ParseEnum(t, kProgramKinds, L"tipo de programa");
}

std::vector<PortRange> ParsePortList(std::wstring_view text) {
    std::vector<PortRange> ports;
    for (std::wstring_view item : SplitList(text)) {
        const size_t dash = item.find(L'-');
        if (dash == std::wstring_view::npos) {
            ports.push_back(PortRange::Single(
                static_cast<std::uint16_t>(ParseUnsigned(item, 65535, L"porta"))));
        } else {
            const unsigned a = ParseUnsigned(Trim(item.substr(0, dash)), 65535, L"porta");
            const unsigned b = ParseUnsigned(Trim(item.substr(dash + 1)), 65535, L"porta");
            if (a > b) {
                Invalid(L"faixa de portas", item);
            }
            ports.push_back(PortRange::Range(static_cast<std::uint16_t>(a),
                                             static_cast<std::uint16_t>(b)));
        }
    }
    return ports;
}

std::wstring FormatPortList(const std::vector<PortRange>& ports) {
    std::wstring out;
    for (const PortRange& p : ports) {
        if (!out.empty()) {
            out += L", ";
        }
        out += p.first == p.last ? std::format(L"{}", p.first)
                                 : std::format(L"{}-{}", p.first, p.last);
    }
    return out;
}

IpNetwork ParseIpNetwork(std::wstring_view text) {
    text = Trim(text);
    const size_t slash = text.find(L'/');
    const std::wstring addr(Trim(text.substr(0, slash)));

    IpNetwork net;
    in6_addr a6{};
    in_addr a4{};
    if (InetPtonW(AF_INET, addr.c_str(), &a4) == 1) {
        net.v6 = false;
        std::memcpy(net.bytes.data(), &a4, 4);
        net.prefix = 32;
    } else if (InetPtonW(AF_INET6, addr.c_str(), &a6) == 1) {
        net.v6 = true;
        std::memcpy(net.bytes.data(), &a6, 16);
        net.prefix = 128;
    } else {
        Invalid(L"endereço IP", text);
    }

    if (slash != std::wstring_view::npos) {
        net.prefix = static_cast<std::uint8_t>(
            ParseUnsigned(Trim(text.substr(slash + 1)), net.v6 ? 128u : 32u, L"prefixo"));
    }
    return net;
}

std::vector<IpNetwork> ParseAddressList(std::wstring_view text) {
    std::vector<IpNetwork> nets;
    for (std::wstring_view item : SplitList(text)) {
        nets.push_back(ParseIpNetwork(item));
    }
    return nets;
}

std::wstring FormatIpNetwork(const IpNetwork& net) {
    wchar_t buffer[INET6_ADDRSTRLEN] = {};
    if (net.v6) {
        in6_addr a6{};
        std::memcpy(&a6, net.bytes.data(), 16);
        InetNtopW(AF_INET6, &a6, buffer, INET6_ADDRSTRLEN);
    } else {
        in_addr a4{};
        std::memcpy(&a4, net.bytes.data(), 4);
        InetNtopW(AF_INET, &a4, buffer, INET6_ADDRSTRLEN);
    }
    const unsigned full = net.v6 ? 128u : 32u;
    return net.prefix == full ? std::wstring(buffer) : std::format(L"{}/{}", buffer, net.prefix);
}

std::wstring FormatAddressList(const std::vector<IpNetwork>& nets) {
    std::wstring out;
    for (const IpNetwork& n : nets) {
        if (!out.empty()) {
            out += L", ";
        }
        out += FormatIpNetwork(n);
    }
    return out;
}

std::wstring Describe(const Program& program) {
    switch (program.kind) {
        case ProgramKind::Any:
            return L"qualquer";
        case ProgramKind::Path:
            return program.path;
        case ProgramKind::Service:
            return L"serviço " + program.serviceName;
        case ProgramKind::System:
            return L"System";
    }
    return L"?";
}

}  // namespace fw
