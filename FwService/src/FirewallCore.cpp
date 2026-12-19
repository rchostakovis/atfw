#include "FirewallCore.h"

#include "Log.h"

#include "fwcommon/DefaultRules.h"
#include "fwcommon/Guids.h"
#include "fwcommon/RuleText.h"
#include "fwcommon/Text.h"
#include "fwcommon/Version.h"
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
        throw RequestError("invalid", "campo \"id\" (inteiro) obrigatório");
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
    Log(L"banco: {}{}", path, db_->WasCreated() ? L" (criado com as regras padrão)" : L"");
    startedAt_ = NowIso();

    if (!options_.useWfp) {
        Log(L"modo sem WFP: nenhum filtro será criado");
        return;
    }

    // Até a M7: sessão DINÂMICA (SPEC 5.5 / 13.1) — os filtros somem quando o serviço para.
    fw::CheckWfp(L"FwpmEngineOpen0",
                 engine_.Open(fw::WfpEngine::Session::Dynamic, L"atfw FwService"));

    std::unordered_map<std::uint64_t, fw::Layer> blockFilters;
    {
        fw::WfpTransaction txn(engine_.Get());
        fw::AddProviderAndSublayer(engine_.Get());
        for (const fw::FilterSpec& spec : fw::BuildBlockAllFilters()) {
            const std::uint64_t id = fw::AddFilter(engine_.Get(), spec);
            blockIds_.push_back(id);
            blockFilters.emplace(id, spec.layer);
        }
        txn.Commit();
    }
    Log(L"nega-tudo ativo: filtros {} a {}", blockIds_.front(), blockIds_.back());

    ApplyLocked();

    collection_ = std::make_unique<fw::NetEventCollection>(engine_.Get());
    if (collection_->Changed()) {
        Log(L"coleta de eventos de rede da WFP ligada");
    }
    monitor_.Start(engine_.Get(), std::move(blockFilters),
                   [this](const fw::BlockEvent& e) { OnBlock(e); });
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
        Log(L"sessão WFP fechada: filtros removidos");
    }
    blockIds_.clear();
    applied_ = {};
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
            next.warnings.push_back(std::format(L"regra {} \"{}\" inválida, ignorada: {}", rule.id,
                                                rule.name, fw::FromUtf8(e.what())));
        }
    }

    if (engine_.IsOpen()) {
        fw::WfpTransaction txn(engine_.Get());
        for (std::uint64_t id : applied_.permitIds) {
            fw::CheckWfp(L"FwpmFilterDeleteById0", FwpmFilterDeleteById0(engine_.Get(), id));
        }
        for (const fw::FilterSpec& spec : specs) {
            next.permitIds.push_back(fw::AddFilter(engine_.Get(), spec));
        }
        txn.Commit();
    }

    applied_ = std::move(next);
    Log(L"regras aplicadas: {} ativas, {} filtros PERMIT", applied_.activeRules,
        engine_.IsOpen() ? applied_.permitIds.size() : 0);
    for (const auto& w : applied_.warnings) {
        Log(L"aviso: {}", w);
    }
}

void FirewallCore::OnBlock(const fw::BlockEvent& event) {
    fw::BlockEvent stored = event;
    {
        std::lock_guard lock(mutex_);
        if (!db_) {
            return;
        }
        try {
            stored.id = db_->InsertEvent(event);
        } catch (const fw::DatabaseError& e) {
            Log(L"falha ao gravar bloqueio: {}", fw::FromUtf8(e.what()));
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
                           "alterações exigem administrador com prompt elevado (UAC)");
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
        if (cmd == "detectPrograms") {
            return DetectPrograms();
        }
    } catch (const fw::DatabaseError& e) {
        Log(L"erro de banco em {}: {}", fw::FromUtf8(cmd), fw::FromUtf8(e.what()));
        throw RequestError("internal", std::string("erro no banco: ") + e.what());
    } catch (const fw::WfpError& e) {
        Log(L"erro da WFP em {}: {}", fw::FromUtf8(cmd), e.Describe());
        throw RequestError("internal", U8(e.Describe()));
    } catch (const std::invalid_argument& e) {
        throw RequestError("invalid", e.what());
    }
    throw RequestError("invalid", "comando desconhecido: " + cmd);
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
        {"session", "dynamic"},
        {"rulesTotal", all.size()},
        {"rulesEnabled", enabled},
        {"blockFilters", blockIds_.size()},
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
        throw RequestError("not_found", std::format("regra {} não existe", id));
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
            Log(L"falha ao desfazer alteração no banco: {}", fw::FromUtf8(e.what()));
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
        throw RequestError("invalid", "campo \"enabled\" (booleano) obrigatório");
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
    Log(L"regra {} \"{}\" {}", id, before.name, enabled ? L"ativada" : L"desativada");
    return {{"rule", fw::ToJson(RequireRule(id))}, {"warnings", Strings(warnings)}};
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
    Log(L"regra {} \"{}\" criada", id, rule.name);
    return {{"rule", fw::ToJson(RequireRule(id))}, {"warnings", Strings(warnings)}};
}

fw::Json FirewallCore::UpdateRule(const fw::Json& args) {
    fw::Rule rule = fw::RuleFromJson(args.value("rule", fw::Json::object()));
    if (rule.id <= 0) {
        throw RequestError("invalid", "a regra precisa de \"id\"");
    }

    std::lock_guard lock(mutex_);
    const fw::Rule before = RequireRule(rule.id);
    const std::vector<std::wstring> warnings = Validate(rule);
    ChangeAndApply([&] { db_->UpdateRule(rule); }, [&] { db_->UpdateRule(before); });
    Log(L"regra {} \"{}\" alterada", rule.id, rule.name);
    return {{"rule", fw::ToJson(RequireRule(rule.id))}, {"warnings", Strings(warnings)}};
}

fw::Json FirewallCore::DeleteRule(const fw::Json& args) {
    const std::int64_t id = RequireId(args);
    std::lock_guard lock(mutex_);
    const fw::Rule before = RequireRule(id);
    if (before.builtin) {
        throw RequestError("invalid",
                           U8(std::format(L"a regra \"{}\" vem com o produto: só pode ser "
                                          L"desativada, não excluída",
                                          before.name)));
    }
    ChangeAndApply([&] { db_->DeleteRule(id); }, [&] { db_->InsertRule(before); });
    Log(L"regra {} \"{}\" excluída", id, before.name);
    return {{"deleted", id}};
}

fw::Json FirewallCore::ListEvents(const fw::Json& args) {
    const std::int64_t last = args.value("last", std::int64_t{50});
    const std::int64_t afterId = args.value("afterId", std::int64_t{-1});
    if (last < 0 || last > 100000) {
        throw RequestError("invalid", "\"last\" deve estar entre 0 e 100000");
    }
    std::lock_guard lock(mutex_);
    const auto events = afterId >= 0 ? db_->LoadEventsAfter(afterId, static_cast<int>(last))
                                     : db_->LoadRecentEvents(static_cast<int>(last));
    fw::Json out = fw::Json::array();
    for (const auto& e : events) {
        out.push_back(fw::ToJson(e));
    }
    return out;
}

fw::Json FirewallCore::DetectPrograms() {
    // A varredura do disco e do registro fica fora do mutex.
    const std::vector<std::wstring> profiles = fw::UserProfileDirs();
    std::vector<std::pair<fw::ProgramGroup, std::vector<std::wstring>>> found;
    fw::Json foundJson = fw::Json::object();
    for (fw::ProgramGroup group : fw::kProgramGroups) {
        auto paths = fw::DetectInstalledPrograms(group, profiles);
        foundJson[fw::ProgramGroupKey(group)] = Strings(paths);
        found.emplace_back(group, std::move(paths));
    }
    const auto detected = [&](fw::ProgramGroup g) {
        for (const auto& [group, paths] : found) {
            if (group == g) return paths;
        }
        return std::vector<std::wstring>{};
    };

    std::lock_guard lock(mutex_);
    const std::vector<fw::Rule> before = db_->LoadRules(false);
    std::vector<fw::Rule> after = before;
    const auto changes = fw::ApplyDetectedPrograms(
        after, detected, [](const std::wstring& path) { return fw::FileExists(path); });

    std::vector<std::wstring> warnings;
    std::vector<const fw::Rule*> changed;
    for (const auto& c : changes) {
        if (!c.Changed()) {
            continue;
        }
        for (const fw::Rule& r : after) {
            if (r.id == c.ruleId) changed.push_back(&r);
        }
        for (const std::wstring& path : c.added) {
            if (fw::IsUnderProfile(path, profiles)) {
                warnings.push_back(std::format(
                    L"regra \"{}\": {} fica numa pasta gravável pelo usuário; outro programa "
                    L"pode substituí-lo e herdar a permissão",
                    c.name, path));
            }
        }
    }

    if (!changed.empty()) {
        ChangeAndApply(
            [&] {
                for (const fw::Rule* r : changed) db_->UpdateRule(*r);
            },
            [&] {
                for (const fw::Rule* r : changed) {
                    for (const fw::Rule& old : before) {
                        if (old.id == r->id) db_->UpdateRule(old);
                    }
                }
            });
    }

    fw::Json rulesJson = fw::Json::array();
    for (const auto& c : changes) {
        fw::Json rule;
        for (const fw::Rule& r : after) {
            if (r.id == c.ruleId) rule = fw::ToJson(r);
        }
        rulesJson.push_back({{"group", fw::ProgramGroupKey(c.group)},
                             {"added", Strings(c.added)},
                             {"removed", Strings(c.removed)},
                             {"rule", rule}});
        if (c.Changed()) {
            Log(L"detecção: regra {} \"{}\": +{} -{} programas", c.ruleId, c.name, c.added.size(),
                c.removed.size());
        }
    }
    for (const auto& w : warnings) {
        Log(L"aviso: {}", w);
    }
    Log(L"detecção de programas: {} perfis de usuário, {} regras alteradas", profiles.size(),
        changed.size());
    return {{"profiles", Strings(profiles)},
            {"found", foundJson},
            {"rules", rulesJson},
            {"warnings", Strings(warnings)}};
}

}  // namespace fwsvc
