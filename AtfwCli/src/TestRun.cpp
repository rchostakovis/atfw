// atfw test-run (SPEC 9.2): sessão DINÂMICA com nega-tudo + regras ativas do banco.
// Todos os filtros somem quando o processo termina (Ctrl+C, timeout, fechar a janela ou travar).

#include "Commands.h"

#include "fwcommon/NetEvents.h"
#include "fwcommon/ProgramCheck.h"
#include "fwcommon/RuleText.h"
#include "fwcommon/Security.h"
#include "fwcommon/Text.h"
#include "fwcommon/WfpCleanup.h"
#include "fwcommon/WfpEngine.h"
#include "fwcommon/WfpError.h"
#include "fwcommon/WfpFilters.h"

#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <format>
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
                std::fwprintf(stderr, L"atfw: --timeout expects seconds between 1 and 86400\n");
                return false;
            }
            opt.timeoutSeconds = static_cast<DWORD>(v);
        } else {
            std::fwprintf(stderr, L"atfw: unknown option for test-run: %s\n", argv[i]);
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
                std::fwprintf(stderr, L"atfw: failed to record block: %s\n",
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
        std::wstring line = L"BLOCK " + FormatEvent(e);
        if (seen.omitted > 0) {
            line += L"  (+" + std::to_wstring(seen.omitted) + L" repeated)";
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
        L"WARNING: this blocks ALL network traffic except what the enabled rules\n"
        L"allow, until you stop it with Ctrl+C. Use in a virtual machine.\n"
        L"Remote connections to this machine (RDP, SSH) will be blocked.\n"
        L"Continue? [y/N] ");
    std::fflush(stdout);
    wchar_t answer[16] = {};
    if (std::fgetws(answer, 16, stdin) == nullptr) {
        return false;
    }
    return answer[0] == L'y' || answer[0] == L'Y';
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
        std::fwprintf(stderr, L"atfw: %s\n", fw::FromUtf8(e.what()).c_str());
        return 1;
    }

    // Monta e valida todos os filtros antes de tocar na WFP.
    std::vector<fw::FilterSpec> specs = fw::BuildBlockAllFilters();
    std::vector<std::wstring> warnings;
    for (fw::Rule& rule : rules) {
        // M8: executável diferente do liberado não entra (o banco fica como está; quem exclui a
        // regra é o serviço).
        std::erase_if(rule.programs, [&](const fw::Program& p) {
            if (p.kind != fw::ProgramKind::Path || p.sha256.empty()) {
                return false;
            }
            const std::wstring path = fw::ExpandEnv(p.path);
            if (fw::Sha256File(path) == p.sha256) {
                return false;
            }
            warnings.push_back(std::format(L"rule \"{}\": executable changed, ignored: {}",
                                           rule.name, path));
            return true;
        });
        try {
            for (fw::FilterSpec& spec : fw::BuildRuleFilters(rule, warnings)) {
                specs.push_back(std::move(spec));
            }
        } catch (const std::invalid_argument& e) {
            std::fwprintf(stderr, L"atfw: rule %lld \"%s\" is invalid: %s\n",
                          static_cast<long long>(rule.id), rule.name.c_str(),
                          fw::FromUtf8(e.what()).c_str());
            return 1;
        }
    }
    std::wprintf(L"%zu enabled rules.\n", rules.size());
    for (const std::wstring& w : warnings) {
        std::wprintf(L"warning: %s\n", w.c_str());
    }
    if (!warnings.empty()) {
        std::wprintf(L"\n");
    }

    if (opt.dryRun) {
        std::wprintf(L"Filters that would be created (%zu):\n", specs.size());
        for (const fw::FilterSpec& spec : specs) {
            std::wprintf(L"  %s\n", fw::Describe(spec).c_str());
        }
        return 0;
    }

    if (!fw::IsProcessElevated()) {
        std::fwprintf(stderr, L"atfw: test-run requires an administrator (elevated) prompt.\n");
        return 2;
    }
    // Com o firewall instalado (M7b), os filtros persistentes do serviço já estão valendo (mesmo
    // com ele parado): o test-run não se mistura com eles.
    try {
        fw::WfpEngine probe;
        fw::CheckWfp(L"FwpmEngineOpen0", probe.Open(fw::WfpEngine::Session::Dynamic, L"atfw test-run"));
        const fw::ProviderObjects found = fw::FindProviderObjects(probe.Get());
        if (found.providerPersistent || found.sublayerPersistent) {
            std::fwprintf(stderr,
                          L"atfw: the persistent firewall filters are installed (they apply even "
                          L"with the service stopped).\n"
                          L"atfw: to use test-run, remove them first with: atfw panic\n");
            return 1;
        }
    } catch (const fw::WfpError& e) {
        std::fwprintf(stderr, L"atfw: %s\n", e.Describe().c_str());
        return 1;
    }

    if (!opt.yes && !Confirm()) {
        std::wprintf(L"Cancelled.\n");
        return 1;
    }

    g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (g_stopEvent == nullptr) {
        std::fwprintf(stderr, L"atfw: CreateEvent failed (%s)\n",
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

        std::wprintf(L"Filters created (%zu):\n", ids.size());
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
            std::wprintf(L"\nWFP network event collection turned on (it is turned off on exit).\n");
        }
        BlockLogger logger(*db);
        fw::NetEventMonitor monitor;
        monitor.Start(engine.Get(), std::move(blockFilters),
                      [&logger](const fw::BlockEvent& e) { logger.OnBlock(e); });
        if (opt.timeoutSeconds != 0) {
            std::wprintf(L"\nFirewall ACTIVE (dynamic session). Ends in %lu s or with Ctrl+C.\n",
                         opt.timeoutSeconds);
        } else {
            std::wprintf(L"\nFirewall ACTIVE (dynamic session). Press Ctrl+C to stop.\n");
        }
        std::fflush(stdout);

        const DWORD wait = WaitForSingleObject(
            g_stopEvent, opt.timeoutSeconds != 0 ? opt.timeoutSeconds * 1000 : INFINITE);
        std::wprintf(wait == WAIT_TIMEOUT ? L"\nTime is up. " : L"\nStopping. ");

        monitor.Stop();
        collection.Restore();
        engine.Close();  // fecha a sessão dinâmica: a WFP remove provider, sublayer e filtros
        std::wprintf(L"Filters removed. %llu blocks logged (see: atfw events).\n",
                     logger.Total());
    } catch (const fw::WfpError& e) {
        std::fwprintf(stderr, L"atfw: %s\n", e.Describe().c_str());
        if (e.Code() == static_cast<DWORD>(FWP_E_ALREADY_EXISTS)) {
            std::fwprintf(stderr,
                          L"atfw: provider/sublayer already exist: another `atfw test-run` is "
                          L"running (or the firewall was just installed; see: atfw status)\n");
        }
        result = 1;
    }

    SetConsoleCtrlHandler(OnConsoleCtrl, FALSE);
    CloseHandle(g_stopEvent);
    g_stopEvent = nullptr;
    return result;
}

}  // namespace fwcli
