#include "fwcommon/Protocol.h"

#include "fwcommon/RuleText.h"
#include "fwcommon/Text.h"

#include <windows.h>

#include <stdexcept>

namespace fw {

namespace {

std::string U8(const std::wstring& s) { return ToUtf8(s); }

std::wstring Str(const Json& j, const char* key, bool required = false) {
    const auto it = j.find(key);
    if (it == j.end() || it->is_null()) {
        if (required) {
            throw std::invalid_argument(std::string("missing required field: ") + key);
        }
        return {};
    }
    if (!it->is_string()) {
        throw std::invalid_argument(std::string("field must be a string: ") + key);
    }
    return FromUtf8(it->get<std::string>());
}

bool Bool(const Json& j, const char* key, bool fallback) {
    const auto it = j.find(key);
    if (it == j.end() || it->is_null()) {
        return fallback;
    }
    if (!it->is_boolean()) {
        throw std::invalid_argument(std::string("field must be a boolean: ") + key);
    }
    return it->get<bool>();
}

std::int64_t Int(const Json& j, const char* key, std::int64_t fallback) {
    const auto it = j.find(key);
    if (it == j.end() || it->is_null()) {
        return fallback;
    }
    if (!it->is_number_integer()) {
        throw std::invalid_argument(std::string("field must be an integer: ") + key);
    }
    return it->get<std::int64_t>();
}

}  // namespace

std::wstring PipeName() {
    wchar_t buffer[256] = {};
    const DWORD n = GetEnvironmentVariableW(L"ATFW_PIPE", buffer, 256);
    if (n > 0 && n < 256) {
        return buffer;
    }
    return L"\\\\.\\pipe\\AtfwService";
}

bool PipeNameOverridden() {
    wchar_t buffer[256] = {};
    const DWORD n = GetEnvironmentVariableW(L"ATFW_PIPE", buffer, 256);
    return n > 0 && n < 256;
}

// "lockdown" (bloquear tudo) fica de fora de propósito: só restringe, e uma emergência não pode
// esperar o UAC. Desfazer ("endLockdown") exige administrador, senão um malware o desfaria.
// Liberar tudo é o contrário: ligar ("allowAll") exige; desligar ("endAllowAll") só restringe.
bool IsMutatingCommand(const std::string& cmd) {
    return cmd == "setRuleEnabled" || cmd == "addRule" || cmd == "updateRule" ||
           cmd == "deleteRule" || cmd == "clearEvents" || cmd == "endLockdown" ||
           cmd == "allowAll";
}

Json ToJson(const Rule& r) {
    Json programs = Json::array();
    for (const Program& p : r.programs) {
        programs.push_back({{"kind", U8(ToText(p.kind))},
                            {"path", U8(p.path)},
                            {"serviceName", U8(p.serviceName)},
                            {"sha256", U8(p.sha256)}});
    }
    return {
        {"id", r.id},
        {"builtinKey", U8(r.builtinKey)},
        {"name", U8(r.name)},
        {"description", U8(r.description)},
        {"category", U8(ToText(r.category))},
        {"direction", U8(ToText(r.direction))},
        {"programs", programs},
        {"protocol", U8(ToText(r.protocol))},
        {"remotePorts", U8(FormatPortList(r.remotePorts))},
        {"localPorts", U8(FormatPortList(r.localPorts))},
        {"remoteAddresses", U8(FormatAddressList(r.remoteAddresses))},
        {"icmpTypes", U8(FormatPortList(r.icmpTypes))},
        {"loopbackOnly", r.loopbackOnly},
        {"enabled", r.enabled},
        {"builtin", r.builtin},
        {"createdAt", U8(r.createdAt)},
        {"updatedAt", U8(r.updatedAt)},
    };
}

Rule RuleFromJson(const Json& j) {
    if (!j.is_object()) {
        throw std::invalid_argument("rule must be a JSON object");
    }
    Rule r;
    r.id = Int(j, "id", 0);
    r.builtinKey = Str(j, "builtinKey");
    r.name = Str(j, "name", true);
    r.description = Str(j, "description");
    const std::wstring category = Str(j, "category");
    r.category = category.empty() ? Category::User : ParseCategory(category);
    r.direction = ParseDirection(Str(j, "direction", true));
    r.protocol = ParseProtocol(Str(j, "protocol", true));
    r.remotePorts = ParsePortList(Str(j, "remotePorts"));
    r.localPorts = ParsePortList(Str(j, "localPorts"));
    r.remoteAddresses = ParseAddressList(Str(j, "remoteAddresses"));
    r.icmpTypes = ParsePortList(Str(j, "icmpTypes"));
    r.loopbackOnly = Bool(j, "loopbackOnly", false);
    r.enabled = Bool(j, "enabled", false);
    r.builtin = Bool(j, "builtin", false);
    r.createdAt = Str(j, "createdAt");
    r.updatedAt = Str(j, "updatedAt");

    const auto programs = j.find("programs");
    if (programs != j.end() && !programs->is_null()) {
        if (!programs->is_array()) {
            throw std::invalid_argument("programs must be a list");
        }
        for (const Json& pj : *programs) {
            if (!pj.is_object()) {
                throw std::invalid_argument("program must be a JSON object");
            }
            Program p;
            p.kind = ParseProgramKind(Str(pj, "kind", true));
            p.path = Str(pj, "path");
            p.serviceName = Str(pj, "serviceName");
            p.sha256 = Str(pj, "sha256");
            if (p.kind == ProgramKind::Path && p.path.empty()) {
                throw std::invalid_argument("program of kind path without a path");
            }
            if (p.kind == ProgramKind::Service && p.serviceName.empty()) {
                throw std::invalid_argument("program of kind service without a service name");
            }
            r.programs.push_back(std::move(p));
        }
    }
    if (r.name.empty()) {
        throw std::invalid_argument("the rule needs a name");
    }
    return r;
}

Json ToJson(const BlockEvent& e) {
    return {
        {"id", e.id},
        {"time", U8(e.time)},
        {"direction", U8(ToText(e.direction))},
        {"appPath", U8(e.appPath)},
        {"protocol", e.protocol},
        {"localAddress", U8(e.localAddress)},
        {"localPort", e.localPort},
        {"remoteAddress", U8(e.remoteAddress)},
        {"remotePort", e.remotePort},
        {"layer", U8(e.layer)},
        {"filterId", e.filterId},
        {"denied", e.denied},
    };
}

Json ToJson(const DeniedProgram& d) {
    return {
        {"path", U8(d.path)},
        {"deniedAt", U8(d.deniedAt)},
        {"lastBlockedAt", U8(d.lastBlockedAt)},
        {"blockedSince", d.blockedSince},
    };
}

DeniedProgram DeniedFromJson(const Json& j) {
    if (!j.is_object()) {
        throw std::invalid_argument("denied program must be a JSON object");
    }
    DeniedProgram d;
    d.path = Str(j, "path", true);
    d.deniedAt = Str(j, "deniedAt");
    d.lastBlockedAt = Str(j, "lastBlockedAt");
    d.blockedSince = Int(j, "blockedSince", 0);
    return d;
}

BlockEvent EventFromJson(const Json& j) {
    if (!j.is_object()) {
        throw std::invalid_argument("event must be a JSON object");
    }
    BlockEvent e;
    e.id = Int(j, "id", 0);
    e.time = Str(j, "time");
    e.direction = ParseDirection(Str(j, "direction", true));
    e.appPath = Str(j, "appPath");
    e.protocol = static_cast<std::uint8_t>(Int(j, "protocol", 0));
    e.localAddress = Str(j, "localAddress");
    e.localPort = static_cast<std::uint16_t>(Int(j, "localPort", 0));
    e.remoteAddress = Str(j, "remoteAddress");
    e.remotePort = static_cast<std::uint16_t>(Int(j, "remotePort", 0));
    e.layer = Str(j, "layer");
    const auto it = j.find("filterId");
    e.filterId = (it != j.end() && it->is_number_unsigned()) ? it->get<std::uint64_t>() : 0;
    const auto denied = j.find("denied");
    e.denied = denied != j.end() && denied->is_boolean() && denied->get<bool>();
    return e;
}

}  // namespace fw
