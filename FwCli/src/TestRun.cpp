// fw test-run (SPEC 9.2): sessão DINÂMICA com nega-tudo + regras ativas do banco.
// Todos os filtros somem quando o processo termina (Ctrl+C, timeout, fechar a janela ou travar).

#include "Commands.h"

#include "fwcommon/NetEvents.h"
#include "fwcommon/RuleText.h"
#include "fwcommon/Security.h"
#include "fwcommon/Text.h"
#include "fwcommon/WfpEngine.h"
#include "fwcommon/WfpError.h"
#include "fwcommon/WfpFilters.h"

#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fwcli {

namespace {

HANDLE g_stopEvent = nullptr;

BOOL WINAPI OnConsoleCtrl(DWORD type) {
    switch (type) {
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
        case CTRL_CLOSE_EVENT:
            if (g_stopEvent != nullptr) {
                SetEvent(g_stopEvent);
            }
            return TRUE;
        default:
            return FALSE;
    }
}

struct Options {
    bool dryRun = false;
    bool yes = false;
    DWORD timeoutSeconds = 0;  // 0 = sem limite
    std::wstring dbPath;       // vazio = banco padrão
};

bool ParseOptions(int argc, wchar_t* argv[], Options& opt) {
    for (int i = 2; i < argc; ++i) {
        const std::wstring_view arg = argv[i];
        if (arg == L"--dry-run") {
            opt.dryRun = true;
        } else if (arg == L"--yes" || arg == L"-y") {
            opt.yes = true;
        } else if (arg == L"--db" && i + 1 < argc) {
            opt.dbPath = argv[++i];
        } else if (arg == L"--timeout" && i + 1 < argc) {
            wchar_t* end = nullptr;
            const unsigned long v = std::wcstoul(argv[++i], &end, 10);
            if (end == argv[i] || *end != L'\0' || v == 0 || v > 86400) {
                std::fwprintf(stderr, L"fw: --timeout espera segundos entre 1 e 86400\n");
                return false;
            }
            opt.timeoutSeconds = static_cast<DWORD>(v);
        } else {
            std::fwprintf(stderr, L"fw: opção desconhecida para test-run: %s\n", argv[i]);
            return false;
        }
    }
    return true;
}

// Mostra e grava os bloqueios. Bloqueios repetidos (mesma direção, programa, protocolo e
// destino) dentro de kQuietMs aparecem uma vez só; a próxima linha informa quantos foram omitidos.
class BlockLogger {
public:
    explicit BlockLogger(fw::Database& db) : db_(db) {}

    void OnBlock(const fw::BlockEvent& e) {
        std::lock_guard lock(mutex_);
        try {
            db_.InsertEvent(e);
        } catch (const fw::DatabaseError& err) {
            if (!dbErrorShown_) {
                std::fwprintf(stderr, L"fw: falha ao gravar bloqueio: %s\n",
                              fw::FromUtf8(err.what()).c_str());
                dbErrorShown_ = true;
            }
        }
        ++total_;

        const std::wstring key = std::wstring(fw::ToText(e.direction)) + L"|" + e.appPath + L"|" +
                                 std::to_wstring(e.protocol) + L"|" + e.remoteAddress + L"|" +
                                 std::to_wstring(e.direction == fw::Direction::Out ? e.remotePort
                                                                                   : e.localPort);
        const ULONGLONG now = GetTickCount64();
        Seen& seen = seen_[key];
        if (seen.lastShown != 0 && now - seen.lastShown < kQuietMs) {
            ++seen.omitted;
            return;
        }
        std::wstring line = L"BLOQUEIO " + FormatEvent(e);
        if (seen.omitted > 0) {
            line += L"  (+" + std::to_wstring(seen.omitted) + L" repetidos)";
        }
        std::wprintf(L"%s\n", line.c_str());
        std::fflush(stdout);
        seen.lastShown = now;
        seen.omitted = 0;
    }

    unsigned long long Total() {
        std::lock_guard lock(mutex_);
        return total_;
    }

private:
    static constexpr ULONGLONG kQuietMs = 10000;
    struct Seen {
        ULONGLONG lastShown = 0;
        unsigned omitted = 0;
    };

    fw::Database& db_;
    std::mutex mutex_;
    std::map<std::wstring, Seen> seen_;
    unsigned long long total_ = 0;
    bool dbErrorShown_ = false;
};

bool Confirm() {
    std::wprintf(
        L"ATENÇÃO: isto bloqueia TODO o tráfego de rede exceto o que as regras ativas\n"
        L"liberam, até você encerrar com Ctrl+C. Use em máquina virtual.\n"
        L"Conexões remotas para esta máquina (RDP, SSH) serão bloqueadas.\n"
        L"Continuar? [s/N] ");
    std::fflush(stdout);
    wchar_t answer[16] = {};
    if (std::fgetws(answer, 16, stdin) == nullptr) {
        return false;
    }
    return answer[0] == L's' || answer[0] == L'S' || answer[0] == L'y' || answer[0] == L'Y';
}

}  // namespace

int TestRun(int argc, wchar_t* argv[]) {
    Options opt;
    if (!ParseOptions(argc, argv, opt)) {
        return 1;
    }

    auto db = OpenDatabase(opt.dbPath);
    if (!db) {
        return 1;
    }
    std::vector<fw::Rule> rules;
    try {
        rules = db->LoadRules(true);
    } catch (const fw::DatabaseError& e) {
        std::fwprintf(stderr, L"fw: %s\n", fw::FromUtf8(e.what()).c_str());
        return 1;
    }

    // Monta e valida todos os filtros antes de tocar na WFP.
    std::vector<fw::FilterSpec> specs = fw::BuildBlockAllFilters();
    std::vector<std::wstring> warnings;
    for (const fw::Rule& rule : rules) {
        try {
            for (fw::FilterSpec& spec : fw::BuildRuleFilters(rule, warnings)) {
                specs.push_back(std::move(spec));
            }
        } catch (const std::invalid_argument& e) {
            std::fwprintf(stderr, L"fw: regra %lld \"%s\" inválida: %s\n",
                          static_cast<long long>(rule.id), rule.name.c_str(),
                          fw::FromUtf8(e.what()).c_str());
            return 1;
        }
    }
    std::wprintf(L"%zu regras ativas.\n", rules.size());
    for (const std::wstring& w : warnings) {
        std::wprintf(L"aviso: %s\n", w.c_str());
    }
    if (!warnings.empty()) {
        std::wprintf(L"\n");
    }

    if (opt.dryRun) {
        std::wprintf(L"Filtros que seriam criados (%zu):\n", specs.size());
        for (const fw::FilterSpec& spec : specs) {
            std::wprintf(L"  %s\n", fw::Describe(spec).c_str());
        }
        return 0;
    }

    if (!fw::IsProcessElevated()) {
        std::fwprintf(stderr, L"fw: test-run exige um prompt de administrador (elevado).\n");
        return 2;
    }
    if (!opt.yes && !Confirm()) {
        std::wprintf(L"Cancelado.\n");
        return 1;
    }

    g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (g_stopEvent == nullptr) {
        std::fwprintf(stderr, L"fw: CreateEvent falhou (%s)\n",
                      fw::ErrorMessage(GetLastError()).c_str());
        return 1;
    }
    SetConsoleCtrlHandler(OnConsoleCtrl, TRUE);

    int result = 0;
    try {
        fw::WfpEngine engine;
        fw::CheckWfp(L"FwpmEngineOpen0",
                     engine.Open(fw::WfpEngine::Session::Dynamic, L"atfw test-run"));

        std::vector<std::uint64_t> ids;
        {
            fw::WfpTransaction txn(engine.Get());
            fw::AddProviderAndSublayer(engine.Get());
            for (const fw::FilterSpec& spec : specs) {
                ids.push_back(fw::AddFilter(engine.Get(), spec));
            }
            txn.Commit();
        }

        std::wprintf(L"Filtros criados (%zu):\n", ids.size());
        std::unordered_map<std::uint64_t, fw::Layer> blockFilters;
        for (size_t i = 0; i < specs.size(); ++i) {
            std::wprintf(L"  %6llu  %s\n", static_cast<unsigned long long>(ids[i]),
                         fw::Describe(specs[i]).c_str());
            if (specs[i].action == fw::Action::Block) {
                blockFilters.emplace(ids[i], specs[i].layer);
            }
        }

        // Registro de bloqueios (SPEC 5.6).
        fw::NetEventCollection collection(engine.Get());
        if (collection.Changed()) {
            std::wprintf(L"\nColeta de eventos de rede da WFP ligada (será desligada ao sair).\n");
        }
        BlockLogger logger(*db);
        fw::NetEventMonitor monitor;
        monitor.Start(engine.Get(), std::move(blockFilters),
                      [&logger](const fw::BlockEvent& e) { logger.OnBlock(e); });
        if (opt.timeoutSeconds != 0) {
            std::wprintf(L"\nFirewall ATIVO (sessão dinâmica). Encerra em %lu s ou com Ctrl+C.\n",
                         opt.timeoutSeconds);
        } else {
            std::wprintf(L"\nFirewall ATIVO (sessão dinâmica). Ctrl+C para encerrar.\n");
        }
        std::fflush(stdout);

        const DWORD wait = WaitForSingleObject(
            g_stopEvent, opt.timeoutSeconds != 0 ? opt.timeoutSeconds * 1000 : INFINITE);
        std::wprintf(wait == WAIT_TIMEOUT ? L"\nTempo esgotado. " : L"\nEncerrando. ");

        monitor.Stop();
        collection.Restore();
        engine.Close();  // fecha a sessão dinâmica: a WFP remove provider, sublayer e filtros
        std::wprintf(L"Filtros removidos. %llu bloqueios registrados (veja: fw events).\n",
                     logger.Total());
    } catch (const fw::WfpError& e) {
        std::fwprintf(stderr, L"fw: %s\n", e.Describe().c_str());
        if (e.Code() == static_cast<DWORD>(FWP_E_ALREADY_EXISTS)) {
            std::fwprintf(stderr,
                          L"fw: provider/sublayer já existem: o serviço FwService (ou outro "
                          L"`fw test-run`) está rodando. Pare-o antes: sc stop FwService\n");
        }
        result = 1;
    }

    SetConsoleCtrlHandler(OnConsoleCtrl, FALSE);
    CloseHandle(g_stopEvent);
    g_stopEvent = nullptr;
    return result;
}

}  // namespace fwcli
