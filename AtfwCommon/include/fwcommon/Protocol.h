#pragma once
// Protocolo do named pipe (SPEC 8): JSON delimitado por linha, UTF-8.
//
// Pedido:   {"id": 1, "cmd": "listRules", "args": {...}}
// Resposta: {"id": 1, "ok": true, "result": ...}
//           {"id": 1, "ok": false, "error": "mensagem", "code": "forbidden|not_found|invalid|internal"}
// Depois de "subscribeEvents", o servidor envia linhas {"event": {...}} até a conexão fechar.

#include "fwcommon/BlockEvent.h"
#include "fwcommon/Rule.h"

#include <nlohmann/json.hpp>

#include <string>

namespace fw {

using Json = nlohmann::json;

// \\.\pipe\AtfwService, ou o valor de ATFW_PIPE (apenas para desenvolvimento e testes).
std::wstring PipeName();

// Nome do serviço no gerenciador de serviços.
inline constexpr const wchar_t* kFwServiceName = L"AtfwService";

// ATFW_PIPE definido: pipe de teste (serviço em modo console), sem serviço por trás. Nesse caso os
// clientes não conferem se o servidor do pipe é o serviço.
bool PipeNameOverridden();

// Tamanho máximo de uma linha (pedido ou resposta).
inline constexpr size_t kMaxMessageBytes = 4 * 1024 * 1024;

// Comandos que alteram estado: exigem administrador com token elevado.
// denyProgram/undenyProgram não entram: só mudam avisos, não liberam nada (SPEC 10).
bool IsMutatingCommand(const std::string& cmd);

Json ToJson(const Rule& rule);
Json ToJson(const BlockEvent& event);
Json ToJson(const DeniedProgram& denied);

// Lança std::invalid_argument (mensagem UTF-8) se o JSON for inválido.
Rule RuleFromJson(const Json& j);
BlockEvent EventFromJson(const Json& j);
DeniedProgram DeniedFromJson(const Json& j);

}  // namespace fw
