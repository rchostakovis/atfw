#pragma once
// Servidor do named pipe \\.\pipe\AtfwService (SPEC 8): uma thread por conexão.

#include "FirewallCore.h"

#include <windows.h>

#include <atomic>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace fwsvc {

class PipeServer {
public:
    PipeServer(FirewallCore& core, std::wstring name);
    ~PipeServer();
    PipeServer(const PipeServer&) = delete;
    PipeServer& operator=(const PipeServer&) = delete;

    // Cria a primeira instância do pipe (falha se outro processo já tem o nome) e começa a aceitar.
    void Start();
    void Stop() noexcept;

private:
    struct Connection {
        std::thread thread;
        std::atomic<bool> done{false};
    };

    HANDLE CreateInstance(bool first);
    void AcceptLoop(HANDLE first);
    void Serve(HANDLE pipe, Connection* connection);
    void ServeSubscription(HANDLE pipe);
    void ReapFinished();

    FirewallCore& core_;
    std::wstring name_;
    std::atomic<bool> stopping_{false};
    std::thread acceptThread_;
    std::mutex connectionsMutex_;
    std::list<std::unique_ptr<Connection>> connections_;
};

// true se o cliente do pipe é administrador com token elevado (Administradores habilitado no token).
bool ClientIsElevatedAdmin(HANDLE pipe);

}  // namespace fwsvc
