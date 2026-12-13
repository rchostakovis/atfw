#pragma once

#include "fwcommon/Database.h"

#include <optional>
#include <string>

namespace fwcli {

// fw test-run [--db <arquivo>] [--dry-run] [--timeout <segundos>] [--yes]
int TestRun(int argc, wchar_t* argv[]);

// fw list [--all] [--db <arquivo>]
int List(int argc, wchar_t* argv[]);

// Abre o banco (o padrão, ou `path` se não vazio) e imprime o erro se falhar.
std::optional<fw::Database> OpenDatabase(const std::wstring& path);

}  // namespace fwcli
