#include "fwcommon/Version.h"

#include <nlohmann/json.hpp>
#include <sqlite3.h>

#include <format>

namespace fw {

std::wstring DependencyVersions() {
    const char* sqlite = sqlite3_libversion();
    std::wstring sqliteW(sqlite, sqlite + std::char_traits<char>::length(sqlite));
    return std::format(L"sqlite {}, nlohmann-json {}.{}.{}", sqliteW,
                       NLOHMANN_JSON_VERSION_MAJOR, NLOHMANN_JSON_VERSION_MINOR,
                       NLOHMANN_JSON_VERSION_PATCH);
}

}  // namespace fw
