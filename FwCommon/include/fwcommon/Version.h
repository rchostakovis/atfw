#pragma once

#include <string>

namespace fw {

inline constexpr const wchar_t* kProductName = L"Another Tiny Firewall";
inline constexpr const wchar_t* kProductVersion = L"0.0.1";

// Versões das bibliotecas de terceiros (sqlite3, nlohmann-json), em texto.
std::wstring DependencyVersions();

}  // namespace fw
