#pragma once
// RAII para o handle do engine da WFP (FwpmEngineOpen0 / FwpmEngineClose0).

#include <windows.h>

#include <fwpmu.h>

namespace fw {

class WfpEngine {
public:
    enum class Session { Dynamic, Static };

    WfpEngine() noexcept = default;
    ~WfpEngine();

    WfpEngine(const WfpEngine&) = delete;
    WfpEngine& operator=(const WfpEngine&) = delete;
    WfpEngine(WfpEngine&& other) noexcept;
    WfpEngine& operator=(WfpEngine&& other) noexcept;

    // Abre o engine local. Retorna o código da WFP (ERROR_SUCCESS em caso de sucesso).
    // Até a etapa M7 use sempre Session::Dynamic (SPEC 5.5 / 13.1).
    [[nodiscard]] DWORD Open(Session session, const wchar_t* sessionName);
    void Close() noexcept;

    [[nodiscard]] HANDLE Get() const noexcept { return handle_; }
    [[nodiscard]] bool IsOpen() const noexcept { return handle_ != nullptr; }

private:
    HANDLE handle_ = nullptr;
};

}  // namespace fw
