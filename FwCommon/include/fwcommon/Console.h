#pragma once

namespace fw {

// Configura stdout/stderr para UTF-8 (console e redirecionamento), para que
// wprintf com caracteres fora do Latin-1 saia correto. Chamar no início de wmain.
void InitConsoleUtf8() noexcept;

}  // namespace fw
