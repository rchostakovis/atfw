#include "fwcommon/Text.h"

#include <windows.h>

namespace fw {

std::string ToUtf8(std::wstring_view text) {
    if (text.empty()) {
        return {};
    }
    const int len = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                        nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), len,
                        nullptr, nullptr);
    return out;
}

std::wstring FromUtf8(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const int len =
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), len);
    return out;
}

std::wstring ExpandEnv(const std::wstring& text) {
    if (text.find(L'%') == std::wstring::npos) {
        return text;
    }
    const DWORD len = ExpandEnvironmentStringsW(text.c_str(), nullptr, 0);
    if (len == 0) {
        return text;
    }
    std::wstring out(len, L'\0');
    const DWORD written = ExpandEnvironmentStringsW(text.c_str(), out.data(), len);
    if (written == 0 || written > len) {
        return text;
    }
    out.resize(written - 1);  // remove o terminador
    return out;
}

bool FileExists(const std::wstring& path) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring ProgramKey(const std::wstring& path) {
    const auto isSpace = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'"'; };
    size_t first = 0;
    size_t last = path.size();
    while (first < last && isSpace(path[first])) ++first;
    while (last > first && isSpace(path[last - 1])) --last;
    std::wstring key = ExpandEnv(path.substr(first, last - first));
    for (wchar_t& c : key) {
        if (c == L'/') c = L'\\';
    }
    if (!key.empty()) {
        const int len = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, key.c_str(),
                                      static_cast<int>(key.size()), nullptr, 0, nullptr, nullptr,
                                      0);
        if (len > 0) {
            std::wstring lower(static_cast<size_t>(len), L'\0');
            LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, key.c_str(),
                          static_cast<int>(key.size()), lower.data(), len, nullptr, nullptr, 0);
            key = std::move(lower);
        }
    }
    return key;
}

std::wstring ActualCasePath(const std::wstring& path) {
    if (path.empty()) {
        return path;
    }
    HANDLE file = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return path;
    }
    std::wstring actual(MAX_PATH, L'\0');
    DWORD len = GetFinalPathNameByHandleW(file, actual.data(), static_cast<DWORD>(actual.size()),
                                          FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (len >= actual.size()) {
        actual.resize(len + 1);
        len = GetFinalPathNameByHandleW(file, actual.data(), static_cast<DWORD>(actual.size()),
                                        FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    }
    CloseHandle(file);
    if (len == 0 || len >= actual.size()) {
        return path;
    }
    actual.resize(len);
    if (actual.starts_with(L"\\\\?\\UNC\\")) {
        actual = L"\\" + actual.substr(7);  // \\?\UNC\srv\x -> \\srv\x
    } else if (actual.starts_with(L"\\\\?\\")) {
        actual = actual.substr(4);
    }
    // Só a grafia muda; outro caminho (junção, link) mudaria a identidade do programa.
    return ProgramKey(actual) == ProgramKey(path) ? actual : path;
}

}  // namespace fw
