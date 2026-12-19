#pragma once
// Tabela de regras padrão (SPEC 7.1), gravada no banco quando ele é criado.

#include "fwcommon/Rule.h"

#include <string>
#include <vector>

namespace fw {

enum class ProgramGroup { Browsers, SshClients, FtpClients, EmailClients };

// Executáveis conhecidos do grupo que existem nesta máquina (caminhos padrão em
// Program Files / System32). A detecção completa, incluindo %LocalAppData% de cada
// usuário, é a etapa M5 (`fw detect`).
std::vector<std::wstring> DetectInstalledPrograms(ProgramGroup group);

// As regras da tabela 7.1, com os programas detectados preenchidos.
std::vector<Rule> DefaultRules();

}  // namespace fw
