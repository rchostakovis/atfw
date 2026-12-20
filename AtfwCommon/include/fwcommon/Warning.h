#pragma once
// Aviso do serviço (status, criação de regra): código + parâmetros, para a AtfwUI traduzir, e o
// texto em inglês (log, atfw.exe, e reserva quando o cliente não conhece o código).

#include <string>
#include <utility>
#include <vector>

namespace fw {

struct Warning {
    // rule_invalid, program_not_found, service_not_found, service_no_sid, no_usable_program,
    // boot_filters_failed,
    // exe_changed_removed, exe_changed_deleted, exe_changed_disabled
    std::string code;
    // Parâmetros por nome: rule (nome), ruleKey (chave da regra de fábrica, se for), id, path,
    // service, reason, detail, time (ISO UTC). Os textos dos parâmetros não são traduzidos.
    std::vector<std::pair<std::string, std::wstring>> args;
    std::wstring text;
};

}  // namespace fw
