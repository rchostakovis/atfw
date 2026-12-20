// atfw list (SPEC 9.1): via serviço; com --db, lê o banco diretamente.

#include "Commands.h"

#include "fwcommon/RuleText.h"
#include "fwcommon/Text.h"

#include <cstdio>
#include <string_view>

namespace fwcli {

namespace {

const wchar_t* CategoryTitle(fw::Category c) {
    switch (c) {
        case fw::Category::System:
            return L"System";
        case fw::Category::Default:
            return L"Default";
        case fw::Category::Catalog:
            return L"Catalog";
        case fw::Category::User:
            return L"User";
    }
    return L"?";
}

const wchar_t* DirectionText(fw::Direction d) {
    switch (d) {
        case fw::Direction::Out:
            return L"out";
        case fw::Direction::In:
            return L"in";
        case fw::Direction::Both:
            return L"both";
    }
    return L"?";
}

}  // namespace

std::optional<fw::Database> OpenDatabase(const std::wstring& path) {
    const std::wstring file = path.empty() ? fw::DefaultDatabasePath() : path;
    try {
        fw::Database db = fw::Database::Open(file);
        if (db.WasCreated()) {
            std::wprintf(L"Database created with the default rules: %s\n\n", file.c_str());
        }
        return db;
    } catch (const fw::DatabaseError& e) {
        std::fwprintf(stderr, L"atfw: database %s: %s\n", file.c_str(), fw::FromUtf8(e.what()).c_str());
        if (path.empty()) {
            std::fwprintf(stderr, L"atfw: the default database requires an administrator prompt.\n");
        }
        return std::nullopt;
    }
}

void PrintRules(const std::vector<fw::Rule>& rules, bool all) {
    bool first = true;
    fw::Category current{};
    for (const fw::Rule& r : rules) {
        if (first || r.category != current) {
            std::wprintf(L"%s%s\n", first ? L"" : L"\n", CategoryTitle(r.category));
            current = r.category;
            first = false;
        }
        std::wstring ports;
        if (!r.remotePorts.empty()) {
            ports += L" remote " + fw::FormatPortList(r.remotePorts);
        }
        if (!r.localPorts.empty()) {
            ports += L" local " + fw::FormatPortList(r.localPorts);
        }
        if (!r.icmpTypes.empty()) {
            ports += L" types " + fw::FormatPortList(r.icmpTypes);
        }
        if (!r.remoteAddresses.empty()) {
            ports += L" to " + fw::FormatAddressList(r.remoteAddresses);
        }
        if (r.loopbackOnly) {
            ports += L" (loopback)";
        }
        std::wprintf(L"  %3lld %s %-26s %-8s %-8s%s\n", static_cast<long long>(r.id),
                     r.enabled ? L"[x]" : L"[ ]", r.name.c_str(), DirectionText(r.direction),
                     fw::ToText(r.protocol), ports.c_str());
        if (r.programs.empty()) {
            std::wprintf(L"        programs: (none; rule has no effect)\n");
        }
        for (const fw::Program& p : r.programs) {
            if (p.kind == fw::ProgramKind::Path && !p.sha256.empty()) {
                std::wprintf(L"        program: %s  (sha256 %s...)\n", fw::Describe(p).c_str(),
                             p.sha256.substr(0, 12).c_str());
            } else if (p.kind != fw::ProgramKind::Any) {
                std::wprintf(L"        program: %s\n", fw::Describe(p).c_str());
            }
        }
    }
    if (rules.empty()) {
        std::wprintf(all ? L"No rules.\n" : L"No enabled rules (use --all).\n");
    }
}

int List(int argc, wchar_t* argv[]) {
    bool all = false;
    std::wstring dbPath;
    for (int i = 2; i < argc; ++i) {
        const std::wstring_view arg = argv[i];
        if (arg == L"--all") {
            all = true;
        } else if (arg == L"--db" && i + 1 < argc) {
            dbPath = argv[++i];
        } else {
            std::fwprintf(stderr, L"atfw: unknown option for list: %s\n", argv[i]);
            return 1;
        }
    }

    std::vector<fw::Rule> rules;
    if (!dbPath.empty()) {
        auto db = OpenDatabase(dbPath);
        if (!db) {
            return 1;
        }
        try {
            rules = db->LoadRules(!all);
        } catch (const fw::DatabaseError& e) {
            std::fwprintf(stderr, L"atfw: %s\n", fw::FromUtf8(e.what()).c_str());
            return 1;
        }
    } else {
        fw::PipeClient client;
        const auto result = CallService(client, "listRules", {{"all", all}});
        if (!result) {
            return LastServiceExitCode();
        }
        try {
            for (const auto& j : *result) {
                rules.push_back(fw::RuleFromJson(j));
            }
        } catch (const std::invalid_argument& e) {
            std::fwprintf(stderr, L"atfw: invalid response from the service: %s\n",
                          fw::FromUtf8(e.what()).c_str());
            return 1;
        }
    }
    PrintRules(rules, all);
    return 0;
}

}  // namespace fwcli
