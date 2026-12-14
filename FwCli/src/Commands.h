#pragma once

#include "fwcommon/Database.h"

#include <optional>
#include <string>

namespace fwcli {

// fw test-run [--db <arquivo>] [--dry-run] [--timeout <segundos>] [--yes]
int TestRun(int argc, wchar_t* argv[]);

// fw list [--all] [--db <arquivo>]
int List(int argc, wchar_t* argv[]);

// fw events [--last N] [--follow] [--db <arquivo>]
int Events(int argc, wchar_t* argv[]);

// Uma linha de texto para um bloqueio (hora local, direção, protocolo, destino, programa).
std::wstring FormatEvent(const fw::BlockEvent& event);

// Abre o banco (o padrão, ou `path` se não vazio) e imprime o erro se falhar.
std::optional<fw::Database> OpenDatabase(const std::wstring& path);

}  // namespace fwcli
