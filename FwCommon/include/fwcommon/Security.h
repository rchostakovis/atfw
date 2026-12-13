#pragma once

namespace fw {

// true se o processo atual roda como administrador com token elevado.
bool IsProcessElevated() noexcept;

}  // namespace fw
