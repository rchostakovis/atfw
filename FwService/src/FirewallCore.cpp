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

#include <format>
#include <unordered_map>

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

std::wstring NowIso() {
    SYSTEMTIME st{};
    GetSystemTime(&st);
    return std::format(L"{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z", st.wYear, st.wMonth, st.wDay,
                       st.wHour, st.wMinute, st.wSecond);
}

}  // namespace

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

    if (!options_.useWfp) {
        Log(L"no-WFP mode: no filters will be created");
        return;
    }

    // M7b: sessão estática e filtros PERSISTENTES (SPEC 5.5). Parar o serviço não remove os
    // filtros; desligar o firewall é `fw panic` ou `FwService.exe uninstall`.
    fw::CheckWfp(L"FwpmEngineOpen0",
                 engine_.Open(fw::WfpEngine::Session::Static, L"atfw FwService"));

    ApplyLocked();  // reconciliação: o banco manda

    collection_ = std::make_unique<fw::NetEventCollection>(engine_.Get());
    if (collection_->Changed()) {
        Log(L"WFP network event collection turned on");
    }
    monitor_.Start(engine_.Get(), blockFilters_, [this](const fw::BlockEvent& e) { OnBlock(e); });
    monitoring_ = true;
}

void FirewallCore::EnsureProviderAndSublayer(const fw::ProviderObjects& found) {
    // Provider ou sublayer que não são persistentes são de uma sessão dinâmica (`fw test-run`):
    // um filtro persistente não pode depender deles.
    if ((found.provider && !found.providerPersistent) || (found.sublayer && !found.sublayerPersistent)) {
        throw fw::WfpError(L"the firewall provider/sublayer belong to a temporary session "
                           L"(is `fw test-run` running?)",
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
    // O monitor primeiro e sem o mutex: Stop() espera callbacks, que usam o mutex.
    monitor_.Stop();
    std::lock_guard lock(mutex_);
    if (collection_) {
        collection_->Restore();
        collection_.reset();
    }
    if (engine_.IsOpen()) {
        engine_.Close();
        Log(L"WFP session closed: the persistent filters stay in effect");
    }
    monitoring_ = false;
    blockFilters_.clear();
    bootFilters_ = 0;
    bootWarning_.clear();
    applied_ = {};
    denied_.clear();
    db_.reset();
}

void FirewallCore::ApplyLocked() {
    const std::vector<fw::Rule> rules = db_->LoadRules(true);
    Applied next;
    next.activeRules = rules.size();

    std::vector<fw::FilterSpec> specs;
    for (const fw::Rule& rule : rules) {
        try {
            for (fw::FilterSpec& spec : fw::BuildRuleFilters(rule, next.warnings)) {
                specs.push_back(std::move(spec));
            }
        } catch (const std::invalid_argument& e) {
            // Uma regra inválida no banco não derruba as demais.
            next.warnings.push_back(std::format(L"rule {} \"{}\" is invalid, ignored: {}", rule.id,
                                                rule.name, fw::FromUtf8(e.what())));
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
            for (std::uint64_t id : plan.remove) {
                const DWORD rc = FwpmFilterDeleteById0(engine_.Get(), id);
                if (rc != static_cast<DWORD>(FWP_E_FILTER_NOT_FOUND)) {
                    fw::CheckWfp(L"FwpmFilterDeleteById0", rc);
                }
            }
            removed = plan.remove.size();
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
            for (const fw::FilterSpec& spec : specs) {
                fw::FilterSpec persistent = spec;
                persistent.lifetime = fw::Lifetime::Persistent;
                next.permitIds.push_back(fw::AddFilter(engine_.Get(), persistent));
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
        std::wstring bootWarning;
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
                bootWarning = L"boot-time filters not created (protection starts when BFE starts): " +
                              e.Describe();
            }
        }
        bootFilters_ = bootKept + bootAdded;
        bootWarning_ = std::move(bootWarning);  // vai para os avisos (log e status)
        if (!bootWarning_.empty()) {
            next.warnings.push_back(bootWarning_);
        }
    }

    applied_ = std::move(next);
    Log(L"rules applied: {} enabled, {} PERMIT filters", applied_.activeRules,
        engine_.IsOpen() ? applied_.permitIds.size() : 0);
    for (const auto& w : applied_.warnings) {
        Log(L"warning: {}", w);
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
                           "changes require an administrator with an elevated prompt (UAC)");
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
    return {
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
        {"warnings", Strings(applied_.warnings)},
    };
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
        throw RequestError("not_found", std::format("rule {} does not exist", id));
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

std::vector<std::wstring> FirewallCore::Validate(const fw::Rule& rule) {
    std::vector<std::wstring> warnings;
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
    std::vector<std::wstring> warnings;
    if (enabled) {
        warnings = Validate(before);
    }
    ChangeAndApply([&] { db_->SetRuleEnabled(id, enabled); },
                   [&] { db_->SetRuleEnabled(id, before.enabled); });
    Log(L"rule {} \"{}\" {}", id, before.name, enabled ? L"enabled" : L"disabled");
    const fw::Rule after = RequireRule(id);
    const auto undenied = enabled ? UndenyRulePrograms(after) : std::vector<std::wstring>{};
    return {{"rule", fw::ToJson(after)},
            {"warnings", Strings(warnings)},
            {"undenied", Strings(undenied)}};
}

fw::Json FirewallCore::AddRule(const fw::Json& args) {
    fw::Rule rule = fw::RuleFromJson(args.value("rule", fw::Json::object()));
    rule.id = 0;
    rule.builtin = false;
    rule.builtinKey.clear();
    rule.category = fw::Category::User;

    std::lock_guard lock(mutex_);
    const std::vector<std::wstring> warnings = Validate(rule);
    std::int64_t id = 0;
    ChangeAndApply([&] { id = db_->InsertRule(rule); }, [&] { db_->DeleteRule(id); });
    Log(L"rule {} \"{}\" created", id, rule.name);
    const fw::Rule after = RequireRule(id);
    return {{"rule", fw::ToJson(after)},
            {"warnings", Strings(warnings)},
            {"undenied", Strings(UndenyRulePrograms(after))}};
}

fw::Json FirewallCore::UpdateRule(const fw::Json& args) {
    fw::Rule rule = fw::RuleFromJson(args.value("rule", fw::Json::object()));
    if (rule.id <= 0) {
        throw RequestError("invalid", "the rule needs an \"id\"");
    }

    std::lock_guard lock(mutex_);
    const fw::Rule before = RequireRule(rule.id);
    const std::vector<std::wstring> warnings = Validate(rule);
    ChangeAndApply([&] { db_->UpdateRule(rule); }, [&] { db_->UpdateRule(before); });
    Log(L"rule {} \"{}\" changed", rule.id, rule.name);
    const fw::Rule after = RequireRule(rule.id);
    return {{"rule", fw::ToJson(after)},
            {"warnings", Strings(warnings)},
            {"undenied", Strings(UndenyRulePrograms(after))}};
}

fw::Json FirewallCore::DeleteRule(const fw::Json& args) {
    const std::int64_t id = RequireId(args);
    std::lock_guard lock(mutex_);
    const fw::Rule before = RequireRule(id);
    if (before.builtin) {
        throw RequestError("invalid",
                           U8(std::format(L"rule \"{}\" ships with the product: it can only be "
                                          L"disabled, not deleted",
                                          before.name)));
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
