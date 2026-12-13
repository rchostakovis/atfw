#pragma once

#include <optional>
#include <string>

namespace fw {

// true se o processo atual roda como administrador com token elevado.
bool IsProcessElevated() noexcept;

// SID (texto, "S-1-5-80-...") do serviço "NT SERVICE\<nome>", ou vazio se não existir.
std::optional<std::wstring> ServiceSid(const std::wstring& serviceName);

}  // namespace fw
