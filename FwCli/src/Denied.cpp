// Lista de programas negados ("Não liberar", SPEC 10): fw deny / undeny / denied.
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
        std::fwprintf(stderr, L"Uso: fw %s <caminho do programa>\n", deny ? L"deny" : L"undeny");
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
                         ? L"Programa negado: %s\nContinua bloqueado e não gera mais aviso.\n"
                         : L"Já estava na lista de negados: %s\n",
                     path.c_str());
    } else {
        std::wprintf(result->value("removed", false)
                         ? L"Retirado da lista de negados: %s\nO próximo bloqueio volta a gerar "
                           L"aviso (para liberar, crie uma regra: fw allow).\n"
                         : L"Não estava na lista de negados: %s\n",
                     path.c_str());
    }
    return 0;
}

int DeniedList(int argc, wchar_t* argv[]) {
    if (argc != 2) {
        std::fwprintf(stderr, L"fw: opção desconhecida para denied: %s\n", argv[2]);
        return 1;
    }
    fw::PipeClient client;
    const auto result = CallService(client, "listDenied");
    if (!result) {
        return LastServiceExitCode();
    }
    if (result->empty()) {
        std::wprintf(L"Nenhum programa negado.\n");
        return 0;
    }
    std::wprintf(L"Programas negados (bloqueados, sem aviso):\n");
    for (const auto& j : *result) {
        const fw::DeniedProgram d = fw::DeniedFromJson(j);
        std::wprintf(L"  %s\n", d.path.c_str());
        std::wprintf(L"      negado em %s; ", fw::LocalTimeText(d.deniedAt).c_str());
        if (d.lastBlockedAt.empty()) {
            std::wprintf(L"nenhum bloqueio registrado\n");
        } else {
            std::wprintf(L"%lld bloqueio(s) desde então, último em %s\n",
                         static_cast<long long>(d.blockedSince),
                         fw::LocalTimeText(d.lastBlockedAt).c_str());
        }
    }
    return 0;
}

}  // namespace fwcli
