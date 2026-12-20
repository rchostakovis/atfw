// atfw panic (SPEC 9.3): emergência. Para o serviço, impede que ele volte sozinho e remove TODOS
// os objetos do firewall na WFP. Não depende do serviço nem do banco.

#include "Commands.h"

#include "fwcommon/WfpCleanup.h"
#include "fwcommon/WfpEngine.h"
#include "fwcommon/WfpError.h"

#include <windows.h>

#include <cstdio>
#include <string_view>

namespace fwcli {

namespace {

constexpr const wchar_t* kServiceName = L"AtfwService";

struct ServiceOutcome {
    bool installed = false;
    bool wasRunning = false;
    bool stopped = false;
    bool madeManual = false;
    DWORD error = ERROR_SUCCESS;
};

// Para o serviço (espera até 20 s) e troca a inicialização automática por manual, para um
// reinício não reaplicar as regras que derrubaram a rede.
ServiceOutcome StopService(bool dryRun) {
    ServiceOutcome out;
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (scm == nullptr) {
        out.error = GetLastError();
        return out;
    }
    SC_HANDLE svc = OpenServiceW(scm, kServiceName,
                                 SERVICE_STOP | SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG |
                                     SERVICE_CHANGE_CONFIG);
    if (svc == nullptr) {
        out.error = GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST ? ERROR_SUCCESS : GetLastError();
        CloseServiceHandle(scm);
        return out;
    }
    out.installed = true;

    SERVICE_STATUS status{};
    QueryServiceStatus(svc, &status);
    out.wasRunning = status.dwCurrentState != SERVICE_STOPPED;

    // Inicialização automática -> manual.
    DWORD needed = 0;
    QueryServiceConfigW(svc, nullptr, 0, &needed);
    std::vector<BYTE> buffer(needed);
    auto* config = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buffer.data());
    if (needed > 0 && QueryServiceConfigW(svc, config, needed, &needed) &&
        config->dwStartType == SERVICE_AUTO_START) {
        if (dryRun) {
            out.madeManual = true;
        } else if (ChangeServiceConfigW(svc, SERVICE_NO_CHANGE, SERVICE_DEMAND_START,
                                        SERVICE_NO_CHANGE, nullptr, nullptr, nullptr, nullptr,
                                        nullptr, nullptr, nullptr)) {
            out.madeManual = true;
        } else {
            out.error = GetLastError();
        }
    }

    if (out.wasRunning && !dryRun) {
        if (!ControlService(svc, SERVICE_CONTROL_STOP, &status) &&
            GetLastError() != ERROR_SERVICE_NOT_ACTIVE) {
            out.error = GetLastError();
        }
        for (int i = 0; i < 40 && status.dwCurrentState != SERVICE_STOPPED; ++i) {
            Sleep(500);
            if (!QueryServiceStatus(svc, &status)) {
                break;
            }
        }
        out.stopped = status.dwCurrentState == SERVICE_STOPPED;
    }
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return out;
}

void PrintFilters(const fw::ProviderObjects& objects) {
    for (const auto& f : objects.filters) {
        std::wprintf(L"  filter %llu  %-24s %s%s%s\n", static_cast<unsigned long long>(f.id),
                     f.layer.c_str(), f.name.c_str(), f.persistent ? L"  [persistent]" : L"",
                     f.bootTime ? L"  [boot]" : L"");
    }
}

}  // namespace

int Panic(int argc, wchar_t* argv[]) {
    bool dryRun = false;
    for (int i = 2; i < argc; ++i) {
        if (std::wstring_view(argv[i]) == L"--dry-run") {
            dryRun = true;
        } else {
            std::fwprintf(stderr, L"Usage: atfw panic [--dry-run]\n");
            return 1;
        }
    }

    // 1. Serviço: parar antes de mexer nos filtros (ele é o dono e poderia recriá-los).
    const ServiceOutcome svc = StopService(dryRun);
    if (svc.error == ERROR_ACCESS_DENIED) {
        std::fwprintf(stderr, L"atfw: atfw panic requires an administrator (elevated) prompt.\n");
        return 2;
    }
    if (!svc.installed) {
        std::wprintf(L"Service AtfwService: not installed.\n");
    } else if (dryRun) {
        std::wprintf(L"Service AtfwService: %s%s\n", svc.wasRunning ? L"would be stopped" : L"already stopped",
                     svc.madeManual ? L"; startup would become manual" : L"");
    } else {
        std::wprintf(L"Service AtfwService: %s%s\n",
                     !svc.wasRunning ? L"was already stopped"
                     : svc.stopped   ? L"stopped"
                                     : L"did NOT stop in time (continuing anyway)",
                     svc.madeManual ? L"; startup is now manual" : L"");
        if (svc.error != ERROR_SUCCESS) {
            std::fwprintf(stderr, L"warning: service: %s\n", fw::ErrorMessage(svc.error).c_str());
        }
    }

    // 2. WFP: todos os objetos do provider, direto no engine.
    fw::WfpEngine engine;
    const DWORD rc = engine.Open(fw::WfpEngine::Session::Static, L"atfw panic");
    if (rc != ERROR_SUCCESS) {
        std::fwprintf(stderr, L"atfw: could not open WFP: %s\n",
                      fw::ErrorMessage(rc).c_str());
        if (rc == ERROR_ACCESS_DENIED) {
            std::fwprintf(stderr, L"atfw: atfw panic requires an administrator (elevated) prompt.\n");
            return 2;
        }
        return 1;
    }
    try {
        const fw::ProviderObjects objects =
            dryRun ? fw::FindProviderObjects(engine.Get()) : fw::RemoveProviderObjects(engine.Get());
        if (objects.Empty()) {
            std::wprintf(L"WFP: no firewall objects found. The network is not being "
                         L"filtered by it.\n");
        } else {
            std::wprintf(L"WFP: %zu filter(s)%s%s %s\n", objects.filters.size(),
                         objects.sublayer ? L", the sublayer" : L"",
                         objects.provider ? L" and the provider" : L"",
                         dryRun ? L"would be removed:" : L"removed:");
            PrintFilters(objects);
        }
    } catch (const fw::WfpError& e) {
        std::fwprintf(stderr, L"atfw: %s\nfw: nothing was removed from WFP.\n", e.Describe().c_str());
        if (e.Code() == ERROR_ACCESS_DENIED) {
            std::fwprintf(stderr, L"atfw: atfw panic requires an administrator (elevated) prompt.\n");
            return 2;
        }
        return 1;
    }

    if (!dryRun) {
        std::wprintf(L"\nThe network is open: the firewall no longer filters anything.\n");
        if (svc.installed) {
            std::wprintf(L"To protect it again (in an administrator prompt):\n"
                         L"  sc config AtfwService start= auto\n"
                         L"  sc start AtfwService\n");
        }
    }
    return 0;
}

}  // namespace fwcli
