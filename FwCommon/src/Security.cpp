#include "fwcommon/Security.h"

#include <windows.h>

#include <sddl.h>

#include <vector>

namespace fw {

bool IsProcessElevated() noexcept {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    const BOOL ok =
        GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated != 0;
}

std::optional<std::wstring> ServiceSid(const std::wstring& serviceName) {
    const std::wstring account = L"NT SERVICE\\" + serviceName;
    DWORD sidSize = 0;
    DWORD domainSize = 0;
    SID_NAME_USE use{};
    LookupAccountNameW(nullptr, account.c_str(), nullptr, &sidSize, nullptr, &domainSize, &use);
    if (sidSize == 0) {
        return std::nullopt;
    }
    std::vector<BYTE> sid(sidSize);
    std::vector<wchar_t> domain(domainSize + 1);
    if (!LookupAccountNameW(nullptr, account.c_str(), sid.data(), &sidSize, domain.data(),
                            &domainSize, &use)) {
        return std::nullopt;
    }
    wchar_t* text = nullptr;
    if (!ConvertSidToStringSidW(sid.data(), &text)) {
        return std::nullopt;
    }
    std::wstring result(text);
    LocalFree(text);
    return result;
}

bool ServiceHasNoSid(const std::wstring& serviceName) {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (scm == nullptr) {
        return false;
    }
    bool none = false;
    if (SC_HANDLE service = OpenServiceW(scm, serviceName.c_str(), SERVICE_QUERY_CONFIG)) {
        SERVICE_SID_INFO info{};
        DWORD needed = 0;
        if (QueryServiceConfig2W(service, SERVICE_CONFIG_SERVICE_SID_INFO,
                                 reinterpret_cast<BYTE*>(&info), sizeof(info), &needed)) {
            none = info.dwServiceSidType == SERVICE_SID_TYPE_NONE;
        }
        CloseServiceHandle(service);
    }
    CloseServiceHandle(scm);
    return none;
}

}  // namespace fw
