// fw detect (SPEC 7.2, 9.1): o serviço procura navegadores e clientes instalados e atualiza
// os programas das regras padrão.

#include "Commands.h"

#include "fwcommon/DefaultRules.h"
#include "fwcommon/RuleText.h"
#include "fwcommon/Text.h"

#include <cstdio>

namespace fwcli {

namespace {

std::vector<std::wstring> StringList(const fw::Json& j) {
    std::vector<std::wstring> out;
    if (j.is_array()) {
        for (const auto& s : j) {
            if (s.is_string()) out.push_back(fw::FromUtf8(s.get<std::string>()));
        }
    }
    return out;
}

}  // namespace

int Detect(int argc, wchar_t* argv[]) {
    if (argc > 2) {
        std::fwprintf(stderr, L"fw: opção desconhecida para detect: %s\n", argv[2]);
        return 1;
    }
    fw::PipeClient client;
    const auto result = CallService(client, "detectPrograms");
    if (!result) {
        return LastServiceExitCode();
    }

    const auto profiles = StringList(result->value("profiles", fw::Json::array()));
    std::wprintf(L"Perfis de usuário verificados: %zu\n", profiles.size());
    for (const auto& p : profiles) {
        std::wprintf(L"  %s\n", p.c_str());
    }

    const fw::Json found = result->value("found", fw::Json::object());
    for (fw::ProgramGroup group : fw::kProgramGroups) {
        const auto paths = StringList(found.value(fw::ProgramGroupKey(group), fw::Json::array()));
        if (paths.empty()) {
            std::wprintf(L"\n%s: nenhum encontrado\n", fw::ProgramGroupLabel(group));
            continue;
        }
        std::wprintf(L"\n%s (%zu):\n", fw::ProgramGroupLabel(group), paths.size());
        for (const auto& p : paths) {
            std::wprintf(L"  %s\n", p.c_str());
        }
    }

    std::wprintf(L"\nRegras:\n");
    for (const auto& entry : result->value("rules", fw::Json::array())) {
        const fw::Rule rule = fw::RuleFromJson(entry.at("rule"));
        const auto added = StringList(entry.value("added", fw::Json::array()));
        const auto removed = StringList(entry.value("removed", fw::Json::array()));
        std::wstring state;
        if (rule.programs.empty()) {
            state = L"nenhum programa (regra sem efeito)";
        } else if (added.empty() && removed.empty()) {
            state = std::to_wstring(rule.programs.size()) + L" programa(s), sem alteração";
        } else {
            state = std::to_wstring(rule.programs.size()) + L" programa(s), atualizada";
        }
        std::wprintf(L"  %3lld %s %-14s %s\n", static_cast<long long>(rule.id),
                     rule.enabled ? L"[x]" : L"[ ]", rule.name.c_str(), state.c_str());
        for (const auto& p : added) {
            std::wprintf(L"        + %s\n", p.c_str());
        }
        for (const auto& p : removed) {
            std::wprintf(L"        - %s (não existe mais)\n", p.c_str());
        }
    }
    std::wprintf(L"\n");
    PrintWarnings(*result);
    return 0;
}

}  // namespace fwcli
