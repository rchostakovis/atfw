#include "fwcommon/WfpError.h"

#include <format>

namespace fw {

namespace {

std::wstring FromModule(DWORD flags, HMODULE module, DWORD code, DWORD language) {
    wchar_t* buffer = nullptr;
    const DWORD len = FormatMessageW(flags | FORMAT_MESSAGE_ALLOCATE_BUFFER |
                                         FORMAT_MESSAGE_IGNORE_INSERTS,
                                     module, code, language, reinterpret_cast<wchar_t*>(&buffer),
                                     0, nullptr);
    std::wstring text;
    if (len != 0 && buffer != nullptr) {
        text.assign(buffer, len);
        while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' ||
                                 text.back() == L' ' || text.back() == L'.')) {
            text.pop_back();
        }
    }
    if (buffer != nullptr) {
        LocalFree(buffer);
    }
    return text;
}

// Mensagens em inglês (as do atfw.exe e do serviço são em inglês); sem o pacote de idioma inglês
// instalado, cai no idioma do Windows.
std::wstring FromModule(DWORD flags, HMODULE module, DWORD code) {
    std::wstring text =
        FromModule(flags, module, code, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US));
    return text.empty() ? FromModule(flags, module, code, 0) : text;
}

}  // namespace

std::wstring ErrorMessage(DWORD code) {
    std::wstring text = FromModule(FORMAT_MESSAGE_FROM_SYSTEM, nullptr, code);
    if (text.empty()) {
        if (HMODULE fwp = GetModuleHandleW(L"fwpuclnt.dll")) {
            text = FromModule(FORMAT_MESSAGE_FROM_HMODULE, fwp, code);
        }
    }
    if (text.empty()) {
        return std::format(L"0x{:08X}", code);
    }
    return std::format(L"0x{:08X}: {}", code, text);
}

WfpError::WfpError(const wchar_t* call, DWORD code)
    : std::runtime_error("WFP call failed"), call_(call), code_(code) {}

std::wstring WfpError::Describe() const {
    return std::format(L"{} failed ({})", call_, ErrorMessage(code_));
}

}  // namespace fw
