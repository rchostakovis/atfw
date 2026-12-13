#pragma once
// Banco SQLite do firewall (SPEC 6.2): regras, programas das regras, eventos e configurações.

#include "fwcommon/Rule.h"

#include <cstdint>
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

inline constexpr int kSchemaVersion = 1;

// %ProgramData%\Firewall\firewall.db
std::wstring DefaultDatabasePath();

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

    // Grava uma regra nova (com programas) e retorna o id.
    std::int64_t InsertRule(const Rule& rule);

    int SchemaVersion() const;
    bool WasCreated() const noexcept { return created_; }

private:
    explicit Database(sqlite3* db) noexcept : db_(db) {}

    void Exec(const char* sql) const;
    void Migrate();
    void Seed();

    sqlite3* db_ = nullptr;
    bool created_ = false;
};

}  // namespace fw
