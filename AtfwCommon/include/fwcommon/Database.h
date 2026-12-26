#pragma once
// Banco SQLite do firewall (SPEC 6.2): regras, programas das regras, eventos e configurações.

#include "fwcommon/BlockEvent.h"
#include "fwcommon/Rule.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

struct sqlite3;

namespace fw {

// Falha do SQLite ou do sistema de arquivos ao abrir/usar o banco. Mensagem em UTF-8.
class DatabaseError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

inline constexpr int kSchemaVersion = 4;

// Retenção do log de bloqueios: mantém só os N mais recentes (SPEC 14: em aberto).
inline constexpr std::int64_t kMaxEvents = 100000;

// %ProgramData%\atfw\atfw.db
std::wstring DefaultDatabasePath();

// Cria %ProgramData%\atfw com ACL restrita (SYSTEM e Administradores), se não existir, e devolve
// o caminho. Lança DatabaseError se não conseguir.
std::wstring EnsureDataDirectory();

class Database {
public:
    // Abre (ou cria) o banco. Na criação: aplica o schema e grava as regras padrão (SPEC 7.1).
    // Para o caminho padrão, cria a pasta com ACL restrita (SYSTEM e Administradores).
    static Database Open(const std::wstring& path);

    ~Database();
    Database(Database&& other) noexcept;
    Database& operator=(Database&& other) noexcept;
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    // Regras com seus programas, ordenadas por categoria e id.
    std::vector<Rule> LoadRules(bool enabledOnly) const;

    // Grava uma regra nova (com programas) e retorna o id. Se rule.id > 0, usa esse id.
    std::int64_t InsertRule(const Rule& rule);

    std::optional<Rule> GetRule(std::int64_t id) const;

    // Liga/desliga uma regra. Retorna false se ela não existir.
    bool SetRuleEnabled(std::int64_t id, bool enabled);

    // Atualiza os campos editáveis e substitui os programas. Mantém id, builtin, builtin_key,
    // categoria e created_at. Retorna false se a regra não existir.
    bool UpdateRule(const Rule& rule);

    // Apaga uma regra (e seus programas). Retorna false se ela não existir.
    // Não verifica `builtin`: quem chama decide (regras do produto só podem ser desativadas).
    bool DeleteRule(std::int64_t id);

    // M8: grava o hash de um programa (caminho exatamente como está na regra) e tira um programa
    // de uma regra. Retornam false se nada mudou.
    bool SetProgramHash(std::int64_t ruleId, const std::wstring& path, const std::wstring& sha256);
    bool RemoveProgram(std::int64_t ruleId, const std::wstring& path);

    // Executa `body` numa transação (BEGIN IMMEDIATE / COMMIT; ROLLBACK se lançar).
    void InTransaction(const std::function<void()>& body);

    // Grava um bloqueio e retorna o id. A cada tantas gravações, apaga os mais antigos
    // além de kMaxEvents.
    std::int64_t InsertEvent(const BlockEvent& event);

    // Os `limit` bloqueios mais recentes, em ordem cronológica.
    std::vector<BlockEvent> LoadRecentEvents(int limit) const;

    // Bloqueios com id > afterId, em ordem cronológica (para --follow).
    std::vector<BlockEvent> LoadEventsAfter(std::int64_t afterId, int limit) const;

    std::int64_t CountEvents() const;

    // Apaga todos os bloqueios registrados e compacta o arquivo; devolve quantos eram. Os ids
    // continuam crescendo (AUTOINCREMENT): quem acompanha por id não se perde.
    std::int64_t ClearEvents();

    // Lista de programas negados ("Não liberar", SPEC 10). O caminho é normalizado com
    // ProgramKey. DenyProgram lança std::invalid_argument se o caminho ficar vazio e
    // devolve false se já estava na lista; UndenyProgram devolve false se não estava.
    bool DenyProgram(const std::wstring& path);
    bool UndenyProgram(const std::wstring& path);
    std::vector<DeniedProgram> LoadDeniedPrograms() const;

    // Configurações (tabela settings). Vazio se a chave não existe.
    std::wstring GetSetting(const std::wstring& key) const;
    void SetSetting(const std::wstring& key, const std::wstring& value);

    int SchemaVersion() const;
    bool WasCreated() const noexcept { return created_; }

private:
    explicit Database(sqlite3* db) noexcept : db_(db) {}

    void Exec(const char* sql) const;
    void Migrate();
    void Seed();

    std::vector<Rule> QueryRules(const char* where, std::int64_t arg) const;
    void InsertPrograms(std::int64_t ruleId, const std::vector<Program>& programs);
    std::vector<BlockEvent> QueryEvents(const char* sql, std::int64_t arg, int limit) const;

    sqlite3* db_ = nullptr;
    bool created_ = false;
    int insertsSincePrune_ = 0;
};

}  // namespace fw
