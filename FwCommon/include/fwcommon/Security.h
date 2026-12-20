#pragma once

#include <optional>
#include <string>

namespace fw {

// true se o processo atual roda como administrador com token elevado.
bool IsProcessElevated() noexcept;

// SID (texto, "S-1-5-80-...") do serviço "NT SERVICE\<nome>", ou vazio se não existir.
std::optional<std::wstring> ServiceSid(const std::wstring& serviceName);

// true se o serviço está configurado SEM SID próprio (SERVICE_SID_TYPE_NONE): o SID dele não entra
// no token do processo, então não dá para identificá-lo pelo usuário. false se tem SID próprio
// ou se não foi possível consultar.
bool ServiceHasNoSid(const std::wstring& serviceName);

}  // namespace fw
