#pragma once
// Tabela de regras padrão (SPEC 7.1), gravada no banco quando ele é criado.
//
// Só regras de sistema (rede básica do Windows) e o catálogo desativado. Nenhum programa do
// usuário é liberado de antemão: a liberação é sempre explícita (SPEC 2, 7.2).

#include "fwcommon/Rule.h"

#include <vector>

namespace fw {

std::vector<Rule> DefaultRules();

}  // namespace fw
