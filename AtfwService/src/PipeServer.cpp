#include "PipeServer.h"

#include "Log.h"

#include "fwcommon/Protocol.h"
#include "fwcommon/Text.h"
#include "fwcommon/WfpError.h"

#include <sddl.h>

#include <condition_variable>
#include <deque>
#include <optional>

namespace fwsvc {

namespace {

// SYSTEM e Administradores: controle total. Usuários autenticados: ler e escrever (enviar
// pedidos). A autorização de cada pedido é feita depois, pelo token do cliente.
constexpr wchar_t kPipeSddl[] = L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;AU)";

bool WriteAll(HANDLE pipe, const std::string& data) {
    DWORD written = 0;
    return WriteFile(pipe, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) &&
           written == data.size();
}

bool SendJson(HANDLE pipe, const fw::Json& message) {
    return WriteAll(pipe, message.dump(-1, ' ', false, fw::Json::error_handler_t::replace) + "\n");
}

// Lê a próxima linha; nullopt se a conexão fechou ou a linha passou do limite.
std::optional<std::string> ReadLine(HANDLE pipe, std::string& buffer) {
    for (;;) {
        const size_t nl = buffer.find('\n');
        if (nl != std::string::npos) {
            std::string line = buffer.substr(0, nl);
            buffer.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            return line;
        }
        if (buffer.size() > fw::kMaxMessageBytes) {
            return std::nullopt;
        }
        char chunk[16384];
        DWORD read = 0;
        if (!ReadFile(pipe, chunk, sizeof(chunk), &read, nullptr) || read == 0) {
            return std::nullopt;
        }
        buffer.append(chunk, read);
    }
}

}  // namespace

bool ClientIsElevatedAdmin(HANDLE pipe) {
    if (!ImpersonateNamedPipeClient(pipe)) {
        return false;
    }
    HANDLE token = nullptr;
    const BOOL opened = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token);
    RevertToSelf();
    if (!opened) {
        return false;
    }

    // CheckTokenMembership só considera grupos HABILITADOS: num administrador sem elevação
    // (UAC), o grupo Administradores está no token como "deny only" e o resultado é false.
    BYTE sidBuffer[SECURITY_MAX_SID_SIZE];
    DWORD sidSize = sizeof(sidBuffer);
    BOOL member = FALSE;
    if (CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, sidBuffer, &sidSize)) {
        if (!CheckTokenMembership(token, sidBuffer, &member)) {
            member = FALSE;
        }
    }
    CloseHandle(token);
    return member != FALSE;
}

PipeServer::PipeServer(FirewallCore& core, std::wstring name)
    : core_(core), name_(std::move(name)) {}

PipeServer::~PipeServer() { Stop(); }

HANDLE PipeServer::CreateInstance(bool first) {
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(kPipeSddl, SDDL_REVISION_1, &sd,
                                                              nullptr)) {
        throw fw::WfpError(L"ConvertStringSecurityDescriptorToSecurityDescriptorW", GetLastError());
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), sd, FALSE};
    // FILE_FLAG_FIRST_PIPE_INSTANCE: falha se outro processo já criou o pipe (evita que um
    // processo malicioso se passe pelo serviço).
    const HANDLE pipe = CreateNamedPipeW(
        name_.c_str(), PIPE_ACCESS_DUPLEX | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        PIPE_UNLIMITED_INSTANCES, 64 * 1024, 64 * 1024, 0, &sa);
    const DWORD err = GetLastError();
    LocalFree(sd);
    if (pipe == INVALID_HANDLE_VALUE) {
        throw fw::WfpError(L"CreateNamedPipeW", err);
    }
    return pipe;
}

void PipeServer::Start() {
    stopping_ = false;
    HANDLE first = CreateInstance(true);
    acceptThread_ = std::thread([this, first] { AcceptLoop(first); });
    Log(L"pipe {} accepting connections", name_);
}

void PipeServer::AcceptLoop(HANDLE pipe) {
    while (!stopping_) {
        const BOOL connected =
            ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED;
        if (stopping_) {
            CloseHandle(pipe);
            break;
        }
        if (connected) {
            ReapFinished();
            auto connection = std::make_unique<Connection>();
            Connection* raw = connection.get();
            {
                std::lock_guard lock(connectionsMutex_);
                connections_.push_back(std::move(connection));
                raw->thread = std::thread([this, pipe, raw] { Serve(pipe, raw); });
            }
        } else {
            CloseHandle(pipe);
        }

        for (;;) {
            try {
                pipe = CreateInstance(false);
                break;
            } catch (const fw::WfpError& e) {
                Log(L"pipe: {}", e.Describe());
                if (stopping_) {
                    return;
                }
                Sleep(1000);
            }
        }
    }
}

void PipeServer::Serve(HANDLE pipe, Connection* connection) {
    std::string buffer;
    std::optional<bool> elevated;  // calculado no primeiro pedido que altera estado

    while (!stopping_) {
        const auto line = ReadLine(pipe, buffer);
        if (!line) {
            break;
        }
        if (line->empty()) {
            continue;
        }

        fw::Json response;
        fw::Json request = fw::Json::parse(*line, nullptr, false);
        if (request.is_discarded() || !request.is_object() || !request.contains("cmd") ||
            !request["cmd"].is_string()) {
            response = {{"id", nullptr}, {"ok", false}, {"code", "invalid"},
                        {"error", "invalid request: expected {\"id\", \"cmd\", \"args\"}"}};
            if (!SendJson(pipe, response)) {
                break;
            }
            continue;
        }

        const fw::Json id = request.value("id", fw::Json());
        const std::string cmd = request["cmd"].get<std::string>();
        const fw::Json args = request.value("args", fw::Json::object());

        if (cmd == "subscribeEvents") {
            if (!SendJson(pipe, {{"id", id}, {"ok", true}, {"result", nullptr}})) {
                break;
            }
            ServeSubscription(pipe);
            break;
        }

        if (fw::IsMutatingCommand(cmd) && !elevated) {
            elevated = ClientIsElevatedAdmin(pipe);
        }
        try {
            const fw::Json result = core_.Handle(cmd, args.is_object() ? args : fw::Json::object(),
                                                 elevated.value_or(false));
            response = {{"id", id}, {"ok", true}, {"result", result}};
        } catch (const RequestError& e) {
            response = {{"id", id}, {"ok", false}, {"code", e.Code()}, {"error", e.what()}};
            if (!e.Key().empty()) {
                response["key"] = e.Key();  // para o cliente traduzir (AtfwUI)
                response["args"] = e.Args();
            }
            if (e.Code() == "forbidden") {
                Log(L"request {} refused: client is not an elevated administrator", fw::FromUtf8(cmd));
            }
        } catch (const std::exception& e) {
            Log(L"internal error in {}: {}", fw::FromUtf8(cmd), fw::FromUtf8(e.what()));
            response = {{"id", id}, {"ok", false}, {"code", "internal"}, {"error", e.what()}};
        }
        if (!SendJson(pipe, response)) {
            break;
        }
    }

    FlushFileBuffers(pipe);
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
    connection->done = true;
}

void PipeServer::ServeSubscription(HANDLE pipe) {
    // Fila limitada: um cliente lento perde eventos, mas não trava a thread da WFP.
    constexpr size_t kMaxQueue = 1000;
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<fw::BlockEvent> queue;
    size_t dropped = 0;

    const int token = core_.Subscribe([&](const fw::BlockEvent& e) {
        std::lock_guard lock(mutex);
        if (queue.size() >= kMaxQueue) {
            ++dropped;
            return;
        }
        queue.push_back(e);
        cv.notify_one();
    });

    std::optional<Mode> mode;  // último estado enviado; o primeiro vai logo ao assinar
    while (!stopping_) {
        std::deque<fw::BlockEvent> batch;
        size_t lost = 0;
        {
            std::unique_lock lock(mutex);
            cv.wait_for(lock, std::chrono::seconds(mode ? 1 : 0), [&] { return !queue.empty(); });
            batch.swap(queue);
            lost = std::exchange(dropped, 0);
        }
        bool ok = true;
        // Antes dos bloqueios: com o bloqueio total, o cliente não deve avisar sobre eles.
        if (const Mode now = core_.CurrentMode(); mode != now) {
            mode = now;
            ok = SendJson(pipe, {{"mode", ToText(now)}});
        }
        if (ok && lost > 0) {
            ok = SendJson(pipe, {{"dropped", lost}});
        }
        for (const auto& e : batch) {
            if (!ok) {
                break;
            }
            ok = SendJson(pipe, {{"event", fw::ToJson(e)}});
        }
        // Sem eventos: verifica se o cliente ainda está conectado.
        DWORD available = 0;
        if (!ok || !PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) {
            break;
        }
    }
    core_.Unsubscribe(token);
}

void PipeServer::ReapFinished() {
    std::lock_guard lock(connectionsMutex_);
    for (auto it = connections_.begin(); it != connections_.end();) {
        if ((*it)->done) {
            if ((*it)->thread.joinable()) {
                (*it)->thread.join();
            }
            it = connections_.erase(it);
        } else {
            ++it;
        }
    }
}

void PipeServer::Stop() noexcept {
    if (!acceptThread_.joinable()) {
        return;
    }
    stopping_ = true;
    // Acorda o ConnectNamedPipe conectando um cliente descartável.
    HANDLE wake = CreateFileW(name_.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, 0, nullptr);
    if (wake != INVALID_HANDLE_VALUE) {
        CloseHandle(wake);
    }
    acceptThread_.join();

    std::lock_guard lock(connectionsMutex_);
    for (auto& c : connections_) {
        if (c->thread.joinable()) {
            // Interrompe um ReadFile bloqueado. Repete porque a thread pode ainda não ter
            // entrado na leitura no momento do cancelamento.
            for (int i = 0; i < 100 && !c->done; ++i) {
                CancelSynchronousIo(c->thread.native_handle());
                Sleep(50);
            }
            if (c->done) {
                c->thread.join();
            } else {
                c->thread.detach();  // não deve acontecer; não travar a parada do serviço
            }
        }
    }
    connections_.clear();
    Log(L"pipe closed");
}

}  // namespace fwsvc
