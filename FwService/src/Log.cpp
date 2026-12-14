#include "Log.h"

#include "fwcommon/Text.h"

#include <windows.h>

#include <cstdio>
#include <mutex>

namespace fwsvc {

namespace {

std::mutex g_mutex;
FILE* g_file = nullptr;
bool g_console = false;

constexpr long kMaxLogBytes = 5 * 1024 * 1024;

}  // namespace

void LogOpen(const std::wstring& path, bool echoToConsole) {
    std::lock_guard lock(g_mutex);
    g_console = echoToConsole;
    if (g_file != nullptr) {
        std::fclose(g_file);
        g_file = nullptr;
    }
    if (path.empty()) {
        return;
    }
    // Recomeça o arquivo se ficou grande demais.
    WIN32_FILE_ATTRIBUTE_DATA info{};
    const bool big = GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info) &&
                     (info.nFileSizeHigh != 0 || info.nFileSizeLow > kMaxLogBytes);
    g_file = _wfsopen(path.c_str(), big ? L"wb" : L"ab", _SH_DENYWR);
}

void LogWrite(const std::wstring& line) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    const std::wstring text =
        std::format(L"{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03}  {}\n", st.wYear, st.wMonth,
                    st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, line);
    std::lock_guard lock(g_mutex);
    if (g_file != nullptr) {
        const std::string utf8 = fw::ToUtf8(text);
        std::fwrite(utf8.data(), 1, utf8.size(), g_file);
        std::fflush(g_file);
    }
    if (g_console) {
        std::fwprintf(stdout, L"%s", text.c_str());
        std::fflush(stdout);
    }
    OutputDebugStringW(text.c_str());
}

}  // namespace fwsvc
