#pragma once
// Objetos do provider do firewall na WFP.
// - Emergência (SPEC 9.3, `atfw panic`): encontra e remove TODOS (filtros dinâmicos, persistentes e
//   de boot, em qualquer camada; sublayer; provider), sem depender do serviço nem do banco.
// - Reconciliação (SPEC 5.5, M7b): decide quais filtros do provider o serviço mantém.

#include "fwcommon/WfpFilters.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace fw {

struct ProviderFilter {
    std::uint64_t id = 0;
    GUID key{};
    std::wstring layer;  // nome da camada (ex.: ALE_AUTH_CONNECT_V4) ou o GUID
    std::wstring name;
    bool persistent = false;
    bool bootTime = false;
};

struct ProviderObjects {
    std::vector<ProviderFilter> filters;
    bool sublayer = false;
    bool provider = false;
    bool sublayerPersistent = false;
    bool providerPersistent = false;

    [[nodiscard]] bool Empty() const { return filters.empty() && !sublayer && !provider; }
};

// Lista os objetos do provider (não altera nada). Lança WfpError.
ProviderObjects FindProviderObjects(HANDLE engine);

// Remove os objetos do provider numa transação (tudo ou nada) e devolve o que foi removido.
// Lança WfpError (nada removido).
ProviderObjects RemoveProviderObjects(HANDLE engine);

// Plano da reconciliação: os filtros fixos (nega-tudo persistente e de boot, com chave fixa) que
// já existem com a mesma chave e o mesmo tempo de vida ficam; os que faltam são criados; todos os
// outros filtros do provider (permissões antigas, sobras) são apagados. Função pura (testável).
struct FilterPlan {
    std::vector<std::uint64_t> remove;                 // ids a apagar
    std::vector<size_t> add;                           // índices em `fixed` a criar
    std::vector<std::pair<size_t, std::uint64_t>> kept;  // índice em `fixed` -> id existente
};
FilterPlan PlanFilters(const std::vector<ProviderFilter>& existing,
                       const std::vector<FilterSpec>& fixed);

}  // namespace fw
