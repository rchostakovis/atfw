#pragma once

#include <windows.h>

#include <stdexcept>
#include <string>

namespace fw {

// Texto legível para um código de retorno da WFP / Win32.
std::wstring ErrorMessage(DWORD code);

// Falha de uma chamada da WFP. Nenhuma falha é silenciosa (SPEC 13.3): toda chamada é checada
// e, se falhar, lança esta exceção com o nome da chamada e o código.
class WfpError : public std::runtime_error {
public:
    WfpError(const wchar_t* call, DWORD code);

    [[nodiscard]] const wchar_t* Call() const noexcept { return call_; }
    [[nodiscard]] DWORD Code() const noexcept { return code_; }
    [[nodiscard]] std::wstring Describe() const;

private:
    const wchar_t* call_;
    DWORD code_;
};

// Lança WfpError se code != ERROR_SUCCESS.
inline void CheckWfp(const wchar_t* call, DWORD code) {
    if (code != ERROR_SUCCESS) {
        throw WfpError(call, code);
    }
}

}  // namespace fw
