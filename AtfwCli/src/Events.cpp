// atfw events [--last N] [--follow] (SPEC 9.1) e formatação de bloqueios.
// Via serviço; com --db, lê o banco diretamente.

#include "Commands.h"

#include "fwcommon/Protocol.h"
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

int EventsFromDatabase(const std::wstring& dbPath, int last, bool follow) {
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
            std::wprintf(L"No blocks logged.\n");
        }
        if (!follow) {
            return 0;
        }
        if (lastId == 0) {
            const auto tail = db->LoadRecentEvents(1);
            lastId = tail.empty() ? 0 : tail.back().id;
        }
        std::wprintf(L"-- watching for new blocks (Ctrl+C to quit) --\n");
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
        std::fwprintf(stderr, L"atfw: %s\n", fw::FromUtf8(e.what()).c_str());
        return 1;
    }
}

}  // namespace

std::wstring FormatEvent(const fw::BlockEvent& e) {
    const std::wstring time = fw::LocalTimeText(e.time);
    const std::wstring proto = fw::ProtocolName(e.protocol);
    const bool icmp = e.protocol == 1 || e.protocol == 58;
    const std::wstring app = e.appPath.empty() ? L"(unknown program)" : e.appPath;

    std::wstring what;
    if (e.direction == fw::Direction::Out) {
        what = L"out " + proto + L" to " + Endpoint(e.remoteAddress, e.remotePort, e.protocol);
    } else {
        what = L"in  " + proto + L" from " + Endpoint(e.remoteAddress, e.remotePort, e.protocol) +
               (icmp ? L"" : L" on port " + std::to_wstring(e.localPort));
    }
    if (icmp) {
        // Nas camadas ALE, o tipo ICMP vem na porta local e o código na remota.
        what += L" (type " + std::to_wstring(e.localPort) + L")";
    }
    return time + L"  " + what + L"  " + app + (e.denied ? L"  [denied]" : L"");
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
                std::fwprintf(stderr, L"atfw: --last expects a number between 0 and 100000\n");
                return 1;
            }
            last = static_cast<int>(v);
        } else if (arg == L"--db" && i + 1 < argc) {
            dbPath = argv[++i];
        } else {
            std::fwprintf(stderr, L"atfw: unknown option for events: %s\n", argv[i]);
            return 1;
        }
    }

    if (!dbPath.empty()) {
        return EventsFromDatabase(dbPath, last, follow);
    }

    fw::PipeClient client;
    const auto recent = CallService(client, "listEvents", {{"last", last}});
    if (!recent) {
        return LastServiceExitCode();
    }
    try {
        for (const auto& j : *recent) {
            std::wprintf(L"%s\n", FormatEvent(fw::EventFromJson(j)).c_str());
        }
        if (recent->empty() && !follow) {
            std::wprintf(L"No blocks logged.\n");
        }
        if (!follow) {
            return 0;
        }
        if (!CallService(client, "subscribeEvents")) {
            return LastServiceExitCode();
        }
        std::wprintf(L"-- watching for new blocks (Ctrl+C to quit) --\n");
        std::fflush(stdout);
        while (auto message = client.ReadMessage()) {
            if (message->contains("event")) {
                std::wprintf(L"%s\n", FormatEvent(fw::EventFromJson((*message)["event"])).c_str());
            } else if (message->contains("dropped")) {
                std::wprintf(L"-- %lld blocks not shown (overflow) --\n",
                             static_cast<long long>(message->value("dropped", 0)));
            }
            std::fflush(stdout);
        }
        std::fwprintf(stderr, L"atfw: the service closed the connection\n");
        return 1;
    } catch (const fw::ServiceError& e) {
        std::fwprintf(stderr, L"atfw: %s\n", fw::FromUtf8(e.what()).c_str());
        return 1;
    } catch (const std::invalid_argument& e) {
        std::fwprintf(stderr, L"atfw: invalid response from the service: %s\n",
                      fw::FromUtf8(e.what()).c_str());
        return 1;
    }
}

}  // namespace fwcli
