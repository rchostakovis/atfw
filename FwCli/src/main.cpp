// fw — linha de comando do firewall (SPEC seção 9).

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
                  L"\nfw: FALHA INTERNA 0x%08lX no endereço %s+0x%llX (fw.exe base %p).\n"
                  L"fw: o processo vai terminar; os filtros da sessão dinâmica são removidos.\n",
                  record->ExceptionCode, name,
                  static_cast<unsigned long long>(address - (moduleBase ? moduleBase : base)),
                  reinterpret_cast<void*>(base));
    std::fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}

void PrintUsage() {
    std::wprintf(
        L"Uso: fw <comando>\n"
        L"\n"
        L"Comandos (falam com o serviço FwService):\n"
        L"  status                    estado do serviço, regras ativas e filtros\n"
        L"  list [--all]              lista as regras ativas (ou todas)\n"
        L"  enable <id|nome>          ativa uma regra            (*)\n"
        L"  disable <id|nome>         desativa uma regra         (*)\n"
        L"  allow <programa> <protocolo> <portas> [--in] [--remote <ips>] [--name <nome>]\n"
        L"                            cria e ativa uma regra     (*)\n"
        L"                            programa: caminho do .exe, svc:<serviço>, system ou any\n"
        L"  delete <id|nome>          exclui uma regra criada pelo usuário (*)\n"
        L"  events [--last N] [--follow]\n"
        L"                            últimos N bloqueios (padrão 50); --follow acompanha\n"
        L"  deny <programa>           \"Não liberar\": continua bloqueado e sem aviso\n"
        L"  undeny <programa>         tira da lista de negados (volta a avisar)\n"
        L"  denied                    lista os programas negados\n"
        L"\n"
        L"  (*) exige um prompt de administrador (elevado).\n"
        L"  list e events aceitam --db <arquivo> para ler um banco diretamente, sem o serviço.\n"
        L"\n"
        L"Teste (sem o serviço; exige administrador; use em máquina virtual):\n"
        L"  test-run [--dry-run] [--timeout <s>] [--yes] [--db <arquivo>]\n"
        L"                            aplica nega-tudo + regras ativas numa sessão DINÂMICA,\n"
        L"                            mostra os bloqueios e remove tudo ao sair (Ctrl+C).\n"
        L"\n"
        L"Emergência (exige administrador; não depende do serviço):\n"
        L"  panic [--dry-run]         para o serviço (inicialização passa a manual) e remove\n"
        L"                            TODOS os filtros do firewall da WFP: a rede volta.\n"
        L"                            --dry-run só mostra o que seria feito.\n"
        L"\n"
        L"  version                   versão do programa e das bibliotecas\n"
        L"  help                      esta ajuda\n");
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

    std::fwprintf(stderr, L"fw: comando desconhecido: %s\n\n", argv[1]);
    PrintUsage();
    return 1;
}
