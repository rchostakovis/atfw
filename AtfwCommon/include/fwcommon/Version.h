#pragma once

#include <string>

#include "fwcommon/VersionInfo.h"

namespace fw {

// Vêm de VersionInfo.h, a fonte única (também usada nos recursos dos executáveis).
inline constexpr const wchar_t* kProductName = L"" ATFW_PRODUCT_NAME;
inline constexpr const wchar_t* kProductVersion = L"" ATFW_VERSION_STR;

// Versões das bibliotecas de terceiros (sqlite3, nlohmann-json), em texto.
std::wstring DependencyVersions();

}  // namespace fw
