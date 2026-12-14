#pragma once
// Log do serviço: %ProgramData%\Firewall\service.log (e o console, no modo console).

#include <format>
#include <string>

namespace fwsvc {

void LogOpen(const std::wstring& path, bool echoToConsole);
void LogWrite(const std::wstring& line);

template <typename... Args>
void Log(std::wformat_string<Args...> fmt, Args&&... args) {
    LogWrite(std::format(fmt, std::forward<Args>(args)...));
}

}  // namespace fwsvc
