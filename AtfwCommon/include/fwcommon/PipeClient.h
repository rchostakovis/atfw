#pragma once
// Cliente do named pipe do AtfwService (SPEC 8). Usado pelo AtfwCli.

#include "fwcommon/Protocol.h"

#include <windows.h>

#include <optional>
#include <stdexcept>
#include <string>

namespace fw {

// Erro devolvido pelo serviço ({"ok": false}) ou falha de comunicação. Mensagem em UTF-8.
class ServiceError : public std::runtime_error {
public:
    ServiceError(const std::string& message, std::string code)
        : std::runtime_error(message), code_(std::move(code)) {}
    // "forbidden", "not_found", "invalid", "internal", "unavailable" (sem serviço), "untrusted"
    // (o servidor do pipe não é o serviço) ou "io".
    [[nodiscard]] const std::string& Code() const noexcept { return code_; }

private:
    std::string code_;
};

class PipeClient {
public:
    PipeClient() = default;
    ~PipeClient();
    PipeClient(const PipeClient&) = delete;
    PipeClient& operator=(const PipeClient&) = delete;

    // Conecta ao serviço. Lança ServiceError("unavailable") se o pipe não existir e
    // ServiceError("untrusted") se quem atende o pipe não for o processo do serviço AtfwService
    // (outro programa criou o pipe antes dele). Com ATFW_PIPE (testes) não confere.
    void Connect(DWORD timeoutMs = 5000);

    // Envia um pedido e devolve "result". Lança ServiceError em erro.
    Json Request(const std::string& cmd, const Json& args = Json::object());

    // Lê a próxima linha JSON enviada pelo servidor (ex.: eventos após subscribeEvents).
    // nullopt quando a conexão fecha.
    std::optional<Json> ReadMessage();

private:
    void VerifyServer();
    void WriteLine(const std::string& line);
    std::optional<std::string> ReadLine();

    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    std::string buffer_;
    std::int64_t nextId_ = 1;
};

}  // namespace fw
