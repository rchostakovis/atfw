#include "fwcommon/WfpFilters.h"

#include "fwcommon/Guids.h"
#include "fwcommon/WfpError.h"

// Define os GUIDs das camadas/condições da WFP (declarados com DEFINE_GUID em fwpmu.h)
// nesta unidade de tradução.
#include <initguid.h>

#include <fwpmu.h>

#include <format>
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
    throw std::invalid_argument("direção inválida");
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
    throw std::invalid_argument("protocolo inválido");
}

bool HasPorts(Protocol p) {
    return p == Protocol::Tcp || p == Protocol::Udp || p == Protocol::TcpUdp;
}

bool IsIcmp(Protocol p) { return p == Protocol::Icmp || p == Protocol::IcmpV6; }

void AppendRanges(std::vector<Condition>& out, Condition::Field field,
                  const std::vector<PortRange>& ranges) {
    for (const PortRange& r : ranges) {
        if (r.first > r.last) {
            throw std::invalid_argument("faixa de portas/tipos invertida");
        }
        out.push_back({field, r.first, r.last});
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
    throw std::invalid_argument("camada inválida");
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
    }
    throw std::invalid_argument("campo inválido");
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
    }
    return L"?";
}

}  // namespace

std::vector<FilterSpec> BuildBlockAllFilters() {
    std::vector<FilterSpec> specs;
    for (Layer layer : {Layer::ConnectV4, Layer::ConnectV6, Layer::RecvAcceptV4,
                        Layer::RecvAcceptV6}) {
        specs.push_back({layer, Action::Block, kBlockAllWeight, L"atfw: nega tudo", {}});
    }
    return specs;
}

std::vector<FilterSpec> BuildRuleFilters(const Rule& rule) {
    if ((!rule.remotePorts.empty() || !rule.localPorts.empty()) && !HasPorts(rule.protocol)) {
        throw std::invalid_argument("portas exigem protocolo TCP e/ou UDP");
    }
    if (!rule.icmpTypes.empty() && !IsIcmp(rule.protocol)) {
        throw std::invalid_argument("tipos ICMP exigem protocolo ICMP ou ICMPv6");
    }

    std::vector<FilterSpec> specs;
    for (Layer layer : LayersFor(rule.direction)) {
        // ICMP só existe em IPv4 e ICMPv6 só em IPv6.
        if ((rule.protocol == Protocol::Icmp && IsV6(layer)) ||
            (rule.protocol == Protocol::IcmpV6 && !IsV6(layer))) {
            continue;
        }

        FilterSpec spec{layer, Action::Permit, kPermitWeight, L"atfw: " + rule.name, {}};
        if (rule.loopbackOnly) {
            spec.conditions.push_back(
                {Condition::Field::Flags, FWP_CONDITION_FLAG_IS_LOOPBACK, 0});
        }
        for (std::uint32_t proto : ProtocolNumbers(rule.protocol)) {
            spec.conditions.push_back({Condition::Field::Protocol, proto, proto});
        }
        AppendRanges(spec.conditions, Condition::Field::RemotePort, rule.remotePorts);
        AppendRanges(spec.conditions, Condition::Field::LocalPort, rule.localPorts);
        AppendRanges(spec.conditions, Condition::Field::IcmpType, rule.icmpTypes);
        specs.push_back(std::move(spec));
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
        if (c.field == Condition::Field::Flags) {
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

void AddProviderAndSublayer(HANDLE engine) {
    FWPM_PROVIDER0 provider{};
    provider.providerKey = kProviderKey;
    provider.displayData.name = const_cast<wchar_t*>(L"Another Tiny Firewall");
    provider.displayData.description = const_cast<wchar_t*>(L"atfw provider");
    CheckWfp(L"FwpmProviderAdd0", FwpmProviderAdd0(engine, &provider, nullptr));

    GUID providerKey = kProviderKey;
    FWPM_SUBLAYER0 sublayer{};
    sublayer.subLayerKey = kSublayerKey;
    sublayer.displayData.name = const_cast<wchar_t*>(L"Another Tiny Firewall");
    sublayer.displayData.description = const_cast<wchar_t*>(L"atfw sublayer");
    sublayer.providerKey = &providerKey;
    sublayer.weight = kSublayerWeight;
    CheckWfp(L"FwpmSubLayerAdd0", FwpmSubLayerAdd0(engine, &sublayer, nullptr));
}

std::uint64_t AddFilter(HANDLE engine, const FilterSpec& spec) {
    // Armazenamento estável para os FWP_RANGE0 apontados pelas condições.
    std::vector<FWP_RANGE0> ranges;
    ranges.reserve(spec.conditions.size());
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
