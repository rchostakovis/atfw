#include "FirewallCore.h"

#include "Log.h"

#include "fwcommon/Guids.h"
#include "fwcommon/RuleText.h"
#include "fwcommon/Text.h"
#include "fwcommon/Version.h"
#include "fwcommon/WfpCleanup.h"
#include "fwcommon/WfpError.h"
#include "fwcommon/WfpFilters.h"

#include <fwpmu.h>

#include <chrono>
#include <condition_variable>
#include <format>
#include <unordered_map>
#include <unordered_set>

namespace fwsvc {

namespace {

std::string U8(const std::wstring& s) { return fw::ToUtf8(s); }

std::int64_t RequireId(const fw::Json& args) {
    const auto it = args.find("id");
    if (it == args.end() || !it->is_number_integer()) {
        throw RequestError("invalid", "field \"id\" (integer) is required");
    }
    return it->get<std::int64_t>();
}

fw::Json Strings(const std::vector<std::wstring>& items) {
    fw::Json out = fw::Json::array();
    for (const auto& s : items) {
        out.push_back(U8(s));
    }
    return out;
}

std::vector<fw::Warning> AllWarnings(const std::vector<fw::Warning>& a,
                                     const std::vector<fw::Warning>& b) {
    std::vector<fw::Warning> out = b;  // liberações retiradas primeiro: são as mais graves
    out.insert(out.end(), a.begin(), a.end());
    return out;
}

// "warnings": textos em inglês (atfw.exe); "warningItems": código + parâmetros (AtfwUI traduz).
void PutWarnings(fw::Json& out, const std::vector<fw::Warning>& warnings) {
    fw::Json texts = fw::Json::array();
    fw::Json items = fw::Json::array();
    for (const fw::Warning& w : warnings) {
        texts.push_back(U8(w.text));
        fw::Json args = fw::Json::object();
        for (const auto& [name, value] : w.args) {
            args[name] = U8(value);
        }
        items.push_back({{"code", w.code}, {"args", args}, {"text", U8(w.text)}});
    }
    out["warnings"] = std::move(texts);
    out["warningItems"] = std::move(items);
}

std::wstring NowIso() {
    SYSTEMTIME st{};
    GetSystemTime(&st);
    return std::format(L"{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z", st.wYear, st.wMonth, st.wDay,
                       st.wHour, st.wMinute, st.wSecond);
}

constexpr wchar_t kLockdownSetting[] = L"lockdown";

}  // namespace

const char* ToText(Mode mode) {
    return mode == Mode::Lockdown ? "lockdown" : mode == Mode::AllowAll ? "allowAll" : "normal";
}

FirewallCore::FirewallCore(Options options) : options_(std::move(options)) {}

FirewallCore::~FirewallCore() { Stop(); }

void FirewallCore::Start() {
    std::lock_guard lock(mutex_);
    const std::wstring path = options_.dbPath.empty() ? fw::DefaultDatabasePath() : options_.dbPath;
    db_.emplace(fw::Database::Open(path));
    Log(L"database: {}{}", path, db_->WasCreated() ? L" (created with the default rules)" : L"");
    startedAt_ = NowIso();
    denied_.clear();
    for (const fw::DeniedProgram& d : db_->LoadDeniedPrograms()) {
        denied_.insert(d.path);
    }
    mode_ = db_->GetSetting(kLockdownSetting) == L"1" ? Mode::Lockdown : Mode::Normal;
    if (mode_ == Mode::Lockdown) {
        Log(L"lockdown is on: everything is blocked, whatever the rules say");
    }
    programWarnings_.clear();
    files_.clear();
    CheckProgramsLocked();  // M8: antes de qualquer filtro, só executáveis que não mudaram
    if (options_.watchFiles) {
        watcher_ = std::jthread([this](std::stop_token stop) { WatchFiles(stop); });
    }

    if (!options_.useWfp) {
        Log(L"no-WFP mode: no filters will be created");
        return;
    }

    // M7b: sessão estática e filtros PERSISTENTES (SPEC 5.5). Parar o serviço não remove os
    // filtros; desligar o firewall é `atfw panic` ou `AtfwService.exe uninstall`.
    fw::CheckWfp(L"FwpmEngineOpen0",
                 engine_.Open(fw::WfpEngine::Session::Static, L"atfw AtfwService"));
    // Permissões numa sessão dinâmica: só valem com o serviço rodando (M8: sem o serviço ninguém
    // confere o hash dos executáveis, então nada é liberado).
    fw::CheckWfp(L"FwpmEngineOpen0",
                 permitEngine_.Open(fw::WfpEngine::Session::Dynamic, L"atfw AtfwService permits"));

    ApplyLocked();  // reconciliação: o banco manda

    collection_ = std::make_unique<fw::NetEventCollection>(engine_.Get());
    if (collection_->Changed()) {
        Log(L"WFP network event collection turned on");
    }
    monitor_.Start(engine_.Get(), blockFilters_, [this](const fw::BlockEvent& e) { OnBlock(e); });
    monitoring_ = true;
}

void FirewallCore::EnsureProviderAndSublayer(const fw::ProviderObjects& found) {
    // Provider ou sublayer que não são persistentes são de uma sessão dinâmica (`atfw test-run`):
    // um filtro persistente não pode depender deles.
    if ((found.provider && !found.providerPersistent) || (found.sublayer && !found.sublayerPersistent)) {
        throw fw::WfpError(L"the firewall provider/sublayer belong to a temporary session "
                           L"(is `atfw test-run` running?)",
                           static_cast<DWORD>(FWP_E_ALREADY_EXISTS));
    }
    if (!found.provider) {
        fw::AddProvider(engine_.Get(), true);
    }
    if (!found.sublayer) {
        fw::AddSublayer(engine_.Get(), true);
    }
}

void FirewallCore::Stop() noexcept {
    // O vigia e o monitor primeiro e sem o mutex: eles usam o mutex.
    if (watcher_.joinable()) {
        watcher_.request_stop();
        watcher_.join();
    }
    monitor_.Stop();
    std::lock_guard lock(mutex_);
    if (collection_) {
        collection_->Restore();
        collection_.reset();
    }
    if (permitEngine_.IsOpen()) {
        permitEngine_.Close();  // a WFP apaga as permissões desta sessão
        Log(L"permit filters removed: nothing is allowed while the service is stopped");
    }
    if (engine_.IsOpen()) {
        engine_.Close();
        Log(L"WFP session closed: the persistent block-all filters stay in effect");
    }
    monitoring_ = false;
    blockFilters_.clear();
    bootFilters_ = 0;
    bootWarning_.reset();
    applied_ = {};
    denied_.clear();
    db_.reset();
}

void FirewallCore::ApplyLocked() {
    CheckProgramsLocked();  // M8: executável que mudou perde a liberação antes dos filtros
    const std::vector<fw::Rule> rules = db_->LoadRules(true);
    Applied next;
    next.activeRules = rules.size();

    std::vector<fw::FilterSpec> specs;
    if (mode_ == Mode::AllowAll) {
        specs = fw::BuildAllowAllFilters();  // sessão dinâmica: o serviço parado volta a bloquear
    }
    for (const fw::Rule& rule : rules) {
        // Bloqueio total: nenhuma permissão, só o tráfego interno da máquina (SPEC 5.8).
        if (mode_ == Mode::Lockdown && !rule.loopbackOnly) {
            continue;
        }
        try {
            for (fw::FilterSpec& spec : fw::BuildRuleFilters(rule, next.warnings)) {
                specs.push_back(std::move(spec));
            }
        } catch (const std::invalid_argument& e) {
            // Uma regra inválida no banco não derruba as demais.
            const std::wstring reason = fw::FromUtf8(e.what());
            next.warnings.push_back(fw::RuleWarning(
                "rule_invalid", rule,
                std::format(L"rule {} \"{}\" is invalid, ignored: {}", rule.id, rule.name, reason),
                {{"reason", reason}}));
        }
    }

    if (engine_.IsOpen()) {
        std::vector<fw::FilterSpec> fixed = fw::BuildBlockAllFilters(fw::Lifetime::Persistent);
        for (fw::FilterSpec& spec : fw::BuildBlockAllFilters(fw::Lifetime::BootTime)) {
            fixed.push_back(std::move(spec));
        }

        std::unordered_map<std::uint64_t, fw::Layer> blockFilters;
        std::vector<size_t> bootToAdd;
        size_t bootKept = 0;
        size_t removed = 0;
        {
            fw::WfpTransaction txn(engine_.Get());
            const fw::ProviderObjects found = fw::FindProviderObjects(engine_.Get());
            EnsureProviderAndSublayer(found);
            const fw::FilterPlan plan = fw::PlanFilters(found.filters, fixed);
            // As permissões atuais (sessão dinâmica) ficam até a troca abaixo; o resto sai
            // (inclusive permissões persistentes de versões antigas).
            const std::unordered_set<std::uint64_t> current(applied_.permitIds.begin(),
                                                            applied_.permitIds.end());
            for (std::uint64_t id : plan.remove) {
                if (current.contains(id)) {
                    continue;
                }
                const DWORD rc = FwpmFilterDeleteById0(engine_.Get(), id);
                if (rc != static_cast<DWORD>(FWP_E_FILTER_NOT_FOUND)) {
                    fw::CheckWfp(L"FwpmFilterDeleteById0", rc);
                }
                ++removed;
            }
            for (const auto& [index, id] : plan.kept) {
                if (fixed[index].lifetime == fw::Lifetime::Persistent) {
                    blockFilters.emplace(id, fixed[index].layer);
                } else {
                    ++bootKept;
                }
            }
            for (size_t index : plan.add) {
                if (fixed[index].lifetime == fw::Lifetime::Persistent) {
                    blockFilters.emplace(fw::AddFilter(engine_.Get(), fixed[index]), fixed[index].layer);
                } else {
                    bootToAdd.push_back(index);
                }
            }
            txn.Commit();
        }
        {
            // Troca atômica das permissões, na sessão dinâmica (SPEC 5.5).
            fw::WfpTransaction txn(permitEngine_.Get());
            for (std::uint64_t id : applied_.permitIds) {
                const DWORD rc = FwpmFilterDeleteById0(permitEngine_.Get(), id);
                if (rc != static_cast<DWORD>(FWP_E_FILTER_NOT_FOUND)) {
                    fw::CheckWfp(L"FwpmFilterDeleteById0", rc);
                }
            }
            for (const fw::FilterSpec& spec : specs) {
                next.permitIds.push_back(fw::AddFilter(permitEngine_.Get(), spec));  // Session
            }
            txn.Commit();
        }
        if (monitoring_ && blockFilters != blockFilters_) {
            // Alguém apagou um nega-tudo com o serviço rodando; ele foi recriado com outro id.
            Log(L"warning: block-all filter recreated; its blocks are logged only after the service restarts");
        }
        if (blockFilters_.empty() || blockFilters != blockFilters_) {
            Log(L"persistent block-all: {} filters{}", blockFilters.size(),
                removed > 0 ? std::format(L" ({} old filters removed)", removed) : L"");
        }
        blockFilters_ = std::move(blockFilters);

        // Boot: transação separada, para uma recusa da WFP não desfazer o resto (SPEC 5.5).
        size_t bootAdded = 0;
        std::optional<fw::Warning> bootWarning;
        if (!bootToAdd.empty()) {
            try {
                fw::WfpTransaction txn(engine_.Get());
                for (size_t index : bootToAdd) {
                    fw::AddFilter(engine_.Get(), fixed[index]);
                }
                txn.Commit();
                bootAdded = bootToAdd.size();
                Log(L"boot-time block-all: {} filters created", bootAdded);
            } catch (const fw::WfpError& e) {
                bootWarning = fw::Warning{
                    "boot_filters_failed",
                    {{"detail", e.Describe()}},
                    L"boot-time filters not created (protection starts when BFE starts): " +
                        e.Describe()};
            }
        }
        bootFilters_ = bootKept + bootAdded;
        bootWarning_ = std::move(bootWarning);  // vai para os avisos (log e status)
        if (bootWarning_) {
            next.warnings.push_back(*bootWarning_);
        }
    }

    applied_ = std::move(next);
    Log(L"rules applied: {} enabled, {} PERMIT filters", applied_.activeRules,
        engine_.IsOpen() ? applied_.permitIds.size() : 0);
    for (const auto& w : applied_.warnings) {
        Log(L"warning: {}", w.text);
    }
}

void FirewallCore::OnBlock(const fw::BlockEvent& event) {
    fw::BlockEvent stored = event;
    {
        std::lock_guard lock(mutex_);
        if (!db_) {
            return;
        }
        stored.denied = IsDeniedLocked(event.appPath);
        try {
            stored.id = db_->InsertEvent(event);
        } catch (const fw::DatabaseError& e) {
            Log(L"failed to record block: {}", fw::FromUtf8(e.what()));
        }
    }
    std::lock_guard lock(sinksMutex_);
    for (auto& [token, sink] : sinks_) {
        sink(stored);
    }
}

int FirewallCore::Subscribe(EventSink sink) {
    std::lock_guard lock(sinksMutex_);
    const int token = nextSink_++;
    sinks_.emplace(token, std::move(sink));
    return token;
}

void FirewallCore::Unsubscribe(int token) {
    std::lock_guard lock(sinksMutex_);
    sinks_.erase(token);
}

fw::Json FirewallCore::Handle(const std::string& cmd, const fw::Json& args, bool elevatedAdmin) {
    if (fw::IsMutatingCommand(cmd) && !elevatedAdmin) {
        throw RequestError("forbidden",
                           "changes require an administrator with an elevated prompt (UAC)",
                           "forbidden");
    }
    try {
        if (cmd == "status") {
            return Status();
        }
        if (cmd == "listRules") {
            return ListRules(args);
        }
        if (cmd == "setRuleEnabled") {
            return SetRuleEnabled(args);
        }
        if (cmd == "addRule") {
            return AddRule(args);
        }
        if (cmd == "updateRule") {
            return UpdateRule(args);
        }
        if (cmd == "deleteRule") {
            return DeleteRule(args);
        }
        if (cmd == "listEvents") {
            return ListEvents(args);
        }
        if (cmd == "clearEvents") {
            return ClearEvents();
        }
        if (cmd == "lockdown") {
            return SetMode(std::nullopt, Mode::Lockdown);
        }
        if (cmd == "endLockdown") {
            return SetMode(Mode::Lockdown, Mode::Normal);
        }
        if (cmd == "allowAll") {
            return SetMode(std::nullopt, Mode::AllowAll);
        }
        if (cmd == "endAllowAll") {
            return SetMode(Mode::AllowAll, Mode::Normal);  // sem administrador: não desfaz o bloqueio total
        }
        if (cmd == "listDenied") {
            return ListDenied();
        }
        if (cmd == "denyProgram") {
            return DenyProgram(args);
        }
        if (cmd == "undenyProgram") {
            return UndenyProgram(args);
        }
    } catch (const fw::DatabaseError& e) {
        Log(L"database error in {}: {}", fw::FromUtf8(cmd), fw::FromUtf8(e.what()));
        throw RequestError("internal", std::string("database error: ") + e.what());
    } catch (const fw::WfpError& e) {
        Log(L"WFP error in {}: {}", fw::FromUtf8(cmd), e.Describe());
        throw RequestError("internal", U8(e.Describe()));
    } catch (const std::invalid_argument& e) {
        throw RequestError("invalid", e.what());
    }
    throw RequestError("invalid", "unknown command: " + cmd);
}

fw::Json FirewallCore::Status() {
    std::lock_guard lock(mutex_);
    const auto all = db_->LoadRules(false);
    size_t enabled = 0;
    for (const auto& r : all) {
        enabled += r.enabled;
    }
    fw::Json out = {
        {"version", U8(fw::kProductVersion)},
        {"startedAt", U8(startedAt_)},
        {"wfp", engine_.IsOpen()},
        {"session", engine_.IsOpen() ? "persistent" : "none"},
        {"rulesTotal", all.size()},
        {"rulesEnabled", enabled},
        {"blockFilters", blockFilters_.size()},
        {"bootFilters", bootFilters_},
        {"permitFilters", applied_.permitIds.size()},
        {"events", db_->CountEvents()},
        {"mode", ToText(mode_)},
    };
    PutWarnings(out, AllWarnings(applied_.warnings, programWarnings_));
    return out;
}

fw::Json FirewallCore::ListRules(const fw::Json& args) {
    const bool all = args.value("all", false);
    std::lock_guard lock(mutex_);
    fw::Json out = fw::Json::array();
    for (const fw::Rule& r : db_->LoadRules(!all)) {
        out.push_back(fw::ToJson(r));
    }
    return out;
}

fw::Rule FirewallCore::RequireRule(std::int64_t id) {
    auto rule = db_->GetRule(id);
    if (!rule) {
        throw RequestError("not_found", std::format("rule {} does not exist", id), "rule_not_found",
                           {{"id", id}});
    }
    return *rule;
}

void FirewallCore::ChangeAndApply(const std::function<void()>& change,
                                  const std::function<void()>& undo) {
    db_->InTransaction(change);
    try {
        ApplyLocked();
    } catch (...) {
        // A transação da WFP foi abortada (filtros anteriores intactos): desfaz o banco.
        try {
            db_->InTransaction(undo);
        } catch (const std::exception& e) {
            Log(L"failed to undo the database change: {}", fw::FromUtf8(e.what()));
        }
        throw;
    }
}

std::vector<fw::Warning> FirewallCore::Validate(const fw::Rule& rule) {
    std::vector<fw::Warning> warnings;
    fw::BuildRuleFilters(rule, warnings);  // lança std::invalid_argument se inconsistente
    return warnings;
}

fw::Json FirewallCore::SetRuleEnabled(const fw::Json& args) {
    const std::int64_t id = RequireId(args);
    const auto it = args.find("enabled");
    if (it == args.end() || !it->is_boolean()) {
        throw RequestError("invalid", "field \"enabled\" (boolean) is required");
    }
    const bool enabled = it->get<bool>();

    std::lock_guard lock(mutex_);
    const fw::Rule before = RequireRule(id);
    std::vector<fw::Warning> warnings;
    if (enabled) {
        warnings = Validate(before);
    }
    // Regra de fábrica ativada por você: o executável atual é o que vale (M8).
    std::vector<std::pair<std::wstring, std::wstring>> hashes;
    if (enabled && before.builtin) {
        for (const fw::Program& p : before.programs) {
            if (p.kind == fw::ProgramKind::Path) {
                hashes.emplace_back(p.path, CurrentHashLocked(p.path).value_or(L""));
            }
        }
    }
    ChangeAndApply(
        [&] {
            db_->SetRuleEnabled(id, enabled);
            for (const auto& [path, hash] : hashes) {
                db_->SetProgramHash(id, path, hash);
            }
        },
        [&] { db_->SetRuleEnabled(id, before.enabled); });
    Log(L"rule {} \"{}\" {}", id, before.name, enabled ? L"enabled" : L"disabled");
    const fw::Rule after = RequireRule(id);
    const auto undenied = enabled ? UndenyRulePrograms(after) : std::vector<std::wstring>{};
    fw::Json out = {{"rule", fw::ToJson(after)}, {"undenied", Strings(undenied)}};
    PutWarnings(out, warnings);
    return out;
}

fw::Json FirewallCore::AddRule(const fw::Json& args) {
    fw::Rule rule = fw::RuleFromJson(args.value("rule", fw::Json::object()));
    rule.id = 0;
    rule.builtin = false;
    rule.builtinKey.clear();
    rule.category = fw::Category::User;

    std::lock_guard lock(mutex_);
    const std::vector<fw::Warning> warnings = Validate(rule);
    HashRulePrograms(rule, nullptr);
    std::int64_t id = 0;
    ChangeAndApply([&] { id = db_->InsertRule(rule); }, [&] { db_->DeleteRule(id); });
    Log(L"rule {} \"{}\" created", id, rule.name);
    const fw::Rule after = RequireRule(id);
    fw::Json out = {{"rule", fw::ToJson(after)}, {"undenied", Strings(UndenyRulePrograms(after))}};
    PutWarnings(out, warnings);
    return out;
}

fw::Json FirewallCore::UpdateRule(const fw::Json& args) {
    fw::Rule rule = fw::RuleFromJson(args.value("rule", fw::Json::object()));
    if (rule.id <= 0) {
        throw RequestError("invalid", "the rule needs an \"id\"");
    }

    std::lock_guard lock(mutex_);
    const fw::Rule before = RequireRule(rule.id);
    const std::vector<fw::Warning> warnings = Validate(rule);
    HashRulePrograms(rule, &before);
    ChangeAndApply([&] { db_->UpdateRule(rule); }, [&] { db_->UpdateRule(before); });
    Log(L"rule {} \"{}\" changed", rule.id, rule.name);
    const fw::Rule after = RequireRule(rule.id);
    fw::Json out = {{"rule", fw::ToJson(after)}, {"undenied", Strings(UndenyRulePrograms(after))}};
    PutWarnings(out, warnings);
    return out;
}

fw::Json FirewallCore::DeleteRule(const fw::Json& args) {
    const std::int64_t id = RequireId(args);
    std::lock_guard lock(mutex_);
    const fw::Rule before = RequireRule(id);
    if (before.builtin) {
        throw RequestError("invalid",
                           U8(std::format(L"rule \"{}\" ships with the product: it can only be "
                                          L"disabled, not deleted",
                                          before.name)),
                           "builtin_no_delete",
                           {{"rule", U8(before.name)}, {"ruleKey", U8(before.builtinKey)}});
    }
    ChangeAndApply([&] { db_->DeleteRule(id); }, [&] { db_->InsertRule(before); });
    Log(L"rule {} \"{}\" deleted", id, before.name);
    return {{"deleted", id}};
}

fw::Json FirewallCore::ListEvents(const fw::Json& args) {
    const std::int64_t last = args.value("last", std::int64_t{50});
    const std::int64_t afterId = args.value("afterId", std::int64_t{-1});
    if (last < 0 || last > 100000) {
        throw RequestError("invalid", "\"last\" must be between 0 and 100000");
    }
    std::lock_guard lock(mutex_);
    const auto events = afterId >= 0 ? db_->LoadEventsAfter(afterId, static_cast<int>(last))
                                     : db_->LoadRecentEvents(static_cast<int>(last));
    fw::Json out = fw::Json::array();
    for (fw::BlockEvent e : events) {
        e.denied = IsDeniedLocked(e.appPath);
        out.push_back(fw::ToJson(e));
    }
    return out;
}

// --- M8: hash dos executáveis (SPEC 7.3) -------------------------------------

std::optional<std::wstring> FirewallCore::CurrentHashLocked(const std::wstring& path) {
    const std::wstring key = fw::ProgramKey(path);
    WatchedFile entry{fw::ExpandEnv(path), {}, std::nullopt};
    entry.stamp = fw::ReadFileStamp(entry.expanded);
    if (entry.stamp.exists) {
        const auto old = files_.find(key);
        entry.hash = old != files_.end() && old->second.stamp == entry.stamp && old->second.hash
                         ? old->second.hash
                         : fw::Sha256File(entry.expanded);
    }
    files_[key] = entry;
    return entry.hash;
}

void FirewallCore::HashRulePrograms(fw::Rule& rule, const fw::Rule* before) {
    for (fw::Program& p : rule.programs) {
        p.sha256.clear();  // o cliente não escolhe o hash
        if (p.kind != fw::ProgramKind::Path) {
            continue;
        }
        if (before != nullptr) {
            const std::wstring key = fw::ProgramKey(p.path);
            for (const fw::Program& old : before->programs) {
                if (old.kind == fw::ProgramKind::Path && !old.sha256.empty() &&
                    fw::ProgramKey(old.path) == key) {
                    p.sha256 = old.sha256;  // continua sendo o executável liberado antes
                    break;
                }
            }
            if (!p.sha256.empty()) {
                continue;
            }
        }
        const auto hash = CurrentHashLocked(p.path);
        if (!hash) {
            const std::wstring expanded = fw::ExpandEnv(p.path);
            throw RequestError("invalid",
                               U8(std::format(L"program not found or unreadable: {}", expanded)),
                               "program_unreadable", {{"path", U8(expanded)}});
        }
        p.sha256 = *hash;
    }
}

bool FirewallCore::CheckProgramsLocked() {
    const std::vector<fw::Rule> rules = db_->LoadRules(false);
    const auto previous = std::move(files_);
    files_.clear();
    std::unordered_map<std::wstring, std::optional<std::wstring>> seen;
    const auto current = [&](const std::wstring& path) -> std::optional<std::wstring> {
        const std::wstring key = fw::ProgramKey(path);
        if (const auto it = seen.find(key); it != seen.end()) {
            return it->second;
        }
        if (const auto old = previous.find(key); old != previous.end()) {
            files_.insert(*old);  // reaproveita o hash se a marca não mudou
        }
        return seen[key] = CurrentHashLocked(path);
    };
    const std::vector<fw::ProgramFix> fixes = fw::PlanProgramFixes(rules, current);
    if (fixes.empty()) {
        return false;
    }

    std::unordered_map<std::int64_t, std::wstring> builtinKeys;
    for (const fw::Rule& r : rules) {
        if (!r.builtinKey.empty()) {
            builtinKeys.emplace(r.id, r.builtinKey);
        }
    }

    bool changed = false;
    db_->InTransaction([&] {
        for (const fw::ProgramFix& f : fixes) {
            const std::wstring path = fw::ExpandEnv(f.path);
            std::wstring warning;
            std::string code;
            switch (f.action) {
                case fw::ProgramFix::Action::RecordHash:
                    db_->SetProgramHash(f.ruleId, f.path, f.hash);
                    Log(L"rule {} \"{}\": executable hash recorded: {}", f.ruleId, f.ruleName, path);
                    break;
                case fw::ProgramFix::Action::RemoveProgram:
                    db_->RemoveProgram(f.ruleId, f.path);
                    code = "exe_changed_removed";
                    warning = std::format(L"rule {} \"{}\": executable changed, program removed "
                                          L"from the rule: {}",
                                          f.ruleId, f.ruleName, path);
                    break;
                case fw::ProgramFix::Action::DeleteRule:
                    db_->DeleteRule(f.ruleId);
                    code = "exe_changed_deleted";
                    warning = std::format(L"rule {} \"{}\" deleted: executable changed: {}",
                                          f.ruleId, f.ruleName, path);
                    break;
                case fw::ProgramFix::Action::DisableRule:
                    db_->SetRuleEnabled(f.ruleId, false);
                    code = "exe_changed_disabled";
                    warning = std::format(L"built-in rule {} \"{}\" disabled: executable changed: {}",
                                          f.ruleId, f.ruleName, path);
                    break;
            }
            if (!warning.empty()) {
                changed = true;
                Log(L"{}", warning);
                const std::wstring now = NowIso();
                fw::Warning item{code,
                                 {{"time", now},
                                  {"id", std::to_wstring(f.ruleId)},
                                  {"rule", f.ruleName},
                                  {"path", path}},
                                 std::format(L"{} {}", now, warning)};
                if (const auto key = builtinKeys.find(f.ruleId); key != builtinKeys.end()) {
                    item.args.emplace_back("ruleKey", key->second);
                }
                programWarnings_.push_back(std::move(item));
                if (programWarnings_.size() > 20) {
                    programWarnings_.erase(programWarnings_.begin());
                }
            }
        }
    });
    return changed;
}

bool FirewallCore::FilesChangedLocked() {
    for (const auto& [key, file] : files_) {
        if (fw::ReadFileStamp(file.expanded) != file.stamp) {
            return true;
        }
    }
    return false;
}

void FirewallCore::WatchFiles(std::stop_token stop) {
    std::mutex waitMutex;
    std::condition_variable_any wake;
    std::unique_lock waitLock(waitMutex);
    while (!stop.stop_requested()) {
        wake.wait_for(waitLock, stop, std::chrono::seconds(1), [] { return false; });
        if (stop.stop_requested()) {
            break;
        }
        std::lock_guard lock(mutex_);
        if (!db_ || !FilesChangedLocked()) {
            continue;
        }
        try {
            ApplyLocked();  // confere os hashes e, se algo mudou, refaz os filtros
        } catch (const std::exception& e) {
            Log(L"failed to re-check the allowed executables: {}", fw::FromUtf8(e.what()));
        }
    }
}

void FirewallCore::CheckPrograms() {
    std::lock_guard lock(mutex_);
    ApplyLocked();
}

bool FirewallCore::IsDeniedLocked(const std::wstring& appPath) const {
    return !appPath.empty() && !denied_.empty() && denied_.contains(fw::ProgramKey(appPath));
}

std::vector<std::wstring> FirewallCore::UndenyRulePrograms(const fw::Rule& rule) {
    std::vector<std::wstring> removed;
    if (!rule.enabled || denied_.empty()) {
        return removed;
    }
    for (const fw::Program& p : rule.programs) {
        if (p.kind != fw::ProgramKind::Path) {
            continue;
        }
        const std::wstring key = fw::ProgramKey(p.path);
        if (denied_.contains(key)) {
            db_->UndenyProgram(key);
            denied_.erase(key);
            removed.push_back(key);
            Log(L"program allowed by rule {}: {} removed from the denied list", rule.id, key);
        }
    }
    return removed;
}

static std::wstring RequirePath(const fw::Json& args) {
    const auto it = args.find("path");
    if (it == args.end() || !it->is_string()) {
        throw RequestError("invalid", "field \"path\" (string) is required");
    }
    const std::wstring key = fw::ProgramKey(fw::FromUtf8(it->get<std::string>()));
    if (key.empty() || key.size() > 32767) {
        throw RequestError("invalid", "invalid program path");
    }
    return key;
}

fw::Json FirewallCore::ClearEvents() {
    std::lock_guard lock(mutex_);
    const std::int64_t deleted = db_->ClearEvents();
    Log(L"block log cleared: {} events deleted", deleted);
    return {{"deleted", deleted}};
}

fw::Json FirewallCore::SetMode(std::optional<Mode> from, Mode to) {
    std::lock_guard lock(mutex_);
    const Mode before = mode_;
    const bool change = before != to && (!from || *from == before);
    if (change) {
        const auto save = [&](Mode m) {
            db_->SetSetting(kLockdownSetting, m == Mode::Lockdown ? L"1" : L"0");
        };
        try {
            ChangeAndApply(
                [&] {
                    save(to);
                    mode_ = to;
                },
                [&] { save(before); });
        } catch (...) {
            mode_ = before;
            throw;
        }
        Log(L"{}", to == Mode::Lockdown   ? L"lockdown on: everything is blocked"
                   : to == Mode::AllowAll ? L"allow all on: everything is allowed until it is turned "
                                            L"off or the service stops"
                                          : L"back to normal: the rules apply again");
    }
    return {{"mode", ToText(mode_)}, {"changed", change}};
}

fw::Json FirewallCore::ListDenied() {
    std::lock_guard lock(mutex_);
    fw::Json out = fw::Json::array();
    for (const fw::DeniedProgram& d : db_->LoadDeniedPrograms()) {
        out.push_back(fw::ToJson(d));
    }
    return out;
}

fw::Json FirewallCore::DenyProgram(const fw::Json& args) {
    const std::wstring key = RequirePath(args);
    std::lock_guard lock(mutex_);
    const bool added = db_->DenyProgram(key);
    denied_.insert(key);
    if (added) {
        Log(L"program denied (no more notifications): {}", key);
    }
    return {{"path", U8(key)}, {"added", added}};
}

fw::Json FirewallCore::UndenyProgram(const fw::Json& args) {
    const std::wstring key = RequirePath(args);
    std::lock_guard lock(mutex_);
    const bool removed = db_->UndenyProgram(key);
    denied_.erase(key);
    if (removed) {
        Log(L"program removed from the denied list: {}", key);
    }
    return {{"path", U8(key)}, {"removed", removed}};
}

}  // namespace fwsvc
