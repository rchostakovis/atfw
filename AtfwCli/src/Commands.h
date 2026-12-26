#pragma once

#include "fwcommon/BlockEvent.h"
#include "fwcommon/Database.h"
#include "fwcommon/PipeClient.h"
#include "fwcommon/Protocol.h"
#include "fwcommon/Rule.h"

#include <optional>
#include <string>
#include <vector>

namespace fwcli {

// --- Comandos (argv[1] é o nome do comando) ---
int Status(int argc, wchar_t* argv[]);
int List(int argc, wchar_t* argv[]);
int Enable(int argc, wchar_t* argv[], bool enabled);
int Allow(int argc, wchar_t* argv[]);
int Delete(int argc, wchar_t* argv[]);
int Events(int argc, wchar_t* argv[]);
int Deny(int argc, wchar_t* argv[], bool deny);
int DeniedList(int argc, wchar_t* argv[]);
int Lockdown(int argc, wchar_t* argv[]);
int Panic(int argc, wchar_t* argv[]);
int TestRun(int argc, wchar_t* argv[]);

// --- Auxiliares ---

// Abre o banco local (o padrão, ou `path` se não vazio) e imprime o erro se falhar.
std::optional<fw::Database> OpenDatabase(const std::wstring& path);

// Envia um pedido ao serviço. Em erro, imprime a mensagem (com dica) e devolve nullopt.
std::optional<fw::Json> CallService(fw::PipeClient& client, const std::string& cmd,
                                    const fw::Json& args = fw::Json::object());

// Código de saída para o último erro de CallService: 1 genérico, 2 sem permissão, 3 sem serviço.
int LastServiceExitCode();

void PrintRules(const std::vector<fw::Rule>& rules, bool all);
std::wstring FormatEvent(const fw::BlockEvent& event);
void PrintWarnings(const fw::Json& result);

}  // namespace fwcli
