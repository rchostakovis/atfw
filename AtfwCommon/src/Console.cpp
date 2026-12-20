#include "fwcommon/Console.h"

#include <windows.h>

#include <clocale>

namespace fw {

void InitConsoleUtf8() noexcept {
    SetConsoleOutputCP(CP_UTF8);
    std::setlocale(LC_ALL, ".UTF-8");
}

}  // namespace fw
