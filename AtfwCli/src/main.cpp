// atfw — linha de comando do firewall (SPEC seção 9).

#include "Commands.h"

#include "fwcommon/Console.h"
#include "fwcommon/Version.h"

#include <windows.h>

#include <cstdio>
#include <string_view>

namespace {

// Falha interna (ex.: violação de acesso): mostra código e endereço relativo ao executável
// antes de o processo terminar, para diagnóstico com o .pdb deste build. Os filtros da sessão
// dinâmica são removidos pela WFP quando o processo termina.
LONG WINAPI OnCrash(EXCEPTION_POINTERS* info) {
    const auto* record = info->ExceptionRecord;
    const auto base = reinterpret_cast<ULONG_PTR>(GetModuleHandleW(nullptr));
    const auto address = reinterpret_cast<ULONG_PTR>(record->ExceptionAddress);
    HMODULE module = nullptr;
    wchar_t name[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(address), &module)) {
        GetModuleFileNameW(module, name, MAX_PATH);
    }
    const auto moduleBase = reinterpret_cast<ULONG_PTR>(module);
    std::fwprintf(stderr,
                  L"\nfw: INTERNAL FAILURE 0x%08lX at address %s+0x%llX (atfw.exe base %p).\n"
                  L"atfw: the process will terminate; the dynamic session filters are removed.\n",
                  record->ExceptionCode, name,
                  static_cast<unsigned long long>(address - (moduleBase ? moduleBase : base)),
                  reinterpret_cast<void*>(base));
    std::fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}

void PrintUsage() {
    std::wprintf(
        L"Usage: atfw <command>\n"
        L"\n"
        L"Commands (talk to the AtfwService service):\n"
        L"  status                    service state, enabled rules and filters\n"
        L"  list [--all]              lists the enabled rules (or all of them)\n"
        L"  enable <id|name>          enables a rule             (*)\n"
        L"  disable <id|name>         disables a rule            (*)\n"
        L"  allow <program> <protocol> <ports> [--in] [--remote <ips>] [--name <name>]\n"
        L"                            creates and enables a rule (*)\n"
        L"                            program: path to the .exe, svc:<service>, system or any\n"
        L"  delete <id|name>          deletes a user-created rule (*)\n"
        L"  events [--last N] [--follow]\n"
        L"                            last N blocks (default 50); --follow keeps watching\n"
        L"  deny <program>            \"Don't allow\": stays blocked, with no notification\n"
        L"  undeny <program>          removes it from the denied list (notifies again)\n"
        L"  denied                    lists the denied programs\n"
        L"  lockdown                  blocks EVERYTHING, whatever the rules say, until turned off\n"
        L"  lockdown off              back to normal: the rules apply again (*)\n"
        L"\n"
        L"  (*) requires an administrator (elevated) prompt.\n"
        L"  list and events accept --db <file> to read a database directly, without the service.\n"
        L"\n"
        L"Test (without the service; requires administrator; use in a virtual machine):\n"
        L"  test-run [--dry-run] [--timeout <s>] [--yes] [--db <file>]\n"
        L"                            applies block-all + enabled rules in a DYNAMIC session,\n"
        L"                            shows the blocks and removes everything on exit (Ctrl+C).\n"
        L"\n"
        L"Emergency (requires administrator; does not depend on the service):\n"
        L"  panic [--dry-run]         stops the service (startup becomes manual) and removes\n"
        L"                            ALL firewall filters from WFP: the network comes back.\n"
        L"                            --dry-run only shows what would be done.\n"
        L"\n"
        L"  version                   program and library versions\n"
        L"  help                      this help\n");
}

}  // namespace

int wmain(int argc, wchar_t* argv[]) {
    fw::InitConsoleUtf8();
    SetUnhandledExceptionFilter(OnCrash);

    if (argc < 2) {
        PrintUsage();
        return 1;
    }

    const std::wstring_view cmd = argv[1];
    if (cmd == L"version" || cmd == L"--version") {
        std::wprintf(L"%s %s (%s)\n", fw::kProductName, fw::kProductVersion,
                     fw::DependencyVersions().c_str());
        return 0;
    }
    if (cmd == L"status") {
        return fwcli::Status(argc, argv);
    }
    if (cmd == L"list") {
        return fwcli::List(argc, argv);
    }
    if (cmd == L"enable" || cmd == L"disable") {
        return fwcli::Enable(argc, argv, cmd == L"enable");
    }
    if (cmd == L"allow") {
        return fwcli::Allow(argc, argv);
    }
    if (cmd == L"delete") {
        return fwcli::Delete(argc, argv);
    }
    if (cmd == L"events") {
        return fwcli::Events(argc, argv);
    }
    if (cmd == L"deny" || cmd == L"undeny") {
        return fwcli::Deny(argc, argv, cmd == L"deny");
    }
    if (cmd == L"denied") {
        return fwcli::DeniedList(argc, argv);
    }
    if (cmd == L"lockdown") {
        return fwcli::Lockdown(argc, argv);
    }
    if (cmd == L"panic") {
        return fwcli::Panic(argc, argv);
    }
    if (cmd == L"test-run") {
        return fwcli::TestRun(argc, argv);
    }
    if (cmd == L"help" || cmd == L"--help" || cmd == L"-h") {
        PrintUsage();
        return 0;
    }

    std::fwprintf(stderr, L"atfw: unknown command: %s\n\n", argv[1]);
    PrintUsage();
    return 1;
}
