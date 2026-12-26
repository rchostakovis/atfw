#include "fwcommon/WfpFilters.h"

#include "fwcommon/Guids.h"
#include "fwcommon/RuleText.h"
#include "fwcommon/Security.h"
#include "fwcommon/Text.h"
#include "fwcommon/WfpError.h"

// Define os GUIDs das camadas/condições da WFP (declarados com DEFINE_GUID em fwpmu.h)
// nesta unidade de tradução.
#include <initguid.h>

#include <fwpmu.h>
#include <sddl.h>

#include <cstring>
#include <format>
#include <memory>
#include <stdexcept>

namespace fw {

namespace {

constexpr std::uint32_t kProtoIcmp = 1;
constexpr std::uint32_t kProtoTcp = 6;
constexpr std::uint32_t kProtoUdp = 17;
constexpr std::uint32_t kProtoIcmpV6 = 58;

bool IsV6(Layer layer) { return layer == Layer::ConnectV6 || layer == Layer::RecvAcceptV6; }

std::vector<Layer> LayersFor(Direction direction) {
    switch (direction) {
        case Direction::Out:
            return {Layer::ConnectV4, Layer::ConnectV6};
        case Direction::In:
            return {Layer::RecvAcceptV4, Layer::RecvAcceptV6};
        case Direction::Both:
            return {Layer::ConnectV4, Layer::ConnectV6, Layer::RecvAcceptV4, Layer::RecvAcceptV6};
    }
    throw std::invalid_argument("invalid direction");
}

std::vector<std::uint32_t> ProtocolNumbers(Protocol protocol) {
    switch (protocol) {
        case Protocol::Any:
            return {};
        case Protocol::Tcp:
            return {kProtoTcp};
        case Protocol::Udp:
            return {kProtoUdp};
        case Protocol::TcpUdp:
            return {kProtoTcp, kProtoUdp};
        case Protocol::Icmp:
            return {kProtoIcmp};
        case Protocol::IcmpV6:
            return {kProtoIcmpV6};
    }
    throw std::invalid_argument("invalid protocol");
}

bool HasPorts(Protocol p) {
    return p == Protocol::Tcp || p == Protocol::Udp || p == Protocol::TcpUdp;
}

bool IsIcmp(Protocol p) { return p == Protocol::Icmp || p == Protocol::IcmpV6; }

void AppendRanges(std::vector<Condition>& out, Condition::Field field,
                  const std::vector<PortRange>& ranges) {
    for (const PortRange& r : ranges) {
        if (r.first > r.last) {
            throw std::invalid_argument("inverted port/type range");
        }
        out.push_back({.field = field, .first = r.first, .last = r.last});
    }
}

const GUID& LayerKey(Layer layer) {
    switch (layer) {
        case Layer::ConnectV4:
            return FWPM_LAYER_ALE_AUTH_CONNECT_V4;
        case Layer::ConnectV6:
            return FWPM_LAYER_ALE_AUTH_CONNECT_V6;
        case Layer::RecvAcceptV4:
            return FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4;
        case Layer::RecvAcceptV6:
            return FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V6;
    }
    throw std::invalid_argument("invalid layer");
}

const GUID& FieldKey(Condition::Field field) {
    switch (field) {
        case Condition::Field::Protocol:
            return FWPM_CONDITION_IP_PROTOCOL;
        case Condition::Field::RemotePort:
            return FWPM_CONDITION_IP_REMOTE_PORT;
        case Condition::Field::LocalPort:
            return FWPM_CONDITION_IP_LOCAL_PORT;
        case Condition::Field::IcmpType:
            return FWPM_CONDITION_ICMP_TYPE;  // alias de IP_LOCAL_PORT nas camadas ALE
        case Condition::Field::Flags:
            return FWPM_CONDITION_FLAGS;
        case Condition::Field::AppId:
            return FWPM_CONDITION_ALE_APP_ID;
        case Condition::Field::UserId:
            return FWPM_CONDITION_ALE_USER_ID;
        case Condition::Field::RemoteAddress:
            return FWPM_CONDITION_IP_REMOTE_ADDRESS;
    }
    throw std::invalid_argument("invalid field");
}

const wchar_t* FieldName(Condition::Field field) {
    switch (field) {
        case Condition::Field::Protocol:
            return L"proto";
        case Condition::Field::RemotePort:
            return L"rport";
        case Condition::Field::LocalPort:
            return L"lport";
        case Condition::Field::IcmpType:
            return L"icmp";
        case Condition::Field::Flags:
            return L"flags";
        case Condition::Field::AppId:
            return L"app";
        case Condition::Field::UserId:
            return L"svc";
        case Condition::Field::RemoteAddress:
            return L"raddr";
    }
    return L"?";
}

std::wstring FileNameOf(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

// Condições de um programa e o rótulo usado no nome do filtro. Retorna false (com aviso)
// se o programa não puder ser usado agora.
bool ProgramConditions(const Rule& rule, const Program& program, std::vector<Condition>& out,
                       std::wstring& label, std::vector<Warning>& warnings) {
    switch (program.kind) {
        case ProgramKind::Any:
            label.clear();
            return true;

        case ProgramKind::Path: {
            const std::wstring path = ExpandEnv(program.path);
            if (!FileExists(path)) {
                warnings.push_back(RuleWarning(
                    "program_not_found", rule,
                    std::format(L"rule \"{}\": program not found, ignored: {}", rule.name, path),
                    {{"path", path}}));
                return false;
            }
            out.push_back({.field = Condition::Field::AppId, .text = path});
            label = FileNameOf(path);
            return true;
        }

        case ProgramKind::Service: {
            const auto sid = ServiceSid(program.serviceName);
            if (!sid) {
                warnings.push_back(RuleWarning(
                    "service_not_found", rule,
                    std::format(L"rule \"{}\": service not found, ignored: {}", rule.name,
                                program.serviceName),
                    {{"service", program.serviceName}}));
                return false;
            }
            out.push_back({.field = Condition::Field::AppId,
                           .text = ExpandEnv(L"%SystemRoot%\\System32\\svchost.exe")});
            label = program.serviceName;
            if (ServiceHasNoSid(program.serviceName)) {
                // Sem SID próprio no token não dá para separar o serviço: a regra libera o
                // svchost.exe inteiro (SPEC 5.4, decisão de 2026-12-20), e avisa sempre.
                warnings.push_back(RuleWarning(
                    "service_no_sid", rule,
                    std::format(L"rule \"{}\": service {} has no SID of its own, so the rule "
                                L"allows ANY service in svchost.exe",
                                rule.name, program.serviceName),
                    {{"service", program.serviceName}}));
                return true;
            }
            out.push_back({.field = Condition::Field::UserId,
                           .text = *sid,
                           .label = program.serviceName});
            return true;
        }

        case ProgramKind::System:
            out.push_back({.field = Condition::Field::AppId, .first = 1, .text = L"System"});
            label = L"System";
            return true;
    }
    throw std::invalid_argument("invalid program kind");
}

struct ResolvedProgram {
    std::vector<Condition> conditions;
    std::wstring label;
};

}  // namespace

std::vector<FilterSpec> BuildBlockAllFilters(Lifetime lifetime) {
    std::vector<FilterSpec> specs;
    size_t i = 0;
    for (Layer layer : {Layer::ConnectV4, Layer::ConnectV6, Layer::RecvAcceptV4,
                        Layer::RecvAcceptV6}) {
        FilterSpec spec{layer, Action::Block, kBlockAllWeight,
                        lifetime == Lifetime::BootTime ? L"atfw: block all (boot)" : L"atfw: block all",
                        {}};
        spec.lifetime = lifetime;
        if (lifetime == Lifetime::Persistent) {
            spec.key = kBlockAllKeys[i];
        } else if (lifetime == Lifetime::BootTime) {
            spec.key = kBootBlockKeys[i];
        }
        specs.push_back(std::move(spec));
        ++i;
    }
    return specs;
}

std::vector<FilterSpec> BuildAllowAllFilters() {
    std::vector<FilterSpec> specs;
    for (Layer layer : {Layer::ConnectV4, Layer::ConnectV6, Layer::RecvAcceptV4,
                        Layer::RecvAcceptV6}) {
        specs.push_back({layer, Action::Permit, kPermitWeight, L"atfw: allow all (temporary)", {}});
    }
    return specs;
}

Warning RuleWarning(std::string code, const Rule& rule, std::wstring text,
                    std::vector<std::pair<std::string, std::wstring>> extra) {
    Warning w{std::move(code), {{"rule", rule.name}}, std::move(text)};
    if (!rule.builtinKey.empty()) {
        w.args.emplace_back("ruleKey", rule.builtinKey);
    }
    if (rule.id > 0) {
        w.args.emplace_back("id", std::to_wstring(rule.id));
    }
    for (auto& arg : extra) {
        w.args.push_back(std::move(arg));
    }
    return w;
}

std::vector<FilterSpec> BuildRuleFilters(const Rule& rule, std::vector<std::wstring>& warnings) {
    std::vector<Warning> items;
    std::vector<FilterSpec> specs = BuildRuleFilters(rule, items);
    for (Warning& w : items) {
        warnings.push_back(std::move(w.text));
    }
    return specs;
}

std::vector<FilterSpec> BuildRuleFilters(const Rule& rule, std::vector<Warning>& warnings) {
    if ((!rule.remotePorts.empty() || !rule.localPorts.empty()) && !HasPorts(rule.protocol)) {
        throw std::invalid_argument("ports require protocol TCP and/or UDP");
    }
    if (!rule.icmpTypes.empty() && !IsIcmp(rule.protocol)) {
        throw std::invalid_argument("ICMP types require protocol ICMP or ICMPv6");
    }

    std::vector<ResolvedProgram> programs;
    for (const Program& program : rule.programs) {
        ResolvedProgram resolved;
        if (ProgramConditions(rule, program, resolved.conditions, resolved.label, warnings)) {
            programs.push_back(std::move(resolved));
        }
    }
    if (programs.empty()) {
        warnings.push_back(RuleWarning(
            "no_usable_program", rule,
            std::format(L"rule \"{}\": no usable program; the rule creates no filters", rule.name)));
        return {};
    }

    std::vector<FilterSpec> specs;
    for (Layer layer : LayersFor(rule.direction)) {
        const bool v6 = IsV6(layer);
        // ICMP só existe em IPv4 e ICMPv6 só em IPv6.
        if ((rule.protocol == Protocol::Icmp && v6) || (rule.protocol == Protocol::IcmpV6 && !v6)) {
            continue;
        }

        // Endereços remotos da família desta camada. Se a regra tem endereços, mas nenhum
        // desta família, a camada não recebe filtro.
        std::vector<Condition> addresses;
        for (const IpNetwork& net : rule.remoteAddresses) {
            if (net.v6 == v6) {
                addresses.push_back({.field = Condition::Field::RemoteAddress, .address = net});
            }
        }
        if (!rule.remoteAddresses.empty() && addresses.empty()) {
            continue;
        }

        for (const ResolvedProgram& program : programs) {
            FilterSpec spec{layer, Action::Permit, kPermitWeight,
                            program.label.empty()
                                ? L"atfw: " + rule.name
                                : std::format(L"atfw: {} ({})", rule.name, program.label),
                            {}};
            if (rule.loopbackOnly) {
                spec.conditions.push_back(
                    {.field = Condition::Field::Flags, .first = FWP_CONDITION_FLAG_IS_LOOPBACK});
            }
            spec.conditions.insert(spec.conditions.end(), program.conditions.begin(),
                                   program.conditions.end());
            for (std::uint32_t proto : ProtocolNumbers(rule.protocol)) {
                spec.conditions.push_back(
                    {.field = Condition::Field::Protocol, .first = proto, .last = proto});
            }
            AppendRanges(spec.conditions, Condition::Field::RemotePort, rule.remotePorts);
            AppendRanges(spec.conditions, Condition::Field::LocalPort, rule.localPorts);
            AppendRanges(spec.conditions, Condition::Field::IcmpType, rule.icmpTypes);
            spec.conditions.insert(spec.conditions.end(), addresses.begin(), addresses.end());
            specs.push_back(std::move(spec));
        }
    }
    return specs;
}

const wchar_t* LayerName(Layer layer) {
    switch (layer) {
        case Layer::ConnectV4:
            return L"CONNECT_V4";
        case Layer::ConnectV6:
            return L"CONNECT_V6";
        case Layer::RecvAcceptV4:
            return L"RECV_ACCEPT_V4";
        case Layer::RecvAcceptV6:
            return L"RECV_ACCEPT_V6";
    }
    return L"?";
}

std::wstring Describe(const FilterSpec& spec) {
    std::wstring out = std::format(L"{:<15} {:<6} w={:<2} {}", LayerName(spec.layer),
                                   spec.action == Action::Permit ? L"PERMIT" : L"BLOCK",
                                   spec.weight, spec.name);
    for (const Condition& c : spec.conditions) {
        if (c.field == Condition::Field::AppId) {
            // O app do serviço (svchost) é implícito no [svc=...].
            const bool next_is_svc = &c != &spec.conditions.back() &&
                                     (&c + 1)->field == Condition::Field::UserId;
            if (!next_is_svc) {
                out += std::format(L" [app={}]", c.text);
            }
        } else if (c.field == Condition::Field::UserId) {
            out += std::format(L" [svc={}]", c.label);
        } else if (c.field == Condition::Field::RemoteAddress) {
            out += std::format(L" [raddr={}]", FormatIpNetwork(c.address));
        } else if (c.field == Condition::Field::Flags) {
            out += c.first == FWP_CONDITION_FLAG_IS_LOOPBACK ? L" [loopback]"
                                                              : std::format(L" [flags=0x{:X}]", c.first);
        } else if (c.first == c.last) {
            out += std::format(L" [{}={}]", FieldName(c.field), c.first);
        } else {
            out += std::format(L" [{}={}-{}]", FieldName(c.field), c.first, c.last);
        }
    }
    return out;
}

WfpTransaction::WfpTransaction(HANDLE engine) : engine_(engine) {
    CheckWfp(L"FwpmTransactionBegin0", FwpmTransactionBegin0(engine_, 0));
    active_ = true;
}

WfpTransaction::~WfpTransaction() {
    if (active_) {
        FwpmTransactionAbort0(engine_);
    }
}

void WfpTransaction::Commit() {
    // Se o commit falhar, o destrutor ainda chama Abort (inofensivo se a WFP já descartou).
    CheckWfp(L"FwpmTransactionCommit0", FwpmTransactionCommit0(engine_));
    active_ = false;
}

void AddProviderAndSublayer(HANDLE engine, bool persistent) {
    AddProvider(engine, persistent);
    AddSublayer(engine, persistent);
}

void AddProvider(HANDLE engine, bool persistent) {
    // Sem serviceName: com ele, o BFE só carregaria os filtros persistentes com o serviço em
    // início automático, e o `atfw panic` o deixa em manual.
    FWPM_PROVIDER0 provider{};
    provider.flags = persistent ? FWPM_PROVIDER_FLAG_PERSISTENT : 0;
    provider.providerKey = kProviderKey;
    provider.displayData.name = const_cast<wchar_t*>(L"Another Tiny Firewall");
    provider.displayData.description = const_cast<wchar_t*>(L"atfw provider");
    CheckWfp(L"FwpmProviderAdd0", FwpmProviderAdd0(engine, &provider, nullptr));
}

void AddSublayer(HANDLE engine, bool persistent) {
    GUID providerKey = kProviderKey;
    FWPM_SUBLAYER0 sublayer{};
    sublayer.subLayerKey = kSublayerKey;
    sublayer.displayData.name = const_cast<wchar_t*>(L"Another Tiny Firewall");
    sublayer.displayData.description = const_cast<wchar_t*>(L"atfw sublayer");
    sublayer.providerKey = &providerKey;
    sublayer.weight = kSublayerWeight;
    sublayer.flags = persistent ? FWPM_SUBLAYER_FLAG_PERSISTENT : 0;
    CheckWfp(L"FwpmSubLayerAdd0", FwpmSubLayerAdd0(engine, &sublayer, nullptr));
}

namespace {

struct FwpmBlobDeleter {
    void operator()(FWP_BYTE_BLOB* blob) const noexcept {
        FwpmFreeMemory0(reinterpret_cast<void**>(&blob));
    }
};
struct LocalDeleter {
    void operator()(void* p) const noexcept { LocalFree(p); }
};

}  // namespace

std::uint64_t AddFilter(HANDLE engine, const FilterSpec& spec) {
    // Armazenamento estável para os valores apontados pelas condições (vivem até o fim da função).
    const size_t n = spec.conditions.size();
    std::vector<FWP_RANGE0> ranges;
    ranges.reserve(n);
    std::vector<std::unique_ptr<FWP_BYTE_BLOB, FwpmBlobDeleter>> appIds;
    std::vector<FWP_BYTE_BLOB> blobs;  // "System" e security descriptors
    blobs.reserve(n);
    std::vector<std::unique_ptr<void, LocalDeleter>> descriptors;
    std::vector<FWP_V4_ADDR_AND_MASK> v4;
    v4.reserve(n);
    std::vector<FWP_V6_ADDR_AND_MASK> v6;
    v6.reserve(n);
    static wchar_t kSystemAppId[] = L"System";
    std::vector<FWPM_FILTER_CONDITION0> conditions;
    conditions.reserve(spec.conditions.size());

    for (const Condition& c : spec.conditions) {
        FWPM_FILTER_CONDITION0 fc{};
        fc.fieldKey = FieldKey(c.field);
        switch (c.field) {
            case Condition::Field::Protocol:
                fc.matchType = FWP_MATCH_EQUAL;
                fc.conditionValue.type = FWP_UINT8;
                fc.conditionValue.uint8 = static_cast<UINT8>(c.first);
                break;
            case Condition::Field::Flags:
                fc.matchType = FWP_MATCH_FLAGS_ALL_SET;
                fc.conditionValue.type = FWP_UINT32;
                fc.conditionValue.uint32 = c.first;
                break;
            case Condition::Field::AppId:
                fc.matchType = FWP_MATCH_EQUAL;
                fc.conditionValue.type = FWP_BYTE_BLOB_TYPE;
                if (c.first == 1) {
                    // O processo System é identificado pelo app id literal "System".
                    FWP_BYTE_BLOB& b = blobs.emplace_back();
                    b.size = sizeof(kSystemAppId);
                    b.data = reinterpret_cast<UINT8*>(kSystemAppId);
                    fc.conditionValue.byteBlob = &b;
                } else {
                    FWP_BYTE_BLOB* appId = nullptr;
                    CheckWfp(L"FwpmGetAppIdFromFileName0",
                             FwpmGetAppIdFromFileName0(c.text.c_str(), &appId));
                    appIds.emplace_back(appId);
                    fc.conditionValue.byteBlob = appId;
                }
                break;
            case Condition::Field::UserId: {
                // Concede FWP_ACTRL_MATCH_FILTER (bit 0x1 = "CC" em SDDL) ao SID do serviço:
                // casa quando o token do processo contém o SID do serviço.
                const std::wstring sddl = L"O:LSD:(A;;CC;;;" + c.text + L")";
                PSECURITY_DESCRIPTOR sd = nullptr;
                ULONG sdSize = 0;
                if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
                        sddl.c_str(), SDDL_REVISION_1, &sd, &sdSize)) {
                    throw WfpError(L"ConvertStringSecurityDescriptorToSecurityDescriptorW",
                                   GetLastError());
                }
                descriptors.emplace_back(sd);
                FWP_BYTE_BLOB& b = blobs.emplace_back();
                b.size = sdSize;
                b.data = static_cast<UINT8*>(sd);
                fc.matchType = FWP_MATCH_EQUAL;
                fc.conditionValue.type = FWP_SECURITY_DESCRIPTOR_TYPE;
                fc.conditionValue.sd = &b;
                break;
            }
            case Condition::Field::RemoteAddress:
                fc.matchType = FWP_MATCH_EQUAL;
                if (c.address.v6) {
                    FWP_V6_ADDR_AND_MASK& m = v6.emplace_back();
                    std::memcpy(m.addr, c.address.bytes.data(), 16);
                    m.prefixLength = c.address.prefix;
                    fc.conditionValue.type = FWP_V6_ADDR_MASK;
                    fc.conditionValue.v6AddrMask = &m;
                } else {
                    // A WFP usa endereços IPv4 em ordem de host.
                    const auto& b = c.address.bytes;
                    FWP_V4_ADDR_AND_MASK& m = v4.emplace_back();
                    m.addr = (UINT32{b[0]} << 24) | (UINT32{b[1]} << 16) | (UINT32{b[2]} << 8) |
                             UINT32{b[3]};
                    m.mask = c.address.prefix == 0 ? 0u : (0xFFFFFFFFu << (32 - c.address.prefix));
                    m.addr &= m.mask;
                    fc.conditionValue.type = FWP_V4_ADDR_MASK;
                    fc.conditionValue.v4AddrMask = &m;
                }
                break;
            case Condition::Field::RemotePort:
            case Condition::Field::LocalPort:
            case Condition::Field::IcmpType:
                if (c.first == c.last) {
                    fc.matchType = FWP_MATCH_EQUAL;
                    fc.conditionValue.type = FWP_UINT16;
                    fc.conditionValue.uint16 = static_cast<UINT16>(c.first);
                } else {
                    FWP_RANGE0& r = ranges.emplace_back();
                    r.valueLow.type = FWP_UINT16;
                    r.valueLow.uint16 = static_cast<UINT16>(c.first);
                    r.valueHigh.type = FWP_UINT16;
                    r.valueHigh.uint16 = static_cast<UINT16>(c.last);
                    fc.matchType = FWP_MATCH_RANGE;
                    fc.conditionValue.type = FWP_RANGE_TYPE;
                    fc.conditionValue.rangeValue = &r;
                }
                break;
        }
        conditions.push_back(fc);
    }

    GUID providerKey = kProviderKey;
    FWPM_FILTER0 filter{};
    filter.filterKey = spec.key;
    filter.flags = spec.lifetime == Lifetime::Persistent ? FWPM_FILTER_FLAG_PERSISTENT
                   : spec.lifetime == Lifetime::BootTime ? FWPM_FILTER_FLAG_BOOTTIME
                                                         : FWPM_FILTER_FLAG_NONE;
    filter.displayData.name = const_cast<wchar_t*>(spec.name.c_str());
    filter.providerKey = &providerKey;
    filter.layerKey = LayerKey(spec.layer);
    filter.subLayerKey = kSublayerKey;
    filter.weight.type = FWP_UINT8;
    filter.weight.uint8 = spec.weight;
    filter.action.type = spec.action == Action::Permit ? FWP_ACTION_PERMIT : FWP_ACTION_BLOCK;
    filter.numFilterConditions = static_cast<UINT32>(conditions.size());
    filter.filterCondition = conditions.empty() ? nullptr : conditions.data();

    UINT64 id = 0;
    CheckWfp(L"FwpmFilterAdd0", FwpmFilterAdd0(engine, &filter, nullptr, &id));
    return id;
}

}  // namespace fw
