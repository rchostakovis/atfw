// fw — linha de comando do firewall (SPEC seção 9).

#include "Commands.h"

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
        L"  list [--all]\n"
        L"              lista as regras ativas (ou todas)\n"
        L"  events [--last N] [--follow]\n"
        L"              mostra os últimos N bloqueios (padrão 50); --follow acompanha os novos\n"
        L"  test-run [--dry-run] [--timeout <s>] [--yes]\n"
        L"              aplica nega-tudo + regras ativas numa sessão DINÂMICA e mantém\n"
        L"              até Ctrl+C (ou o timeout); ao sair, todos os filtros são removidos.\n"
        L"              mostra e grava os bloqueios enquanto está ativo.\n"
        L"              --dry-run só lista os filtros, sem tocar na WFP.\n"
        L"              Exige administrador. Use em máquina virtual.\n"
        L"\n"
        L"  Opção comum: --db <arquivo> usa outro banco (padrão: %%ProgramData%%\\Firewall\\firewall.db,\n"
        L"              que exige administrador).\n"
        L"\n"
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
    if (cmd == L"list") {
        return fwcli::List(argc, argv);
    }
    if (cmd == L"events") {
        return fwcli::Events(argc, argv);
    }
    if (cmd == L"test-run") {
        return fwcli::TestRun(argc, argv);
    }
    if (cmd == L"help" || cmd == L"--help" || cmd == L"-h") {
        PrintUsage();
        return 0;
    }

    std::fwprintf(stderr, L"fw: comando desconhecido: %s\n\n", argv[1]);
    PrintUsage();
    return 1;
}
