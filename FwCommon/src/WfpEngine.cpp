#include "fwcommon/WfpEngine.h"

#include <utility>

namespace fw {

WfpEngine::~WfpEngine() { Close(); }

WfpEngine::WfpEngine(WfpEngine&& other) noexcept
    : handle_(std::exchange(other.handle_, nullptr)) {}

WfpEngine& WfpEngine::operator=(WfpEngine&& other) noexcept {
    if (this != &other) {
        Close();
        handle_ = std::exchange(other.handle_, nullptr);
    }
    return *this;
}

DWORD WfpEngine::Open(Session session, const wchar_t* sessionName) {
    Close();

    FWPM_SESSION0 s{};
    s.displayData.name = const_cast<wchar_t*>(sessionName);
    s.flags = (session == Session::Dynamic) ? FWPM_SESSION_FLAG_DYNAMIC : 0;

    return FwpmEngineOpen0(nullptr, RPC_C_AUTHN_WINNT, nullptr, &s, &handle_);
}

void WfpEngine::Close() noexcept {
    if (handle_ != nullptr) {
        FwpmEngineClose0(handle_);
        handle_ = nullptr;
    }
}

}  // namespace fw
