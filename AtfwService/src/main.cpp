// AtfwService — serviço Windows dono dos filtros WFP (SPEC seção 4).
//
//   AtfwService.exe install     instala o serviço (início automático, depende do BFE) e o inicia
//   AtfwService.exe uninstall   para e remove o serviço e os filtros do firewall (persistentes e de boot)
//   AtfwService.exe console [--no-wfp] [--db <arquivo>]
//                             roda em primeiro plano (depuração), até Ctrl+C
//   (sem argumentos)          chamado pelo Gerenciador de Serviços

#include "FirewallCore.h"
#include "Log.h"
#include "PipeServer.h"

#include "fwcommon/Console.h"
#include "fwcommon/Database.h"
#include "fwcommon/Protocol.h"
#include "fwcommon/Security.h"
#include "fwcommon/Text.h"
#include "fwcommon/Version.h"
#include "fwcommon/WfpCleanup.h"
#include "fwcommon/WfpEngine.h"
#include "fwcommon/WfpError.h"

#include <windows.h>

#include <cstdio>
#include <string>
#include <string_view>

namespace {

constexpr wchar_t kServiceName[] = L"AtfwService";
constexpr wchar_t kDisplayName[] = L"Another Tiny Firewall";
constexpr wchar_t kDescription[] =
    L"Windows Filtering Platform firewall: blocks everything by default and allows only "
    L"what the rules permit.";

SERVICE_STATUS_HANDLE g_statusHandle = nullptr;
SERVICE_STATUS g_status{};
HANDLE g_stopEvent = nullptr;

// Falha interna: registra código e endereço (relativo ao módulo) no log antes de terminar.
// O Gerenciador de Serviços reinicia o serviço (ações de falha configuradas no install).
LONG WINAPI OnCrash(EXCEPTION_POINTERS* info) {
    const auto* record = info->ExceptionRecord;
    const auto address = reinterpret_cast<ULONG_PTR>(record->ExceptionAddress);
    HMODULE module = nullptr;
    wchar_t name[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(address), &module)) {
        GetModuleFileNameW(module, name, MAX_PATH);
    }
    fwsvc::Log(L"INTERNAL FAILURE 0x{:08X} at {}+0x{:X}", record->ExceptionCode, name,
               address - reinterpret_cast<ULONG_PTR>(module));
    return EXCEPTION_CONTINUE_SEARCH;
}

std::wstring LogPath() {
    const std::wstring db = fw::DefaultDatabasePath();
    return db.substr(0, db.find_last_of(L'\\')) + L"\\service.log";
}

// O log abre antes do banco: a pasta (com a ACL restrita) tem de existir antes.
void OpenLogFile(bool echoToConsole) {
    try {
        fw::EnsureDataDirectory();
    } catch (const fw::DatabaseError&) {
        // Sem a pasta, o log fica só no console; o erro aparece quando o banco abrir.
    }
    fwsvc::LogOpen(LogPath(), echoToConsole);
}

void SetState(DWORD state, DWORD exitCode = NO_ERROR, DWORD waitHintMs = 0) {
    static DWORD checkpoint = 1;
    g_status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_status.dwCurrentState = state;
    g_status.dwWin32ExitCode = exitCode;
    g_status.dwWaitHint = waitHintMs;
    g_status.dwControlsAccepted =
        state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    g_status.dwCheckPoint =
        (state == SERVICE_RUNNING || state == SERVICE_STOPPED) ? 0 : checkpoint++;
    SetServiceStatus(g_statusHandle, &g_status);
}

DWORD WINAPI OnControl(DWORD control, DWORD, LPVOID, LPVOID) {
    switch (control) {
        case SERVICE_CONTROL_STOP:
        case SERVICE_CONTROL_SHUTDOWN:
            SetState(SERVICE_STOP_PENDING, NO_ERROR, 10000);
            SetEvent(g_stopEvent);
            return NO_ERROR;
        case SERVICE_CONTROL_INTERROGATE:
            return NO_ERROR;
        default:
            return ERROR_CALL_NOT_IMPLEMENTED;
    }
}

// Inicia núcleo + pipe, espera o evento de parada e encerra. Retorna o código de saída.
DWORD Run(const fwsvc::FirewallCore::Options& options, const std::function<void()>& onRunning) {
    fwsvc::FirewallCore core(options);
    fwsvc::PipeServer server(core, fw::PipeName());
    try {
        core.Start();
        server.Start();
    } catch (const fw::WfpError& e) {
        fwsvc::Log(L"failed to start: {}", e.Describe());
        return e.Code();
    } catch (const std::exception& e) {
        fwsvc::Log(L"failed to start: {}", fw::FromUtf8(e.what()));
        return ERROR_SERVICE_SPECIFIC_ERROR;
    }
    fwsvc::Log(L"{} {} running", fw::kProductName, fw::kProductVersion);
    onRunning();

    WaitForSingleObject(g_stopEvent, INFINITE);

    fwsvc::Log(L"stopping");
    server.Stop();
    core.Stop();
    fwsvc::Log(L"stopped");
    return NO_ERROR;
}

void WINAPI ServiceMain(DWORD, LPWSTR*) {
    g_statusHandle = RegisterServiceCtrlHandlerExW(kServiceName, OnControl, nullptr);
    if (g_statusHandle == nullptr) {
        return;
    }
    SetState(SERVICE_START_PENDING, NO_ERROR, 30000);
    OpenLogFile(false);

    const DWORD code = Run({}, [] { SetState(SERVICE_RUNNING); });
    if (code == ERROR_SERVICE_SPECIFIC_ERROR) {
        g_status.dwServiceSpecificExitCode = 1;
    }
    SetState(SERVICE_STOPPED, code);
}

BOOL WINAPI OnConsoleCtrl(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT) {
        SetEvent(g_stopEvent);
        return TRUE;
    }
    return FALSE;
}

int RunConsole(int argc, wchar_t* argv[]) {
    fwsvc::FirewallCore::Options options;
    for (int i = 2; i < argc; ++i) {
        const std::wstring_view arg = argv[i];
        if (arg == L"--no-wfp") {
            options.useWfp = false;
        } else if (arg == L"--db" && i + 1 < argc) {
            options.dbPath = argv[++i];
        } else {
            std::fwprintf(stderr, L"AtfwService: unknown option: %s\n", argv[i]);
            return 1;
        }
    }
    if (options.useWfp && !fw::IsProcessElevated()) {
        std::fwprintf(stderr, L"AtfwService: console mode requires an administrator (or use --no-wfp).\n");
        return 2;
    }
    // Log em arquivo só no uso real (banco padrão com WFP); nos testes, só no console.
    if (options.dbPath.empty() && options.useWfp) {
        OpenLogFile(true);
    } else {
        fwsvc::LogOpen(L"", true);
    }
    SetConsoleCtrlHandler(OnConsoleCtrl, TRUE);
    const DWORD code = Run(options, [] {
        std::wprintf(L"Ready. Press Ctrl+C to stop.\n");
        std::fflush(stdout);
    });
    return code == NO_ERROR ? 0 : 1;
}

// --- Instalação ---------------------------------------------------------------

struct ScHandle {
    SC_HANDLE h = nullptr;
    ~ScHandle() {
        if (h != nullptr) {
            CloseServiceHandle(h);
        }
    }
};

int Fail(const wchar_t* what) {
    const DWORD err = GetLastError();
    std::fwprintf(stderr, L"AtfwService: %s: %s\n", what, fw::ErrorMessage(err).c_str());
    return 1;
}

bool WaitForState(SC_HANDLE service, DWORD wanted, DWORD timeoutMs) {
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    SERVICE_STATUS st{};
    while (QueryServiceStatus(service, &st) && st.dwCurrentState != wanted) {
        if (GetTickCount64() > deadline) {
            return false;
        }
        Sleep(250);
    }
    return st.dwCurrentState == wanted;
}

int Install() {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::wstring command = L"\"" + std::wstring(exe) + L"\"";

    ScHandle scm{OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE)};
    if (scm.h == nullptr) {
        return Fail(L"OpenSCManager (run as administrator)");
    }
    ScHandle service{CreateServiceW(scm.h, kServiceName, kDisplayName, SERVICE_ALL_ACCESS,
                                    SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START,
                                    SERVICE_ERROR_NORMAL, command.c_str(), nullptr, nullptr,
                                    L"BFE\0", nullptr /* LocalSystem */, nullptr)};
    if (service.h == nullptr) {
        return Fail(L"CreateService");
    }

    SERVICE_DESCRIPTIONW description{const_cast<wchar_t*>(kDescription)};
    ChangeServiceConfig2W(service.h, SERVICE_CONFIG_DESCRIPTION, &description);

    // Reinicia sozinho se cair: enquanto isso o nega-tudo persistente bloqueia tudo (as permissões
    // são da sessão do serviço e somem com ele).
    SC_ACTION actions[3] = {{SC_ACTION_RESTART, 5000}, {SC_ACTION_RESTART, 5000},
                            {SC_ACTION_RESTART, 30000}};
    SERVICE_FAILURE_ACTIONSW failure{};
    failure.dwResetPeriod = 24 * 60 * 60;
    failure.cActions = 3;
    failure.lpsaActions = actions;
    ChangeServiceConfig2W(service.h, SERVICE_CONFIG_FAILURE_ACTIONS, &failure);

    std::wprintf(L"Service %s installed: %s\n", kServiceName, command.c_str());
    if (!StartServiceW(service.h, 0, nullptr)) {
        return Fail(L"StartService");
    }
    if (!WaitForState(service.h, SERVICE_RUNNING, 30000)) {
        std::fwprintf(stderr, L"AtfwService: the service did not reach RUNNING; see %s\n",
                      LogPath().c_str());
        return 1;
    }
    std::wprintf(L"Service started. Log: %s\n", LogPath().c_str());
    return 0;
}

int Uninstall() {
    ScHandle scm{OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT)};
    if (scm.h == nullptr) {
        return Fail(L"OpenSCManager (run as administrator)");
    }
    ScHandle service{OpenServiceW(scm.h, kServiceName, SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE)};
    if (service.h == nullptr) {
        return Fail(L"OpenService");
    }
    SERVICE_STATUS st{};
    if (ControlService(service.h, SERVICE_CONTROL_STOP, &st)) {
        std::wprintf(L"Stopping the service...\n");
        WaitForState(service.h, SERVICE_STOPPED, 30000);
    }
    // Os filtros persistentes e de boot ficam depois que o serviço para (SPEC 5.5): desinstalar
    // remove todos (o mesmo que o `atfw panic`). O banco fica.
    try {
        fw::WfpEngine engine;
        fw::CheckWfp(L"FwpmEngineOpen0",
                     engine.Open(fw::WfpEngine::Session::Dynamic, L"atfw uninstall"));
        const fw::ProviderObjects removed = fw::RemoveProviderObjects(engine.Get());
        std::wprintf(L"Firewall filters removed from WFP: %zu.\n", removed.filters.size());
    } catch (const fw::WfpError& e) {
        std::fwprintf(stderr,
                      L"AtfwService: could not remove the filters (%s).\n"
                      L"The service was NOT removed. Try again, or use: atfw panic\n",
                      e.Describe().c_str());
        return 1;
    }
    if (!DeleteService(service.h)) {
        return Fail(L"DeleteService");
    }
    std::wprintf(L"Service %s removed.\n", kServiceName);
    return 0;
}

void PrintUsage() {
    std::wprintf(
        L"Usage: AtfwService.exe <command>   (requires administrator)\n"
        L"\n"
        L"  install                  installs the service (automatic start) and starts it\n"
        L"  uninstall                stops and removes the service and the firewall filters\n"
        L"  console [--no-wfp] [--db <file>]\n"
        L"                           runs in the foreground until Ctrl+C (debugging);\n"
        L"                           --no-wfp: no filters, only database and pipe\n");
}

}  // namespace

int wmain(int argc, wchar_t* argv[]) {
    fw::InitConsoleUtf8();
    SetUnhandledExceptionFilter(OnCrash);
    g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    if (argc >= 2) {
        const std::wstring_view cmd = argv[1];
        if (cmd == L"install") {
            return Install();
        }
        if (cmd == L"uninstall") {
            return Uninstall();
        }
        if (cmd == L"console") {
            return RunConsole(argc, argv);
        }
        PrintUsage();
        return cmd == L"help" || cmd == L"--help" ? 0 : 1;
    }

    SERVICE_TABLE_ENTRYW table[] = {{const_cast<wchar_t*>(kServiceName), ServiceMain},
                                    {nullptr, nullptr}};
    if (!StartServiceCtrlDispatcherW(table)) {
        if (GetLastError() == ERROR_FAILED_SERVICE_CONTROLLER_CONNECT) {
            PrintUsage();  // executado à mão, não pelo Gerenciador de Serviços
            return 1;
        }
        return Fail(L"StartServiceCtrlDispatcher");
    }
    return 0;
}
