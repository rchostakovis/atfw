// FwService — serviço Windows dono dos filtros WFP (SPEC seção 4).
// M0: apenas o esqueleto; o serviço é implementado na etapa M4.

#include "fwcommon/Console.h"
#include "fwcommon/Version.h"

#include <cstdio>

int wmain() {
    fw::InitConsoleUtf8();

    std::wprintf(L"%s %s — FwService (ainda não implementado; etapa M4)\n", fw::kProductName,
                 fw::kProductVersion);
    return 0;
}
