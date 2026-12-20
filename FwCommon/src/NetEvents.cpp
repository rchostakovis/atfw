#include "fwcommon/NetEvents.h"

#include "fwcommon/Text.h"
#include "fwcommon/WfpError.h"

#include <fwpmu.h>
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <format>

namespace fw {

namespace {

std::wstring Lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return s;
}

std::wstring FileTimeToIso(const FILETIME& ft) {
    SYSTEMTIME st{};
    if (!FileTimeToSystemTime(&ft, &st)) {
        return {};
    }
    return std::format(L"{:04}-{:02}-{:02}T{:02}:{:02}:{:02}.{:03}Z", st.wYear, st.wMonth, st.wDay,
                       st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
}

std::wstring V4ToText(UINT32 hostOrder) {
    in_addr a{};
    a.s_addr = htonl(hostOrder);
    wchar_t buf[INET_ADDRSTRLEN] = {};
    InetNtopW(AF_INET, &a, buf, INET_ADDRSTRLEN);
    return buf;
}

std::wstring V6ToText(const FWP_BYTE_ARRAY16& bytes) {
    in6_addr a{};
    std::memcpy(&a, bytes.byteArray16, 16);
    wchar_t buf[INET6_ADDRSTRLEN] = {};
    InetNtopW(AF_INET6, &a, buf, INET6_ADDRSTRLEN);
    return buf;
}

bool IsInbound(Layer layer) { return layer == Layer::RecvAcceptV4 || layer == Layer::RecvAcceptV6; }

}  // namespace

// --- NetEventCollection -----------------------------------------------------

NetEventCollection::NetEventCollection(HANDLE engine) : engine_(engine) {
    FWP_VALUE0* current = nullptr;
    CheckWfp(L"FwpmEngineGetOption0",
             FwpmEngineGetOption0(engine_, FWPM_ENGINE_COLLECT_NET_EVENTS, &current));
    const bool enabled = current->type == FWP_UINT32 && current->uint32 != 0;
    FwpmFreeMemory0(reinterpret_cast<void**>(&current));
    if (!enabled) {
        FWP_VALUE0 on{};
        on.type = FWP_UINT32;
        on.uint32 = 1;
        CheckWfp(L"FwpmEngineSetOption0",
                 FwpmEngineSetOption0(engine_, FWPM_ENGINE_COLLECT_NET_EVENTS, &on));
        changed_ = true;
    }
}

NetEventCollection::~NetEventCollection() { Restore(); }

void NetEventCollection::Restore() noexcept {
    if (changed_) {
        FWP_VALUE0 off{};
        off.type = FWP_UINT32;
        off.uint32 = 0;
        FwpmEngineSetOption0(engine_, FWPM_ENGINE_COLLECT_NET_EVENTS, &off);
        changed_ = false;
    }
}

// --- DevicePathMapper -------------------------------------------------------

void DevicePathMapper::Refresh() {
    prefixes_.clear();
    wchar_t drive[3] = L"A:";
    wchar_t target[1024];
    for (wchar_t letter = L'A'; letter <= L'Z'; ++letter) {
        drive[0] = letter;
        if (QueryDosDeviceW(drive, target, static_cast<DWORD>(std::size(target))) != 0) {
            prefixes_[Lower(target)] = drive;
        }
    }
    loaded_ = true;
}

std::wstring DevicePathMapper::ToDosPath(const std::wstring& devicePath) {
    const std::wstring lower = Lower(devicePath);
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!loaded_ || attempt == 1) {
            Refresh();
        }
        for (const auto& [prefix, drive] : prefixes_) {
            if (lower.size() > prefix.size() && lower.compare(0, prefix.size(), prefix) == 0 &&
                lower[prefix.size()] == L'\\') {
                // A WFP informa o caminho em minúsculas: mostra a grafia real do arquivo.
                const std::wstring dos = drive + devicePath.substr(prefix.size());
                if (const auto it = actualCase_.find(dos); it != actualCase_.end()) {
                    return it->second;
                }
                if (actualCase_.size() >= 2000) {
                    actualCase_.clear();
                }
                return actualCase_.emplace(dos, ActualCasePath(dos)).first->second;
            }
        }
    }
    return devicePath;
}

// --- NetEventMonitor --------------------------------------------------------

NetEventMonitor::~NetEventMonitor() { Stop(); }

void NetEventMonitor::Start(HANDLE engine, std::unordered_map<std::uint64_t, Layer> filters,
                            Callback callback) {
    Stop();
    engine_ = engine;
    filters_ = std::move(filters);
    callback_ = std::move(callback);

    FWPM_NET_EVENT_SUBSCRIPTION0 subscription{};
    subscription.enumTemplate = nullptr;  // todos os eventos; o filtro é feito em Handle()
    CheckWfp(L"FwpmNetEventSubscribe4",
             FwpmNetEventSubscribe4(engine_, &subscription, &NetEventMonitor::OnEvent, this,
                                    &subscription_));
}

void NetEventMonitor::Stop() noexcept {
    if (subscription_ != nullptr) {
        FwpmNetEventUnsubscribe0(engine_, subscription_);
        subscription_ = nullptr;
    }
}

void CALLBACK NetEventMonitor::OnEvent(void* context, const FWPM_NET_EVENT5* event) {
    if (context == nullptr || event == nullptr) {
        return;
    }
    try {
        static_cast<NetEventMonitor*>(context)->Handle(*event);
    } catch (...) {
        // Nunca deixar exceção atravessar a fronteira da WFP.
    }
}

void NetEventMonitor::Handle(const FWPM_NET_EVENT5& event) {
    if (event.type != FWPM_NET_EVENT_TYPE_CLASSIFY_DROP || event.classifyDrop == nullptr) {
        return;
    }
    const auto it = filters_.find(event.classifyDrop->filterId);
    if (it == filters_.end()) {
        return;  // bloqueio de outro firewall/filtro
    }

    const FWPM_NET_EVENT_HEADER3& h = event.header;
    BlockEvent e;
    e.time = FileTimeToIso(h.timeStamp);
    e.filterId = it->first;
    e.layer = LayerName(it->second);
    e.direction = IsInbound(it->second) ? Direction::In : Direction::Out;

    if (h.flags & FWPM_NET_EVENT_FLAG_IP_PROTOCOL_SET) {
        e.protocol = h.ipProtocol;
    }
    const bool v6 = (h.flags & FWPM_NET_EVENT_FLAG_IP_VERSION_SET)
                        ? h.ipVersion == FWP_IP_VERSION_V6
                        : it->second == Layer::ConnectV6 || it->second == Layer::RecvAcceptV6;
    if (h.flags & FWPM_NET_EVENT_FLAG_LOCAL_ADDR_SET) {
        e.localAddress = v6 ? V6ToText(h.localAddrV6) : V4ToText(h.localAddrV4);
    }
    if (h.flags & FWPM_NET_EVENT_FLAG_REMOTE_ADDR_SET) {
        e.remoteAddress = v6 ? V6ToText(h.remoteAddrV6) : V4ToText(h.remoteAddrV4);
    }
    if (h.flags & FWPM_NET_EVENT_FLAG_LOCAL_PORT_SET) {
        e.localPort = h.localPort;
    }
    if (h.flags & FWPM_NET_EVENT_FLAG_REMOTE_PORT_SET) {
        e.remotePort = h.remotePort;
    }
    if ((h.flags & FWPM_NET_EVENT_FLAG_APP_ID_SET) && h.appId.data != nullptr && h.appId.size >= 2) {
        std::wstring device(reinterpret_cast<const wchar_t*>(h.appId.data),
                            h.appId.size / sizeof(wchar_t));
        while (!device.empty() && device.back() == L'\0') {
            device.pop_back();
        }
        std::lock_guard lock(mapperMutex_);
        e.appPath = mapper_.ToDosPath(device);
    }

    if (callback_) {
        callback_(e);
    }
}

// --- BlockEvent helpers -----------------------------------------------------

std::wstring ProtocolName(std::uint8_t protocol) {
    switch (protocol) {
        case 1:
            return L"ICMP";
        case 6:
            return L"TCP";
        case 17:
            return L"UDP";
        case 58:
            return L"ICMPv6";
        default:
            return std::format(L"{}", protocol);
    }
}

std::wstring LocalTimeText(const std::wstring& isoUtc) {
    SYSTEMTIME utc{};
    if (swscanf_s(isoUtc.c_str(), L"%hu-%hu-%huT%hu:%hu:%hu", &utc.wYear, &utc.wMonth, &utc.wDay,
                  &utc.wHour, &utc.wMinute, &utc.wSecond) != 6) {
        return isoUtc;
    }
    SYSTEMTIME local{};
    if (!SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) {
        return isoUtc;
    }
    return std::format(L"{:04}-{:02}-{:02} {:02}:{:02}:{:02}", local.wYear, local.wMonth,
                       local.wDay, local.wHour, local.wMinute, local.wSecond);
}

std::wstring LocalizeLeadingTime(const std::wstring& text) {
    // "AAAA-MM-DDTHH:MM:SSZ" (20 caracteres) seguido de espaço
    constexpr size_t kLength = 20;
    if (text.size() <= kLength || text[4] != L'-' || text[10] != L'T' || text[19] != L'Z' ||
        text[kLength] != L' ') {
        return text;
    }
    const std::wstring stamp = text.substr(0, kLength);
    const std::wstring local = LocalTimeText(stamp);
    return local == stamp ? text : local + text.substr(kLength);
}

}  // namespace fw
