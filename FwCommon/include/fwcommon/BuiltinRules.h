#pragma once

#include "fwcommon/Rule.h"

#include <vector>

namespace fw {

// Regras fixas da etapa M1 (SPEC seção 11): loopback, DHCP, DHCPv6, ICMPv6 essencial,
// DNS, HTTP e HTTPS — todas para qualquer programa. Substituídas pelo banco na M2.
std::vector<Rule> M1FixedRules();

}  // namespace fw
