#pragma once

#include <string>
#include <string_view>

namespace fw {

std::string ToUtf8(std::wstring_view text);
std::wstring FromUtf8(std::string_view text);

// Expande %VARIÁVEIS% de ambiente (ex.: %SystemRoot%, %ProgramFiles%).
std::wstring ExpandEnv(const std::wstring& text);

bool FileExists(const std::wstring& path);

}  // namespace fw
