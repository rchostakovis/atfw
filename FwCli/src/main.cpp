// fw — linha de comando do firewall (SPEC seção 9).
// M0: apenas o esqueleto; os comandos chegam nas etapas M1+.

#include "fwcommon/Console.h"
#include "fwcommon/Version.h"

#include <cstdio>
#include <string_view>

namespace {

void PrintUsage() {
    std::wprintf(
        L"Uso: fw <comando>\n"
        L"\n"
        L"Comandos:\n"
        L"  version     mostra a versão do programa e das bibliotecas\n"
        L"  help        mostra esta ajuda\n");
}

}  // namespace

int wmain(int argc, wchar_t* argv[]) {
    fw::InitConsoleUtf8();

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
    if (cmd == L"help" || cmd == L"--help" || cmd == L"-h") {
        PrintUsage();
        return 0;
    }

    std::fwprintf(stderr, L"fw: comando desconhecido: %s\n\n", argv[1]);
    PrintUsage();
    return 1;
}
