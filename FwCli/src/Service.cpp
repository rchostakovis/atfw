// Comunicação com o FwService e comandos que alteram regras (SPEC 9.1).

#include "Commands.h"

#include "fwcommon/RuleText.h"
#include "fwcommon/Text.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <string_view>

namespace fwcli {

namespace {

int g_lastExitCode = 0;

std::wstring Lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return s;
}

bool IsNumber(std::wstring_view s) {
    return !s.empty() && s.size() < 18 &&
           std::all_of(s.begin(), s.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
}

// id da regra a partir de "<id>" ou "<nome>" (nome exato, sem diferenciar maiúsculas).
std::optional<std::int64_t> ResolveRule(fw::PipeClient& client, const std::wstring& arg) {
    if (IsNumber(arg)) {
        return std::stoll(arg);
    }
    auto result = CallService(client, "listRules", {{"all", true}});
    if (!result) {
        return std::nullopt;
    }
    std::vector<fw::Rule> matches;
    for (const auto& j : *result) {
        fw::Rule r = fw::RuleFromJson(j);
        if (Lower(r.name) == Lower(arg)) {
            matches.push_back(std::move(r));
        }
    }
    if (matches.empty()) {
        std::fwprintf(stderr, L"fw: nenhuma regra chamada \"%s\" (veja: fw list --all)\n",
                      arg.c_str());
        g_lastExitCode = 1;
        return std::nullopt;
    }
    if (matches.size() > 1) {
        std::fwprintf(stderr, L"fw: mais de uma regra chamada \"%s\"; use o id:\n", arg.c_str());
        for (const auto& r : matches) {
            std::fwprintf(stderr, L"  %lld\n", static_cast<long long>(r.id));
        }
        g_lastExitCode = 1;
        return std::nullopt;
    }
    return matches.front().id;
}

void PrintRuleLine(const wchar_t* verb, const fw::Json& result) {
    const fw::Rule r = fw::RuleFromJson(result.at("rule"));
    std::wprintf(L"Regra %lld \"%s\" %s.\n", static_cast<long long>(r.id), r.name.c_str(), verb);
    for (const auto& p : result.value("undenied", fw::Json::array())) {
        if (p.is_string()) {
            std::wprintf(L"Retirado da lista de negados: %s\n",
                         fw::FromUtf8(p.get<std::string>()).c_str());
        }
    }
    PrintWarnings(result);
}

}  // namespace

std::optional<fw::Json> CallService(fw::PipeClient& client, const std::string& cmd,
                                    const fw::Json& args) {
    try {
        g_lastExitCode = 0;
        return client.Request(cmd, args);
    } catch (const fw::ServiceError& e) {
        std::fwprintf(stderr, L"fw: %s\n", fw::FromUtf8(e.what()).c_str());
        if (e.Code() == "forbidden") {
            std::fwprintf(stderr,
                          L"fw: abra o prompt com \"Executar como administrador\" e repita.\n");
            g_lastExitCode = 2;
        } else if (e.Code() == "unavailable") {
            std::fwprintf(stderr,
                          L"fw: para instalar e iniciar: FwService.exe install (como "
                          L"administrador).\n");
            g_lastExitCode = 3;
        } else {
            g_lastExitCode = 1;
        }
        return std::nullopt;
    } catch (const std::invalid_argument& e) {
        std::fwprintf(stderr, L"fw: resposta inválida do serviço: %s\n",
                      fw::FromUtf8(e.what()).c_str());
        g_lastExitCode = 1;
        return std::nullopt;
    }
}

int LastServiceExitCode() { return g_lastExitCode == 0 ? 1 : g_lastExitCode; }

void PrintWarnings(const fw::Json& result) {
    const auto it = result.find("warnings");
    if (it == result.end() || !it->is_array()) {
        return;
    }
    for (const auto& w : *it) {
        if (w.is_string()) {
            std::wprintf(L"aviso: %s\n", fw::FromUtf8(w.get<std::string>()).c_str());
        }
    }
}

int Status(int, wchar_t*[]) {
    fw::PipeClient client;
    std::optional<fw::Json> s;
    try {
        client.Connect();
        s = CallService(client, "status");
    } catch (const fw::ServiceError& e) {
        if (e.Code() != "unavailable") {
            std::fwprintf(stderr, L"fw: %s\n", fw::FromUtf8(e.what()).c_str());
            return 1;
        }
        // Pipe inexistente: o Gerenciador de Serviços diz se está instalado.
        SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
        SC_HANDLE svc = scm ? OpenServiceW(scm, L"FwService", SERVICE_QUERY_STATUS) : nullptr;
        SERVICE_STATUS st{};
        if (svc == nullptr) {
            std::wprintf(L"Serviço: não instalado (FwService.exe install, como administrador)\n");
        } else if (QueryServiceStatus(svc, &st)) {
            const wchar_t* state = st.dwCurrentState == SERVICE_STOPPED         ? L"parado"
                                   : st.dwCurrentState == SERVICE_START_PENDING ? L"iniciando"
                                   : st.dwCurrentState == SERVICE_STOP_PENDING  ? L"parando"
                                   : st.dwCurrentState == SERVICE_RUNNING
                                       ? L"rodando, mas o pipe não responde"
                                       : L"estado desconhecido";
            std::wprintf(L"Serviço: instalado, %s\n", state);
            std::wprintf(L"A rede NÃO está protegida pelo firewall.\n");
        }
        if (svc) CloseServiceHandle(svc);
        if (scm) CloseServiceHandle(scm);
        return 3;
    }
    if (!s) {
        return LastServiceExitCode();
    }
    const auto u = [&](const char* k) { return fw::FromUtf8(s->value(k, std::string())); };
    std::wprintf(L"Serviço: rodando (versão %s, desde %s)\n", u("version").c_str(),
                 fw::LocalTimeText(u("startedAt")).c_str());
    std::wprintf(L"Regras: %lld ativas de %lld\n",
                 static_cast<long long>(s->value("rulesEnabled", 0)),
                 static_cast<long long>(s->value("rulesTotal", 0)));
    if (s->value("wfp", false)) {
        std::wprintf(L"Filtros WFP: %lld de bloqueio + %lld de permissão (sessão %s)\n",
                     static_cast<long long>(s->value("blockFilters", 0)),
                     static_cast<long long>(s->value("permitFilters", 0)), u("session").c_str());
    } else {
        std::wprintf(L"Filtros WFP: nenhum (serviço em modo de teste sem WFP)\n");
    }
    std::wprintf(L"Bloqueios registrados: %lld\n", static_cast<long long>(s->value("events", 0)));
    PrintWarnings(*s);
    return 0;
}

int Enable(int argc, wchar_t* argv[], bool enabled) {
    if (argc != 3) {
        std::fwprintf(stderr, L"Uso: fw %s <id|nome>\n", enabled ? L"enable" : L"disable");
        return 1;
    }
    fw::PipeClient client;
    const auto id = ResolveRule(client, argv[2]);
    if (!id) {
        return LastServiceExitCode();
    }
    const auto result = CallService(client, "setRuleEnabled", {{"id", *id}, {"enabled", enabled}});
    if (!result) {
        return LastServiceExitCode();
    }
    const fw::Rule r = fw::RuleFromJson(result->at("rule"));
    if (!enabled && r.category == fw::Category::System) {
        std::wprintf(L"ATENÇÃO: \"%s\" é uma regra de sistema; desativá-la pode cortar a rede.\n",
                     r.name.c_str());
    }
    PrintRuleLine(enabled ? L"ativada" : L"desativada", *result);
    return 0;
}

int Delete(int argc, wchar_t* argv[]) {
    if (argc != 3) {
        std::fwprintf(stderr, L"Uso: fw delete <id|nome>\n");
        return 1;
    }
    fw::PipeClient client;
    const auto id = ResolveRule(client, argv[2]);
    if (!id) {
        return LastServiceExitCode();
    }
    if (!CallService(client, "deleteRule", {{"id", *id}})) {
        return LastServiceExitCode();
    }
    std::wprintf(L"Regra %lld excluída.\n", static_cast<long long>(*id));
    return 0;
}

// fw allow <programa> <protocolo> <portas> [--in] [--remote <ips>] [--name <nome>]
int Allow(int argc, wchar_t* argv[]) {
    const auto usage = [] {
        std::fwprintf(stderr,
                      L"Uso: fw allow <programa> <protocolo> <portas> [--in] [--remote <ips>] "
                      L"[--name <nome>]\n"
                      L"  programa:  caminho do .exe, svc:<serviço>, system, ou any\n"
                      L"  protocolo: tcp, udp, tcp_udp, icmp, icmpv6, any\n"
                      L"  portas:    80 | 80,443 | 1024-65535 | any   (ICMP: tipos)\n"
                      L"             saída: porta remota; com --in: porta local\n"
                      L"  --remote:  10.0.0.0/8,192.168.1.10 (padrão: qualquer)\n");
        return 1;
    };
    if (argc < 5) {
        return usage();
    }

    fw::Rule rule;
    rule.category = fw::Category::User;
    rule.direction = fw::Direction::Out;
    rule.enabled = true;
    std::wstring name;

    try {
        for (int i = 5; i < argc; ++i) {
            const std::wstring_view arg = argv[i];
            if (arg == L"--in") {
                rule.direction = fw::Direction::In;
            } else if (arg == L"--remote" && i + 1 < argc) {
                rule.remoteAddresses = fw::ParseAddressList(argv[++i]);
            } else if (arg == L"--name" && i + 1 < argc) {
                name = argv[++i];
            } else {
                return usage();
            }
        }

        // Programa.
        const std::wstring program = argv[2];
        const std::wstring lower = Lower(program);
        std::wstring label;
        if (lower == L"any" || lower == L"qualquer") {
            rule.programs = {fw::Program::AnyProgram()};
            label = L"Qualquer programa";
            std::wprintf(L"aviso: regra para QUALQUER programa (desencorajado; SPEC 2.2)\n");
        } else if (lower == L"system") {
            rule.programs = {fw::Program::SystemProcess()};
            label = L"System";
        } else if (lower.starts_with(L"svc:") || lower.starts_with(L"service:")) {
            const std::wstring svc = program.substr(program.find(L':') + 1);
            if (svc.empty()) {
                return usage();
            }
            rule.programs = {fw::Program::FromService(svc)};
            label = L"Serviço " + svc;
        } else {
            wchar_t full[MAX_PATH] = {};
            if (GetFullPathNameW(program.c_str(), MAX_PATH, full, nullptr) == 0 ||
                !fw::FileExists(full)) {
                std::fwprintf(stderr, L"fw: programa não encontrado: %s\n", program.c_str());
                return 1;
            }
            rule.programs = {fw::Program::FromPath(full)};
            const std::wstring f = full;
            label = f.substr(f.find_last_of(L'\\') + 1);
        }

        // Protocolo e portas.
        rule.protocol = fw::ParseProtocol(Lower(argv[3]));
        const std::wstring ports = Lower(argv[4]);
        const bool anyPort = ports == L"any" || ports == L"*" || ports == L"qualquer";
        const auto list = anyPort ? std::vector<fw::PortRange>{} : fw::ParsePortList(ports);
        if (rule.protocol == fw::Protocol::Icmp || rule.protocol == fw::Protocol::IcmpV6) {
            rule.icmpTypes = list;
        } else if (!list.empty()) {
            (rule.direction == fw::Direction::Out ? rule.remotePorts : rule.localPorts) = list;
        }

        rule.name = !name.empty() ? name
                                  : label + L" " + fw::ToText(rule.protocol) + L" " +
                                        (anyPort ? L"any" : fw::FormatPortList(list)) +
                                        (rule.direction == fw::Direction::In ? L" (entrada)"
                                                                             : L"");
    } catch (const std::invalid_argument& e) {
        std::fwprintf(stderr, L"fw: %s\n", fw::FromUtf8(e.what()).c_str());
        return 1;
    }

    fw::PipeClient client;
    const auto result = CallService(client, "addRule", {{"rule", fw::ToJson(rule)}});
    if (!result) {
        return LastServiceExitCode();
    }
    PrintRuleLine(L"criada e ativada", *result);
    return 0;
}

}  // namespace fwcli
