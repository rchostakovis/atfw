// fw events [--last N] [--follow] (SPEC 9.1) e formatação de bloqueios.
// Até a M4 lê o banco diretamente; depois, via serviço.

#include "Commands.h"

#include "fwcommon/Text.h"

#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <string_view>

namespace fwcli {

namespace {

std::wstring Endpoint(const std::wstring& address, std::uint16_t port, std::uint8_t protocol) {
    std::wstring host = address.empty() ? L"?" : address;
    if (host.find(L':') != std::wstring::npos) {
        host = L"[" + host + L"]";  // IPv6
    }
    if (protocol == 1 || protocol == 58) {
        return host;  // ICMP não tem porta
    }
    return host + L":" + std::to_wstring(port);
}

}  // namespace

std::wstring FormatEvent(const fw::BlockEvent& e) {
    const std::wstring time = fw::LocalTimeText(e.time);
    const std::wstring proto = fw::ProtocolName(e.protocol);
    const bool icmp = e.protocol == 1 || e.protocol == 58;
    const std::wstring app = e.appPath.empty() ? L"(programa desconhecido)" : e.appPath;

    std::wstring what;
    if (e.direction == fw::Direction::Out) {
        what = L"saída   " + proto + L" para " + Endpoint(e.remoteAddress, e.remotePort, e.protocol);
    } else {
        what = L"entrada " + proto + L" de " + Endpoint(e.remoteAddress, e.remotePort, e.protocol) +
               (icmp ? L"" : L" na porta " + std::to_wstring(e.localPort));
    }
    if (icmp) {
        // Nas camadas ALE, o tipo ICMP vem na porta local e o código na remota.
        what += L" (tipo " + std::to_wstring(e.localPort) + L")";
    }
    return time + L"  " + what + L"  " + app;
}

int Events(int argc, wchar_t* argv[]) {
    int last = 50;
    bool follow = false;
    std::wstring dbPath;
    for (int i = 2; i < argc; ++i) {
        const std::wstring_view arg = argv[i];
        if (arg == L"--follow" || arg == L"-f") {
            follow = true;
        } else if (arg == L"--last" && i + 1 < argc) {
            wchar_t* end = nullptr;
            const long v = std::wcstol(argv[++i], &end, 10);
            if (end == argv[i] || *end != L'\0' || v < 0 || v > 100000) {
                std::fwprintf(stderr, L"fw: --last espera um número entre 0 e 100000\n");
                return 1;
            }
            last = static_cast<int>(v);
        } else if (arg == L"--db" && i + 1 < argc) {
            dbPath = argv[++i];
        } else {
            std::fwprintf(stderr, L"fw: opção desconhecida para events: %s\n", argv[i]);
            return 1;
        }
    }

    auto db = OpenDatabase(dbPath);
    if (!db) {
        return 1;
    }

    try {
        std::int64_t lastId = 0;
        const auto recent = db->LoadRecentEvents(last);
        for (const auto& e : recent) {
            std::wprintf(L"%s\n", FormatEvent(e).c_str());
            lastId = e.id;
        }
        if (recent.empty() && !follow) {
            std::wprintf(L"Nenhum bloqueio registrado.\n");
        }
        if (!follow) {
            return 0;
        }
        if (lastId == 0) {
            // Sem histórico exibido: começa do fim, para mostrar só os novos.
            const auto tail = db->LoadRecentEvents(1);
            lastId = tail.empty() ? 0 : tail.back().id;
        }
        std::wprintf(L"-- acompanhando novos bloqueios (Ctrl+C para sair) --\n");
        std::fflush(stdout);
        for (;;) {
            Sleep(1000);
            for (const auto& e : db->LoadEventsAfter(lastId, 1000)) {
                std::wprintf(L"%s\n", FormatEvent(e).c_str());
                lastId = e.id;
            }
            std::fflush(stdout);
        }
    } catch (const fw::DatabaseError& e) {
        std::fwprintf(stderr, L"fw: %s\n", fw::FromUtf8(e.what()).c_str());
        return 1;
    }
}

}  // namespace fwcli
