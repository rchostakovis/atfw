#include "fwcommon/WfpCleanup.h"

#include "fwcommon/Guids.h"
#include "fwcommon/WfpError.h"
#include "fwcommon/WfpFilters.h"

#include <fwpmu.h>
#include <objbase.h>

#pragma comment(lib, "Ole32.lib")

#include <format>

namespace fw {

namespace {

std::wstring GuidText(const GUID& g) {
    wchar_t buffer[64] = {};
    StringFromGUID2(g, buffer, 64);
    return buffer;
}

// Nome curto da camada (FWPM_LAYER_ALE_AUTH_CONNECT_V4 -> ALE_AUTH_CONNECT_V4). O displayData da WFP
// vem no idioma do Windows; só as camadas que não são nossas usam esse nome.
std::wstring LayerText(const FWPM_LAYER0& layer) {
    static const std::pair<const GUID*, const wchar_t*> kKnown[] = {
        {&FWPM_LAYER_ALE_AUTH_CONNECT_V4, L"ALE_AUTH_CONNECT_V4"},
        {&FWPM_LAYER_ALE_AUTH_CONNECT_V6, L"ALE_AUTH_CONNECT_V6"},
        {&FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4, L"ALE_AUTH_RECV_ACCEPT_V4"},
        {&FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V6, L"ALE_AUTH_RECV_ACCEPT_V6"},
    };
    for (const auto& [key, name] : kKnown) {
        if (IsEqualGUID(layer.layerKey, *key)) {
            return name;
        }
    }
    return layer.displayData.name ? layer.displayData.name : GuidText(layer.layerKey);
}

template <typename F>
void ForEachLayer(HANDLE engine, F&& f) {
    HANDLE enumHandle = nullptr;
    CheckWfp(L"FwpmLayerCreateEnumHandle0", FwpmLayerCreateEnumHandle0(engine, nullptr, &enumHandle));
    FWPM_LAYER0** layers = nullptr;
    UINT32 count = 0;
    const DWORD rc = FwpmLayerEnum0(engine, enumHandle, INFINITE, &layers, &count);
    FwpmLayerDestroyEnumHandle0(engine, enumHandle);
    CheckWfp(L"FwpmLayerEnum0", rc);
    try {
        for (UINT32 i = 0; i < count; ++i) {
            f(*layers[i]);
        }
    } catch (...) {
        FwpmFreeMemory0(reinterpret_cast<void**>(&layers));
        throw;
    }
    FwpmFreeMemory0(reinterpret_cast<void**>(&layers));
}

}  // namespace

ProviderObjects FindProviderObjects(HANDLE engine) {
    ProviderObjects found;
    GUID providerKey = kProviderKey;

    ForEachLayer(engine, [&](const FWPM_LAYER0& layer) {
        // Filtros do provider nesta camada, incluindo os de boot e os desativados.
        FWPM_FILTER_ENUM_TEMPLATE0 tmpl{};
        tmpl.providerKey = &providerKey;
        tmpl.layerKey = layer.layerKey;
        tmpl.enumType = FWP_FILTER_ENUM_OVERLAPPING;
        tmpl.flags = FWP_FILTER_ENUM_FLAG_INCLUDE_BOOTTIME | FWP_FILTER_ENUM_FLAG_INCLUDE_DISABLED;
        tmpl.actionMask = 0xFFFFFFFF;

        HANDLE enumHandle = nullptr;
        CheckWfp(L"FwpmFilterCreateEnumHandle0",
                 FwpmFilterCreateEnumHandle0(engine, &tmpl, &enumHandle));
        FWPM_FILTER0** filters = nullptr;
        UINT32 count = 0;
        const DWORD rc = FwpmFilterEnum0(engine, enumHandle, INFINITE, &filters, &count);
        FwpmFilterDestroyEnumHandle0(engine, enumHandle);
        CheckWfp(L"FwpmFilterEnum0", rc);
        for (UINT32 i = 0; i < count; ++i) {
            const FWPM_FILTER0& f = *filters[i];
            // O template já filtra pelo provider; confere de novo por segurança.
            if (f.providerKey == nullptr || !IsEqualGUID(*f.providerKey, kProviderKey)) {
                continue;
            }
            found.filters.push_back({
                .id = f.filterId,
                .key = f.filterKey,
                .layer = LayerText(layer),
                .name = f.displayData.name ? f.displayData.name : L"",
                .persistent = (f.flags & FWPM_FILTER_FLAG_PERSISTENT) != 0,
                .bootTime = (f.flags & FWPM_FILTER_FLAG_BOOTTIME) != 0,
            });
        }
        FwpmFreeMemory0(reinterpret_cast<void**>(&filters));
    });

    FWPM_SUBLAYER0* sublayer = nullptr;
    const DWORD subRc = FwpmSubLayerGetByKey0(engine, &kSublayerKey, &sublayer);
    if (subRc == ERROR_SUCCESS) {
        found.sublayer = true;
        found.sublayerPersistent = (sublayer->flags & FWPM_SUBLAYER_FLAG_PERSISTENT) != 0;
        FwpmFreeMemory0(reinterpret_cast<void**>(&sublayer));
    } else if (subRc != static_cast<DWORD>(FWP_E_SUBLAYER_NOT_FOUND)) {
        CheckWfp(L"FwpmSubLayerGetByKey0", subRc);
    }

    FWPM_PROVIDER0* provider = nullptr;
    const DWORD provRc = FwpmProviderGetByKey0(engine, &kProviderKey, &provider);
    if (provRc == ERROR_SUCCESS) {
        found.provider = true;
        found.providerPersistent = (provider->flags & FWPM_PROVIDER_FLAG_PERSISTENT) != 0;
        FwpmFreeMemory0(reinterpret_cast<void**>(&provider));
    } else if (provRc != static_cast<DWORD>(FWP_E_PROVIDER_NOT_FOUND)) {
        CheckWfp(L"FwpmProviderGetByKey0", provRc);
    }
    return found;
}

ProviderObjects RemoveProviderObjects(HANDLE engine) {
    WfpTransaction txn(engine);
    ProviderObjects found = FindProviderObjects(engine);
    for (const ProviderFilter& f : found.filters) {
        const DWORD rc = FwpmFilterDeleteById0(engine, f.id);
        if (rc != static_cast<DWORD>(FWP_E_FILTER_NOT_FOUND)) {
            CheckWfp(L"FwpmFilterDeleteById0", rc);
        }
    }
    if (found.sublayer) {
        CheckWfp(L"FwpmSubLayerDeleteByKey0", FwpmSubLayerDeleteByKey0(engine, &kSublayerKey));
    }
    if (found.provider) {
        CheckWfp(L"FwpmProviderDeleteByKey0", FwpmProviderDeleteByKey0(engine, &kProviderKey));
    }
    txn.Commit();
    return found;
}

FilterPlan PlanFilters(const std::vector<ProviderFilter>& existing,
                       const std::vector<FilterSpec>& fixed) {
    FilterPlan plan;
    std::vector<bool> keep(existing.size(), false);
    for (size_t i = 0; i < fixed.size(); ++i) {
        const FilterSpec& spec = fixed[i];
        const bool wantPersistent = spec.lifetime == Lifetime::Persistent;
        const bool wantBoot = spec.lifetime == Lifetime::BootTime;
        bool found = false;
        for (size_t j = 0; j < existing.size() && !found; ++j) {
            const ProviderFilter& f = existing[j];
            if (!keep[j] && IsEqualGUID(f.key, spec.key) && f.persistent == wantPersistent &&
                f.bootTime == wantBoot) {
                keep[j] = true;
                plan.kept.emplace_back(i, f.id);
                found = true;
            }
        }
        if (!found) {
            plan.add.push_back(i);
        }
    }
    for (size_t j = 0; j < existing.size(); ++j) {
        if (!keep[j]) {
            plan.remove.push_back(existing[j].id);
        }
    }
    return plan;
}

}  // namespace fw
