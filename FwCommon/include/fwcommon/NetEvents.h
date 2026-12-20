#pragma once
// Registro de bloqueios via eventos de rede da WFP (SPEC 5.6).

#include "fwcommon/BlockEvent.h"
#include "fwcommon/WfpFilters.h"

#include <windows.h>

#include <fwpmu.h>

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>

namespace fw {

// Liga a coleta de eventos de rede (FWPM_ENGINE_COLLECT_NET_EVENTS) se estiver desligada.
// É uma opção global da máquina: Restore() devolve o valor anterior se foi alterado.
class NetEventCollection {
public:
    explicit NetEventCollection(HANDLE engine);  // lança WfpError
    ~NetEventCollection();
    NetEventCollection(const NetEventCollection&) = delete;
    NetEventCollection& operator=(const NetEventCollection&) = delete;

    [[nodiscard]] bool Changed() const noexcept { return changed_; }
    void Restore() noexcept;

private:
    HANDLE engine_;
    bool changed_ = false;
};

// Converte caminhos de dispositivo (\device\harddiskvolume3\...) em caminhos DOS (C:\...).
class DevicePathMapper {
public:
    std::wstring ToDosPath(const std::wstring& devicePath);

private:
    void Refresh();
    std::map<std::wstring, std::wstring> prefixes_;  // "\device\harddiskvolume3" (minúsculo) -> "C:"
    bool loaded_ = false;
    // Caminho DOS como a WFP informa (minúsculo) -> grafia real (ActualCasePath), para não abrir
    // o arquivo a cada bloqueio. Esvaziado quando passa do limite.
    std::unordered_map<std::wstring, std::wstring> actualCase_;
};

// Assina os eventos CLASSIFY_DROP e entrega ao callback apenas os causados pelos filtros
// informados (os "nega tudo" do firewall). O callback roda numa thread da WFP.
class NetEventMonitor {
public:
    using Callback = std::function<void(const BlockEvent&)>;

    NetEventMonitor() = default;
    ~NetEventMonitor();
    NetEventMonitor(const NetEventMonitor&) = delete;
    NetEventMonitor& operator=(const NetEventMonitor&) = delete;

    // filters: filterId -> camada. Lança WfpError.
    void Start(HANDLE engine, std::unordered_map<std::uint64_t, Layer> filters, Callback callback);
    // Cancela a assinatura; espera callbacks em andamento. Chamar antes de fechar o engine.
    void Stop() noexcept;

private:
    static void CALLBACK OnEvent(void* context, const FWPM_NET_EVENT5* event);
    void Handle(const FWPM_NET_EVENT5& event);

    HANDLE engine_ = nullptr;
    HANDLE subscription_ = nullptr;
    std::unordered_map<std::uint64_t, Layer> filters_;
    Callback callback_;
    std::mutex mapperMutex_;
    DevicePathMapper mapper_;
};

}  // namespace fw
