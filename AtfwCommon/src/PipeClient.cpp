#include "fwcommon/PipeClient.h"

#include "fwcommon/Text.h"
#include "fwcommon/WfpError.h"

#include <format>

namespace fw {

namespace {

// Processo do serviço AtfwService segundo o gerenciador de serviços (0 se parado ou inacessível).
// Qualquer usuário pode consultar o status; só um administrador muda o serviço.
DWORD ServiceProcessId() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (scm == nullptr) {
        return 0;
    }
    DWORD pid = 0;
    if (SC_HANDLE service = OpenServiceW(scm, kFwServiceName, SERVICE_QUERY_STATUS)) {
        SERVICE_STATUS_PROCESS status{};
        DWORD needed = 0;
        if (QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO, reinterpret_cast<BYTE*>(&status),
                                 sizeof(status), &needed) &&
            status.dwCurrentState != SERVICE_STOPPED) {
            pid = status.dwProcessId;
        }
        CloseServiceHandle(service);
    }
    CloseServiceHandle(scm);
    return pid;
}

}  // namespace

PipeClient::~PipeClient() {
    if (pipe_ != INVALID_HANDLE_VALUE) {
        CloseHandle(pipe_);
    }
}

void PipeClient::Connect(DWORD timeoutMs) {
    const std::wstring name = PipeName();
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    for (;;) {
        // SECURITY_IDENTIFICATION: o serviço pode verificar quem somos, mas não agir como nós.
        pipe_ = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                            SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (pipe_ != INVALID_HANDLE_VALUE) {
            VerifyServer();
            return;
        }
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND) {
            throw ServiceError("the AtfwService service is not running", "unavailable");
        }
        if (err != ERROR_PIPE_BUSY || GetTickCount64() >= deadline) {
            throw ServiceError(ToUtf8(L"could not connect to the service: " + ErrorMessage(err)),
                               "io");
        }
        WaitNamedPipeW(name.c_str(), 500);
    }
}

void PipeClient::VerifyServer() {
    if (PipeNameOverridden()) {
        return;  // pipe de teste: não há serviço por trás
    }
    // Com o serviço parado (ou no boot, antes dele), outro programa pode criar o pipe com o nome
    // do serviço. Só vale se quem atende é o processo que o gerenciador de serviços diz ser o
    // AtfwService.
    ULONG server = 0;
    const bool known = GetNamedPipeServerProcessId(pipe_, &server) != 0;
    const DWORD service = ServiceProcessId();
    if (known && service != 0 && server == service) {
        return;
    }
    CloseHandle(pipe_);
    pipe_ = INVALID_HANDLE_VALUE;
    throw ServiceError(
        service == 0
            ? std::format("the pipe is served by process {}, but the AtfwService service is not "
                          "running: connection refused (another program may be impersonating "
                          "the firewall)",
                          server)
            : std::format("the pipe is served by process {}, not by the AtfwService service "
                          "(process {}): connection refused",
                          server, service),
        "untrusted");
}

void PipeClient::WriteLine(const std::string& line) {
    const std::string data = line + "\n";
    DWORD written = 0;
    if (!WriteFile(pipe_, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) ||
        written != data.size()) {
        throw ServiceError(ToUtf8(L"failed to send to the service: " + ErrorMessage(GetLastError())),
                           "io");
    }
}

std::optional<std::string> PipeClient::ReadLine() {
    for (;;) {
        const size_t nl = buffer_.find('\n');
        if (nl != std::string::npos) {
            std::string line = buffer_.substr(0, nl);
            buffer_.erase(0, nl + 1);
            return line;
        }
        if (buffer_.size() > kMaxMessageBytes) {
            throw ServiceError("service response too large", "io");
        }
        char chunk[16384];
        DWORD read = 0;
        if (!ReadFile(pipe_, chunk, sizeof(chunk), &read, nullptr) || read == 0) {
            const DWORD err = GetLastError();
            if (err == ERROR_BROKEN_PIPE || err == ERROR_PIPE_NOT_CONNECTED || read == 0) {
                return std::nullopt;
            }
            throw ServiceError(ToUtf8(L"failed to read from the service: " + ErrorMessage(err)), "io");
        }
        buffer_.append(chunk, read);
    }
}

Json PipeClient::Request(const std::string& cmd, const Json& args) {
    if (pipe_ == INVALID_HANDLE_VALUE) {
        Connect();
    }
    const std::int64_t id = nextId_++;
    WriteLine(Json{{"id", id}, {"cmd", cmd}, {"args", args}}.dump());
    for (;;) {
        auto line = ReadLine();
        if (!line) {
            throw ServiceError("the service closed the connection", "io");
        }
        Json response = Json::parse(*line, nullptr, false);
        if (response.is_discarded() || !response.is_object()) {
            throw ServiceError("invalid response from the service", "io");
        }
        if (!response.contains("id") || response["id"] != id) {
            continue;  // não é a resposta deste pedido (ex.: evento)
        }
        if (response.value("ok", false)) {
            return response.contains("result") ? response["result"] : Json();
        }
        throw ServiceError(response.value("error", std::string("unknown error")),
                           response.value("code", std::string("internal")));
    }
}

std::optional<Json> PipeClient::ReadMessage() {
    auto line = ReadLine();
    if (!line) {
        return std::nullopt;
    }
    Json message = Json::parse(*line, nullptr, false);
    if (message.is_discarded()) {
        throw ServiceError("invalid message from the service", "io");
    }
    return message;
}

}  // namespace fw
