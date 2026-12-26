#include "fwcommon/Database.h"

#include "fwcommon/DefaultRules.h"
#include "fwcommon/RuleText.h"
#include "fwcommon/Text.h"

#include <windows.h>

#include <sddl.h>
#include <shlobj.h>
#include <sqlite3.h>

#include <algorithm>
#include <format>
#include <utility>

#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "Ole32.lib")

namespace fw {

namespace {

// --- Schema ---------------------------------------------------------------

constexpr const char* kSchemaV1 = R"sql(
CREATE TABLE settings (
    key   TEXT PRIMARY KEY,
    value TEXT NOT NULL
);

CREATE TABLE rules (
    id               INTEGER PRIMARY KEY AUTOINCREMENT,
    builtin_key      TEXT UNIQUE,
    name             TEXT NOT NULL,
    description      TEXT NOT NULL DEFAULT '',
    category         TEXT NOT NULL CHECK (category IN ('system','default','catalog','user')),
    direction        TEXT NOT NULL CHECK (direction IN ('out','in','both')),
    protocol         TEXT NOT NULL CHECK (protocol IN ('any','tcp','udp','tcp_udp','icmp','icmpv6')),
    remote_ports     TEXT NOT NULL DEFAULT '',
    local_ports      TEXT NOT NULL DEFAULT '',
    remote_addresses TEXT NOT NULL DEFAULT '',
    icmp_types       TEXT NOT NULL DEFAULT '',
    loopback_only    INTEGER NOT NULL DEFAULT 0,
    enabled          INTEGER NOT NULL DEFAULT 0,
    builtin          INTEGER NOT NULL DEFAULT 0,
    created_at       TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ','now')),
    updated_at       TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ','now'))
);

CREATE TABLE rule_programs (
    id           INTEGER PRIMARY KEY AUTOINCREMENT,
    rule_id      INTEGER NOT NULL REFERENCES rules(id) ON DELETE CASCADE,
    kind         TEXT NOT NULL CHECK (kind IN ('any','path','service','system')),
    path         TEXT NOT NULL DEFAULT '',
    service_name TEXT NOT NULL DEFAULT '',
    signer       TEXT NOT NULL DEFAULT ''
);
CREATE INDEX rule_programs_rule ON rule_programs(rule_id);

CREATE TABLE events (
    id             INTEGER PRIMARY KEY AUTOINCREMENT,
    time           TEXT NOT NULL,
    direction      TEXT NOT NULL,
    app_path       TEXT NOT NULL DEFAULT '',
    protocol       INTEGER NOT NULL,
    local_address  TEXT NOT NULL DEFAULT '',
    local_port     INTEGER NOT NULL DEFAULT 0,
    remote_address TEXT NOT NULL DEFAULT '',
    remote_port    INTEGER NOT NULL DEFAULT 0,
    layer          TEXT NOT NULL DEFAULT '',
    filter_id      INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX events_time ON events(time);
)sql";

// v2 (M6a): programas que receberam "Não liberar" (SPEC 10).
constexpr const char* kSchemaV2 = R"sql(
CREATE TABLE denied_programs (
    path      TEXT PRIMARY KEY,
    denied_at TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ','now'))
);
CREATE INDEX events_app ON events(app_path COLLATE NOCASE);
)sql";

// v3 (M8): o assinante (nunca usado) dá lugar ao hash do executável (SPEC 7.3).
constexpr const char* kSchemaV3 = R"sql(
ALTER TABLE rule_programs RENAME COLUMN signer TO sha256;
)sql";

// DHCP limitado à sua família de IP (o endereço remoto "qualquer" de uma família só faz o
// gerador pular as camadas da outra). Não mexe se o usuário já pôs endereços na regra.
constexpr const char* kSchemaV4 = R"sql(
UPDATE rules SET remote_addresses = '0.0.0.0/0'
 WHERE builtin_key IN ('dhcp-out', 'dhcp-in') AND remote_addresses = '';
UPDATE rules SET remote_addresses = '::/0'
 WHERE builtin_key = 'dhcpv6' AND remote_addresses = '';
)sql";

// --- Helpers --------------------------------------------------------------

std::string Utf8(const std::wstring& s) { return ToUtf8(s); }

[[noreturn]] void Fail(sqlite3* db, const char* what) {
    throw DatabaseError(std::format("{}: {}", what, db ? sqlite3_errmsg(db) : "no connection"));
}

class Statement {
public:
    Statement(sqlite3* db, const char* sql) : db_(db) {
        if (sqlite3_prepare_v2(db, sql, -1, &stmt_, nullptr) != SQLITE_OK) {
            Fail(db, "sqlite3_prepare_v2");
        }
    }
    ~Statement() { sqlite3_finalize(stmt_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    Statement& Bind(int index, const std::wstring& value) {
        const std::string utf8 = Utf8(value);
        Check(sqlite3_bind_text(stmt_, index, utf8.c_str(), static_cast<int>(utf8.size()),
                                SQLITE_TRANSIENT));
        return *this;
    }
    Statement& Bind(int index, std::int64_t value) {
        Check(sqlite3_bind_int64(stmt_, index, value));
        return *this;
    }
    void Reset() {
        sqlite3_reset(stmt_);
        sqlite3_clear_bindings(stmt_);
    }
    Statement& BindNull(int index) {
        Check(sqlite3_bind_null(stmt_, index));
        return *this;
    }

    // true se há uma linha; false no fim.
    bool Step() {
        const int rc = sqlite3_step(stmt_);
        if (rc == SQLITE_ROW) {
            return true;
        }
        if (rc == SQLITE_DONE) {
            return false;
        }
        Fail(db_, "sqlite3_step");
    }

    std::wstring Text(int col) const {
        const auto* p = reinterpret_cast<const char*>(sqlite3_column_text(stmt_, col));
        return p ? FromUtf8(p) : std::wstring();
    }
    std::int64_t Int(int col) const { return sqlite3_column_int64(stmt_, col); }

private:
    void Check(int rc) {
        if (rc != SQLITE_OK) {
            Fail(db_, "sqlite3_bind");
        }
    }

    sqlite3* db_;
    sqlite3_stmt* stmt_ = nullptr;
};

// Cria a pasta do banco com ACL: SYSTEM e Administradores com controle total, herdável;
// sem herança do pai (demais usuários sem acesso). SPEC 6.2.
void CreateProtectedDirectory(const std::wstring& dir) {
    if (GetFileAttributesW(dir.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return;
    }
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)", SDDL_REVISION_1, &sd, nullptr)) {
        throw DatabaseError(ToUtf8(std::format(L"invalid security descriptor ({})",
                                               GetLastError())));
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), sd, FALSE};
    const BOOL ok = CreateDirectoryW(dir.c_str(), &sa);
    const DWORD err = GetLastError();
    LocalFree(sd);
    if (!ok && err != ERROR_ALREADY_EXISTS) {
        throw DatabaseError(ToUtf8(std::format(
            L"could not create {} (error {}{})", dir, err,
            err == ERROR_ACCESS_DENIED ? L": requires administrator" : L"")));
    }
}

std::wstring ParentDirectory(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

}  // namespace

std::wstring DefaultDatabasePath() {
    PWSTR programData = nullptr;
    std::wstring base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &programData))) {
        base = programData;
    } else {
        base = ExpandEnv(L"%ProgramData%");
    }
    CoTaskMemFree(programData);
    return base + L"\\atfw\\atfw.db";
}

std::wstring EnsureDataDirectory() {
    const std::wstring dir = ParentDirectory(DefaultDatabasePath());
    CreateProtectedDirectory(dir);
    return dir;
}

Database Database::Open(const std::wstring& path) {
    const bool isDefault = _wcsicmp(path.c_str(), DefaultDatabasePath().c_str()) == 0;
    if (isDefault) {
        CreateProtectedDirectory(ParentDirectory(path));
    }
    const bool existed = FileExists(path);

    sqlite3* raw = nullptr;
    const int rc = sqlite3_open_v2(Utf8(path).c_str(), &raw,
                                   SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE |
                                       SQLITE_OPEN_FULLMUTEX,
                                   nullptr);
    Database db(raw);  // fecha mesmo em erro
    if (rc != SQLITE_OK) {
        throw DatabaseError(std::format("could not open the database {}: {}", Utf8(path),
                                        raw ? sqlite3_errmsg(raw) : "out of memory"));
    }
    sqlite3_busy_timeout(raw, 5000);
    // program_key(caminho): a mesma chave de ProgramKey (minúsculas também em letras acentuadas,
    // o que o COLLATE NOCASE do SQLite não faz), para comparar caminhos de eventos e de negados.
    sqlite3_create_function_v2(
        raw, "program_key", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC, nullptr,
        [](sqlite3_context* ctx, int, sqlite3_value** argv) {
            const auto* text = reinterpret_cast<const char*>(sqlite3_value_text(argv[0]));
            const std::string key = ToUtf8(ProgramKey(FromUtf8(text ? text : "")));
            sqlite3_result_text(ctx, key.c_str(), static_cast<int>(key.size()), SQLITE_TRANSIENT);
        },
        nullptr, nullptr, nullptr);
    db.Exec("PRAGMA foreign_keys = ON;");
    db.Exec("PRAGMA journal_mode = WAL;");

    db.Migrate();
    db.created_ = !existed || db.LoadRules(false).empty();
    if (db.created_) {
        db.Seed();
    }
    return db;
}

Database::~Database() {
    if (db_ != nullptr) {
        sqlite3_close_v2(db_);
    }
}

Database::Database(Database&& other) noexcept
    : db_(std::exchange(other.db_, nullptr)),
      created_(other.created_),
      insertsSincePrune_(other.insertsSincePrune_) {}

Database& Database::operator=(Database&& other) noexcept {
    if (this != &other) {
        if (db_ != nullptr) {
            sqlite3_close_v2(db_);
        }
        db_ = std::exchange(other.db_, nullptr);
        created_ = other.created_;
        insertsSincePrune_ = other.insertsSincePrune_;
    }
    return *this;
}

void Database::Exec(const char* sql) const {
    char* error = nullptr;
    if (sqlite3_exec(db_, sql, nullptr, nullptr, &error) != SQLITE_OK) {
        std::string message = error ? error : "unknown error";
        sqlite3_free(error);
        throw DatabaseError("sqlite3_exec: " + message);
    }
}

int Database::SchemaVersion() const {
    Statement check(db_,
                    "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='settings'");
    check.Step();
    if (check.Int(0) == 0) {
        return 0;
    }
    Statement s(db_, "SELECT value FROM settings WHERE key='schema_version'");
    return s.Step() ? std::stoi(Utf8(s.Text(0))) : 0;
}

std::wstring Database::GetSetting(const std::wstring& key) const {
    Statement s(db_, "SELECT value FROM settings WHERE key = ?1");
    s.Bind(1, key);
    return s.Step() ? s.Text(0) : std::wstring();
}

void Database::SetSetting(const std::wstring& key, const std::wstring& value) {
    Statement s(db_,
                "INSERT INTO settings(key, value) VALUES(?1, ?2) "
                "ON CONFLICT(key) DO UPDATE SET value = excluded.value");
    s.Bind(1, key).Bind(2, value).Step();
}

void Database::Migrate() {
    const int version = SchemaVersion();
    if (version > kSchemaVersion) {
        throw DatabaseError(std::format(
            "database schema {} is newer than this program version supports (schema {})", version,
            kSchemaVersion));
    }
    if (version == kSchemaVersion) {
        return;
    }
    Exec("BEGIN IMMEDIATE;");
    try {
        if (version < 1) {
            Exec(kSchemaV1);
        }
        if (version < 2) {
            Exec(kSchemaV2);
        }
        if (version < 3) {
            Exec(kSchemaV3);
        }
        if (version < 4) {
            Exec(kSchemaV4);
        }
        Statement s(db_,
                    "INSERT INTO settings(key, value) VALUES('schema_version', ?1) "
                    "ON CONFLICT(key) DO UPDATE SET value = excluded.value");
        s.Bind(1, std::to_wstring(kSchemaVersion)).Step();
        Exec("COMMIT;");
    } catch (...) {
        sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        throw;
    }
}

void Database::Seed() {
    InTransaction([this] {
        for (const Rule& rule : DefaultRules()) {
            InsertRule(rule);
        }
    });
}

std::int64_t Database::InsertRule(const Rule& rule) {
    // id > 0: regrava com o mesmo id (ex.: desfazer uma exclusão); 0: o banco escolhe.
    Statement s(db_, R"sql(
        INSERT INTO rules(builtin_key, name, description, category, direction, protocol,
                          remote_ports, local_ports, remote_addresses, icmp_types,
                          loopback_only, enabled, builtin, id)
        VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14))sql");
    if (rule.id > 0) {
        s.Bind(14, rule.id);
    } else {
        s.BindNull(14);
    }
    if (rule.builtinKey.empty()) {
        s.BindNull(1);
    } else {
        s.Bind(1, rule.builtinKey);
    }
    s.Bind(2, rule.name)
        .Bind(3, rule.description)
        .Bind(4, std::wstring(ToText(rule.category)))
        .Bind(5, std::wstring(ToText(rule.direction)))
        .Bind(6, std::wstring(ToText(rule.protocol)))
        .Bind(7, FormatPortList(rule.remotePorts))
        .Bind(8, FormatPortList(rule.localPorts))
        .Bind(9, FormatAddressList(rule.remoteAddresses))
        .Bind(10, FormatPortList(rule.icmpTypes))
        .Bind(11, std::int64_t{rule.loopbackOnly})
        .Bind(12, std::int64_t{rule.enabled})
        .Bind(13, std::int64_t{rule.builtin});
    s.Step();
    const std::int64_t id = sqlite3_last_insert_rowid(db_);
    InsertPrograms(id, rule.programs);
    return id;
}

void Database::InsertPrograms(std::int64_t ruleId, const std::vector<Program>& programs) {
    for (const Program& p : programs) {
        Statement ps(db_,
                     "INSERT INTO rule_programs(rule_id, kind, path, service_name, sha256) "
                     "VALUES (?1, ?2, ?3, ?4, ?5)");
        ps.Bind(1, ruleId)
            .Bind(2, std::wstring(ToText(p.kind)))
            .Bind(3, p.path)
            .Bind(4, p.serviceName)
            .Bind(5, p.sha256);
        ps.Step();
    }
}

std::optional<Rule> Database::GetRule(std::int64_t id) const {
    auto rules = QueryRules("id = ?1", id);
    if (rules.empty()) {
        return std::nullopt;
    }
    return std::move(rules.front());
}

bool Database::SetRuleEnabled(std::int64_t id, bool enabled) {
    Statement s(db_,
                "UPDATE rules SET enabled = ?2, "
                "updated_at = strftime('%Y-%m-%dT%H:%M:%SZ','now') WHERE id = ?1");
    s.Bind(1, id).Bind(2, std::int64_t{enabled}).Step();
    return sqlite3_changes(db_) > 0;
}

bool Database::UpdateRule(const Rule& rule) {
    Statement s(db_, R"sql(
        UPDATE rules SET name = ?2, description = ?3, direction = ?4, protocol = ?5,
                         remote_ports = ?6, local_ports = ?7, remote_addresses = ?8,
                         icmp_types = ?9, loopback_only = ?10, enabled = ?11,
                         updated_at = strftime('%Y-%m-%dT%H:%M:%SZ','now')
        WHERE id = ?1)sql");
    s.Bind(1, rule.id)
        .Bind(2, rule.name)
        .Bind(3, rule.description)
        .Bind(4, std::wstring(ToText(rule.direction)))
        .Bind(5, std::wstring(ToText(rule.protocol)))
        .Bind(6, FormatPortList(rule.remotePorts))
        .Bind(7, FormatPortList(rule.localPorts))
        .Bind(8, FormatAddressList(rule.remoteAddresses))
        .Bind(9, FormatPortList(rule.icmpTypes))
        .Bind(10, std::int64_t{rule.loopbackOnly})
        .Bind(11, std::int64_t{rule.enabled});
    s.Step();
    if (sqlite3_changes(db_) == 0) {
        return false;
    }
    Statement del(db_, "DELETE FROM rule_programs WHERE rule_id = ?1");
    del.Bind(1, rule.id).Step();
    InsertPrograms(rule.id, rule.programs);
    return true;
}

bool Database::DeleteRule(std::int64_t id) {
    Statement s(db_, "DELETE FROM rules WHERE id = ?1");
    s.Bind(1, id).Step();
    return sqlite3_changes(db_) > 0;
}

bool Database::SetProgramHash(std::int64_t ruleId, const std::wstring& path,
                              const std::wstring& sha256) {
    Statement s(db_,
                "UPDATE rule_programs SET sha256 = ?3 "
                "WHERE rule_id = ?1 AND kind = 'path' AND path = ?2");
    s.Bind(1, ruleId).Bind(2, path).Bind(3, sha256).Step();
    return sqlite3_changes(db_) > 0;
}

bool Database::RemoveProgram(std::int64_t ruleId, const std::wstring& path) {
    Statement s(db_, "DELETE FROM rule_programs WHERE rule_id = ?1 AND kind = 'path' AND path = ?2");
    s.Bind(1, ruleId).Bind(2, path).Step();
    return sqlite3_changes(db_) > 0;
}

void Database::InTransaction(const std::function<void()>& body) {
    Exec("BEGIN IMMEDIATE;");
    try {
        body();
        Exec("COMMIT;");
    } catch (...) {
        sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        throw;
    }
}

std::int64_t Database::CountEvents() const {
    Statement s(db_, "SELECT count(*) FROM events");
    s.Step();
    return s.Int(0);
}

std::int64_t Database::ClearEvents() {
    const std::int64_t count = CountEvents();
    Exec("DELETE FROM events;");
    insertsSincePrune_ = 0;
    Exec("VACUUM;");  // devolve o espaço ao disco
    return count;
}

std::vector<Rule> Database::LoadRules(bool enabledOnly) const {
    return QueryRules(enabledOnly ? "enabled = 1 AND ?1 = ?1" : "?1 = ?1", 0);
}

std::vector<Rule> Database::QueryRules(const char* where, std::int64_t arg) const {
    std::vector<Rule> rules;
    {
        const std::string sql = std::string(R"sql(
            SELECT id, coalesce(builtin_key, ''), name, description, category, direction, protocol,
                   remote_ports, local_ports, remote_addresses, icmp_types,
                   loopback_only, enabled, builtin, created_at, updated_at
            FROM rules
            WHERE )sql") + where + R"sql(
            ORDER BY CASE category WHEN 'system' THEN 0 WHEN 'default' THEN 1
                                   WHEN 'catalog' THEN 2 ELSE 3 END, id)sql";
        Statement s(db_, sql.c_str());
        s.Bind(1, arg);
        while (s.Step()) {
            Rule r;
            r.id = s.Int(0);
            try {
                r.builtinKey = s.Text(1);
                r.name = s.Text(2);
                r.description = s.Text(3);
                r.category = ParseCategory(s.Text(4));
                r.direction = ParseDirection(s.Text(5));
                r.protocol = ParseProtocol(s.Text(6));
                r.remotePorts = ParsePortList(s.Text(7));
                r.localPorts = ParsePortList(s.Text(8));
                r.remoteAddresses = ParseAddressList(s.Text(9));
                r.icmpTypes = ParsePortList(s.Text(10));
            } catch (const std::invalid_argument& e) {
                throw DatabaseError(std::format("invalid rule {} in the database: {}", r.id, e.what()));
            }
            r.loopbackOnly = s.Int(11) != 0;
            r.enabled = s.Int(12) != 0;
            r.builtin = s.Int(13) != 0;
            r.createdAt = s.Text(14);
            r.updatedAt = s.Text(15);
            rules.push_back(std::move(r));
        }
    }

    Statement ps(db_,
                 "SELECT kind, path, service_name, sha256 FROM rule_programs "
                 "WHERE rule_id = ?1 ORDER BY id");
    for (Rule& r : rules) {
        ps.Reset();
        ps.Bind(1, r.id);
        while (ps.Step()) {
            Program p;
            try {
                p.kind = ParseProgramKind(ps.Text(0));
            } catch (const std::invalid_argument& e) {
                throw DatabaseError(std::format("invalid program in rule {}: {}", r.id, e.what()));
            }
            p.path = ps.Text(1);
            p.serviceName = ps.Text(2);
            p.sha256 = ps.Text(3);
            r.programs.push_back(std::move(p));
        }
    }
    return rules;
}

std::int64_t Database::InsertEvent(const BlockEvent& e) {
    Statement s(db_, R"sql(
        INSERT INTO events(time, direction, app_path, protocol, local_address, local_port,
                           remote_address, remote_port, layer, filter_id)
        VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10))sql");
    s.Bind(1, e.time)
        .Bind(2, std::wstring(ToText(e.direction)))
        .Bind(3, e.appPath)
        .Bind(4, std::int64_t{e.protocol})
        .Bind(5, e.localAddress)
        .Bind(6, std::int64_t{e.localPort})
        .Bind(7, e.remoteAddress)
        .Bind(8, std::int64_t{e.remotePort})
        .Bind(9, e.layer)
        .Bind(10, static_cast<std::int64_t>(e.filterId));
    s.Step();
    const std::int64_t id = sqlite3_last_insert_rowid(db_);

    if (++insertsSincePrune_ >= 500) {
        insertsSincePrune_ = 0;
        Statement prune(db_, "DELETE FROM events WHERE id <= ?1");
        prune.Bind(1, id - kMaxEvents).Step();
    }
    return id;
}

std::vector<BlockEvent> Database::QueryEvents(const char* sql, std::int64_t arg, int limit) const {
    Statement s(db_, sql);
    s.Bind(1, arg).Bind(2, std::int64_t{limit});
    std::vector<BlockEvent> events;
    while (s.Step()) {
        BlockEvent e;
        e.id = s.Int(0);
        e.time = s.Text(1);
        e.direction = s.Text(2) == L"in" ? Direction::In : Direction::Out;
        e.appPath = s.Text(3);
        e.protocol = static_cast<std::uint8_t>(s.Int(4));
        e.localAddress = s.Text(5);
        e.localPort = static_cast<std::uint16_t>(s.Int(6));
        e.remoteAddress = s.Text(7);
        e.remotePort = static_cast<std::uint16_t>(s.Int(8));
        e.layer = s.Text(9);
        e.filterId = static_cast<std::uint64_t>(s.Int(10));
        events.push_back(std::move(e));
    }
    return events;
}

std::vector<BlockEvent> Database::LoadRecentEvents(int limit) const {
    auto events = QueryEvents(R"sql(
        SELECT id, time, direction, app_path, protocol, local_address, local_port,
               remote_address, remote_port, layer, filter_id
        FROM events WHERE id > ?1 ORDER BY id DESC LIMIT ?2)sql",
                              0, limit);
    std::reverse(events.begin(), events.end());
    return events;
}

std::vector<BlockEvent> Database::LoadEventsAfter(std::int64_t afterId, int limit) const {
    return QueryEvents(R"sql(
        SELECT id, time, direction, app_path, protocol, local_address, local_port,
               remote_address, remote_port, layer, filter_id
        FROM events WHERE id > ?1 ORDER BY id ASC LIMIT ?2)sql",
                       afterId, limit);
}

bool Database::DenyProgram(const std::wstring& path) {
    const std::wstring key = ProgramKey(path);
    if (key.empty()) {
        throw std::invalid_argument("empty program path");
    }
    Statement s(db_, "INSERT OR IGNORE INTO denied_programs(path) VALUES (?1)");
    s.Bind(1, key).Step();
    return sqlite3_changes(db_) > 0;
}

bool Database::UndenyProgram(const std::wstring& path) {
    Statement s(db_, "DELETE FROM denied_programs WHERE path = ?1");
    s.Bind(1, ProgramKey(path)).Step();
    return sqlite3_changes(db_) > 0;
}

std::vector<DeniedProgram> Database::LoadDeniedPrograms() const {
    Statement s(db_, R"sql(
        SELECT d.path, d.denied_at,
               coalesce((SELECT max(e.time) FROM events e
                         WHERE program_key(e.app_path) = d.path), ''),
               (SELECT count(*) FROM events e
                WHERE program_key(e.app_path) = d.path AND e.time >= d.denied_at)
        FROM denied_programs d
        ORDER BY d.path)sql");
    std::vector<DeniedProgram> out;
    while (s.Step()) {
        out.push_back({s.Text(0), s.Text(1), s.Text(2), s.Int(3)});
    }
    return out;
}

}  // namespace fw
