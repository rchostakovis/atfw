// Lista de programas negados ("Não liberar", SPEC 10): atfw deny / undeny / denied.
// Não exigem administrador: só mudam avisos, não liberam nada.

#include "Commands.h"

#include "fwcommon/Text.h"

#include <windows.h>

#include <cstdio>

namespace fwcli {

namespace {

// Caminho completo se o argumento for um arquivo existente (aceita caminho relativo);
// senão, o texto como foi digitado (o programa pode já ter sido apagado).
std::wstring ProgramArg(const wchar_t* arg) {
    wchar_t full[MAX_PATH] = {};
    if (GetFullPathNameW(arg, MAX_PATH, full, nullptr) != 0 && fw::FileExists(full)) {
        return full;
    }
    return arg;
}

}  // namespace

int Deny(int argc, wchar_t* argv[], bool deny) {
    if (argc != 3) {
        std::fwprintf(stderr, L"Usage: atfw %s <program path>\n", deny ? L"deny" : L"undeny");
        return 1;
    }
    fw::PipeClient client;
    const auto result = CallService(client, deny ? "denyProgram" : "undenyProgram",
                                    {{"path", fw::ToUtf8(ProgramArg(argv[2]))}});
    if (!result) {
        return LastServiceExitCode();
    }
    const std::wstring path = fw::FromUtf8(result->value("path", std::string()));
    if (deny) {
        std::wprintf(result->value("added", false)
                         ? L"Program denied: %s\nIt stays blocked and no longer causes notifications.\n"
                         : L"Already on the denied list: %s\n",
                     path.c_str());
    } else {
        std::wprintf(result->value("removed", false)
                         ? L"Removed from the denied list: %s\nThe next block will cause a "
                           L"notification again (to allow it, create a rule: atfw allow).\n"
                         : L"Not on the denied list: %s\n",
                     path.c_str());
    }
    return 0;
}

int DeniedList(int argc, wchar_t* argv[]) {
    if (argc != 2) {
        std::fwprintf(stderr, L"atfw: unknown option for denied: %s\n", argv[2]);
        return 1;
    }
    fw::PipeClient client;
    const auto result = CallService(client, "listDenied");
    if (!result) {
        return LastServiceExitCode();
    }
    if (result->empty()) {
        std::wprintf(L"No denied programs.\n");
        return 0;
    }
    std::wprintf(L"Denied programs (blocked, no notification):\n");
    for (const auto& j : *result) {
        const fw::DeniedProgram d = fw::DeniedFromJson(j);
        std::wprintf(L"  %s\n", d.path.c_str());
        std::wprintf(L"      denied on %s; ", fw::LocalTimeText(d.deniedAt).c_str());
        if (d.lastBlockedAt.empty()) {
            std::wprintf(L"no blocks logged\n");
        } else {
            std::wprintf(L"%lld block(s) since then, last on %s\n",
                         static_cast<long long>(d.blockedSince),
                         fw::LocalTimeText(d.lastBlockedAt).c_str());
        }
    }
    return 0;
}

}  // namespace fwcli
