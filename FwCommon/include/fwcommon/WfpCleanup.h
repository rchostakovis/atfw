#pragma once
// Emergência (SPEC 9.3, `fw panic`): encontra e remove TODOS os objetos do provider do firewall
// na WFP (filtros dinâmicos, persistentes e de boot, em qualquer camada; sublayer; provider),
// sem depender do serviço nem do banco.

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace fw {

struct ProviderFilter {
    std::uint64_t id = 0;
    std::wstring layer;  // nome da camada (ex.: ALE_AUTH_CONNECT_V4) ou o GUID
    std::wstring name;
    bool persistent = false;
    bool bootTime = false;
};

struct ProviderObjects {
    std::vector<ProviderFilter> filters;
    bool sublayer = false;
    bool provider = false;

    [[nodiscard]] bool Empty() const { return filters.empty() && !sublayer && !provider; }
};

// Lista os objetos do provider (não altera nada). Lança WfpError.
ProviderObjects FindProviderObjects(HANDLE engine);

// Remove os objetos do provider numa transação (tudo ou nada) e devolve o que foi removido.
// Lança WfpError (nada removido).
ProviderObjects RemoveProviderObjects(HANDLE engine);

}  // namespace fw
