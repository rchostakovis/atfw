#include "fwcommon/DefaultRules.h"

#include "fwcommon/Text.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <iterator>
#include <utility>

namespace fw {

namespace {

using P = PortRange;

// Instalações por máquina. Um componente "*" casa com qualquer subpasta (ex.: a pasta com a
// versão do Opera); o caminho real muda a cada atualização e `fw detect` acompanha.
std::vector<const wchar_t*> MachineCandidates(ProgramGroup group) {
    switch (group) {
        case ProgramGroup::Browsers:
            return {
                L"%ProgramFiles(x86)%\\Microsoft\\Edge\\Application\\msedge.exe",
                L"%ProgramFiles%\\Microsoft\\Edge\\Application\\msedge.exe",
                L"%ProgramFiles%\\Google\\Chrome\\Application\\chrome.exe",
                L"%ProgramFiles(x86)%\\Google\\Chrome\\Application\\chrome.exe",
                L"%ProgramFiles%\\Mozilla Firefox\\firefox.exe",
                L"%ProgramFiles(x86)%\\Mozilla Firefox\\firefox.exe",
                L"%ProgramFiles%\\BraveSoftware\\Brave-Browser\\Application\\brave.exe",
                L"%ProgramFiles(x86)%\\BraveSoftware\\Brave-Browser\\Application\\brave.exe",
                L"%ProgramFiles%\\Opera\\*\\opera.exe",
                L"%ProgramFiles(x86)%\\Opera\\*\\opera.exe",
                L"%ProgramFiles%\\Vivaldi\\Application\\vivaldi.exe",
            };
        case ProgramGroup::SshClients:
            return {
                L"%SystemRoot%\\System32\\OpenSSH\\ssh.exe",
                L"%SystemRoot%\\System32\\OpenSSH\\scp.exe",
                L"%SystemRoot%\\System32\\OpenSSH\\sftp.exe",
                L"%ProgramFiles%\\PuTTY\\putty.exe",
                L"%ProgramFiles%\\PuTTY\\psftp.exe",
                L"%ProgramFiles%\\PuTTY\\plink.exe",
                L"%ProgramFiles(x86)%\\PuTTY\\putty.exe",
                L"%ProgramFiles(x86)%\\PuTTY\\psftp.exe",
                L"%ProgramFiles(x86)%\\PuTTY\\plink.exe",
            };
        case ProgramGroup::FtpClients:
            return {
                L"%ProgramFiles%\\FileZilla FTP Client\\filezilla.exe",
                L"%ProgramFiles(x86)%\\FileZilla FTP Client\\filezilla.exe",
                L"%ProgramFiles%\\WinSCP\\WinSCP.exe",
                L"%ProgramFiles(x86)%\\WinSCP\\WinSCP.exe",
            };
        case ProgramGroup::EmailClients:
            return {
                L"%ProgramFiles%\\Mozilla Thunderbird\\thunderbird.exe",
                L"%ProgramFiles(x86)%\\Mozilla Thunderbird\\thunderbird.exe",
                L"%ProgramFiles%\\Microsoft Office\\root\\Office16\\OUTLOOK.EXE",
                L"%ProgramFiles(x86)%\\Microsoft Office\\root\\Office16\\OUTLOOK.EXE",
            };
    }
    return {};
}

// Instalações por usuário, relativas à pasta do perfil.
std::vector<const wchar_t*> ProfileCandidates(ProgramGroup group) {
    switch (group) {
        case ProgramGroup::Browsers:
            return {
                L"AppData\\Local\\Google\\Chrome\\Application\\chrome.exe",
                L"AppData\\Local\\BraveSoftware\\Brave-Browser\\Application\\brave.exe",
                L"AppData\\Local\\Mozilla Firefox\\firefox.exe",
                L"AppData\\Local\\Programs\\Opera\\*\\opera.exe",
                L"AppData\\Local\\Vivaldi\\Application\\vivaldi.exe",
            };
        case ProgramGroup::SshClients:
            return {
                L"AppData\\Local\\Programs\\PuTTY\\putty.exe",
            };
        case ProgramGroup::FtpClients:
            return {
                L"AppData\\Local\\Programs\\FileZilla FTP Client\\filezilla.exe",
                L"AppData\\Local\\Programs\\WinSCP\\WinSCP.exe",
            };
        case ProgramGroup::EmailClients:
            return {
                L"AppData\\Local\\Mozilla Thunderbird\\thunderbird.exe",
            };
    }
    return {};
}

std::wstring Lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return s;
}

bool DirectoryExists(const std::wstring& path) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

// Valor de texto do registro (REG_SZ/REG_EXPAND_SZ, já expandido). Vazio se não houver.
std::wstring RegString(HKEY root, const std::wstring& subkey, const wchar_t* value, REGSAM view) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, KEY_QUERY_VALUE | view, &key) != ERROR_SUCCESS) {
        return {};
    }
    std::wstring out;
    DWORD bytes = 0;
    const DWORD flags = RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ;
    if (RegGetValueW(key, nullptr, value, flags, nullptr, nullptr, &bytes) == ERROR_SUCCESS &&
        bytes >= sizeof(wchar_t)) {
        out.resize(bytes / sizeof(wchar_t));
        if (RegGetValueW(key, nullptr, value, flags, nullptr, out.data(), &bytes) ==
            ERROR_SUCCESS) {
            out.resize(wcsnlen(out.c_str(), out.size()));
        } else {
            out.clear();
        }
    }
    RegCloseKey(key);
    return out;
}

// Caminhos que existem para um candidato, resolvendo um único componente "*".
void ResolveCandidate(const std::wstring& candidate, std::vector<std::wstring>& out) {
    const std::wstring path = ExpandEnv(candidate);
    if (path.find(L'%') != std::wstring::npos) {
        return;  // variável inexistente (ex.: %ProgramFiles(x86)% em 32 bits)
    }
    const size_t star = path.find(L"\\*\\");
    if (star == std::wstring::npos) {
        if (FileExists(path)) {
            out.push_back(path);
        }
        return;
    }
    const std::wstring base = path.substr(0, star);
    const std::wstring rest = path.substr(star + 2);  // "\opera.exe"
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileExW((base + L"\\*").c_str(), FindExInfoBasic, &data,
                                   FindExSearchLimitToDirectories, nullptr, 0);
    if (find == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        const std::wstring name = data.cFileName;
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || name == L"." ||
            name == L"..") {
            continue;
        }
        const std::wstring full = base + L"\\" + name + rest;
        if (FileExists(full)) {
            out.push_back(full);
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

std::vector<Program> Programs(ProgramGroup group) {
    std::vector<Program> programs;
    for (const std::wstring& path : DetectInstalledPrograms(group)) {
        programs.push_back(Program::FromPath(path));
    }
    return programs;
}

Rule Make(const wchar_t* key, const wchar_t* name, const wchar_t* description, Category category,
          Direction direction, std::vector<Program> programs, Protocol protocol) {
    Rule r;
    r.builtinKey = key;
    r.name = name;
    r.description = description;
    r.category = category;
    r.direction = direction;
    r.programs = std::move(programs);
    r.protocol = protocol;
    r.builtin = true;
    r.enabled = category != Category::Catalog;
    return r;
}

}  // namespace

const char* ProgramGroupKey(ProgramGroup group) {
    switch (group) {
        case ProgramGroup::Browsers: return "browsers";
        case ProgramGroup::SshClients: return "ssh";
        case ProgramGroup::FtpClients: return "ftp";
        case ProgramGroup::EmailClients: return "email";
    }
    return "";
}

const wchar_t* ProgramGroupLabel(ProgramGroup group) {
    switch (group) {
        case ProgramGroup::Browsers: return L"Navegadores";
        case ProgramGroup::SshClients: return L"Clientes SSH";
        case ProgramGroup::FtpClients: return L"Clientes FTP";
        case ProgramGroup::EmailClients: return L"Clientes de e-mail";
    }
    return L"";
}

std::optional<ProgramGroup> GroupForBuiltinRule(const std::wstring& builtinKey) {
    if (builtinKey == L"http" || builtinKey == L"https") return ProgramGroup::Browsers;
    if (builtinKey == L"ssh") return ProgramGroup::SshClients;
    if (builtinKey == L"ftp") return ProgramGroup::FtpClients;
    if (builtinKey == L"email") return ProgramGroup::EmailClients;
    return std::nullopt;
}

std::vector<std::wstring> UserProfileDirs() {
    static const wchar_t* kList =
        L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList";
    std::vector<std::wstring> dirs;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kList, 0, KEY_READ | KEY_WOW64_64KEY, &key) !=
        ERROR_SUCCESS) {
        return dirs;
    }
    wchar_t sid[256];
    for (DWORD i = 0;; ++i) {
        DWORD len = static_cast<DWORD>(std::size(sid));
        const LSTATUS st = RegEnumKeyExW(key, i, sid, &len, nullptr, nullptr, nullptr, nullptr);
        if (st != ERROR_SUCCESS) {
            break;  // ERROR_NO_MORE_ITEMS
        }
        const std::wstring name = sid;
        if (name == L"S-1-5-18" || name == L"S-1-5-19" || name == L"S-1-5-20") {
            continue;  // SYSTEM, LocalService, NetworkService
        }
        std::wstring dir = RegString(HKEY_LOCAL_MACHINE, std::wstring(kList) + L"\\" + name,
                                     L"ProfileImagePath", KEY_WOW64_64KEY);
        while (!dir.empty() && dir.back() == L'\\') {
            dir.pop_back();
        }
        if (!dir.empty() && DirectoryExists(dir)) {
            const std::wstring lower = Lower(dir);
            const bool dup = std::any_of(dirs.begin(), dirs.end(), [&](const std::wstring& d) {
                return Lower(d) == lower;
            });
            if (!dup) {
                dirs.push_back(dir);
            }
        }
    }
    RegCloseKey(key);
    return dirs;
}

std::vector<std::wstring> CandidatePaths(ProgramGroup group,
                                         const std::vector<std::wstring>& profileDirs) {
    std::vector<std::wstring> out;
    for (const wchar_t* c : MachineCandidates(group)) {
        out.emplace_back(c);
    }
    for (const std::wstring& dir : profileDirs) {
        for (const wchar_t* c : ProfileCandidates(group)) {
            out.push_back(dir + L"\\" + c);
        }
    }
    return out;
}

std::vector<std::wstring> AppPathNames(ProgramGroup group) {
    switch (group) {
        case ProgramGroup::Browsers:
            return {L"msedge.exe", L"chrome.exe", L"firefox.exe", L"brave.exe", L"vivaldi.exe"};
        case ProgramGroup::SshClients:
            return {L"putty.exe", L"plink.exe", L"psftp.exe"};
        case ProgramGroup::FtpClients:
            return {L"filezilla.exe", L"WinSCP.exe"};
        case ProgramGroup::EmailClients:
            return {L"thunderbird.exe", L"OUTLOOK.EXE"};
    }
    return {};
}

std::vector<std::wstring> DetectInstalledPrograms(ProgramGroup group) {
    return DetectInstalledPrograms(group, UserProfileDirs());
}

std::vector<std::wstring> DetectInstalledPrograms(ProgramGroup group,
                                                  const std::vector<std::wstring>& profileDirs) {
    std::vector<std::wstring> paths;
    for (const std::wstring& candidate : CandidatePaths(group, profileDirs)) {
        ResolveCandidate(candidate, paths);
    }

    // App Paths: instalações em pastas fora do padrão. Visões de 64 e de 32 bits do registro.
    for (const std::wstring& exe : AppPathNames(group)) {
        const std::wstring subkey =
            L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + exe;
        for (REGSAM view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
            std::wstring path = RegString(HKEY_LOCAL_MACHINE, subkey, nullptr, view);
            if (path.size() >= 2 && path.front() == L'"') {
                const size_t close = path.find(L'"', 1);
                path = path.substr(1, close == std::wstring::npos ? std::wstring::npos : close - 1);
            }
            path = ExpandEnv(path);
            // Só se o arquivo tiver o nome esperado (evita entradas que apontam para atalhos).
            const size_t slash = path.find_last_of(L'\\');
            if (slash != std::wstring::npos && Lower(path.substr(slash + 1)) == Lower(exe) &&
                FileExists(path)) {
                paths.push_back(path);
            }
        }
    }

    std::vector<std::wstring> found;
    std::vector<std::wstring> seen;  // em minúsculas
    for (std::wstring& path : paths) {
        const std::wstring key = Lower(path);
        if (std::find(seen.begin(), seen.end(), key) == seen.end()) {
            seen.push_back(key);
            found.push_back(std::move(path));
        }
    }
    return found;
}

bool IsUnderProfile(const std::wstring& path, const std::vector<std::wstring>& profileDirs) {
    const std::wstring lower = Lower(ExpandEnv(path));
    for (const std::wstring& dir : profileDirs) {
        const std::wstring prefix = Lower(dir) + L"\\";
        if (lower.compare(0, prefix.size(), prefix) == 0) {
            return true;
        }
    }
    return false;
}

std::vector<DetectionChange> ApplyDetectedPrograms(
    std::vector<Rule>& rules, const std::function<std::vector<std::wstring>(ProgramGroup)>& detected,
    const std::function<bool(const std::wstring&)>& exists) {
    std::vector<DetectionChange> changes;
    std::vector<std::pair<ProgramGroup, std::vector<std::wstring>>> cache;
    const auto detectedFor = [&](ProgramGroup g) -> const std::vector<std::wstring>& {
        for (const auto& [group, paths] : cache) {
            if (group == g) return paths;
        }
        return cache.emplace_back(g, detected(g)).second;
    };

    for (Rule& rule : rules) {
        if (!rule.builtin) {
            continue;
        }
        const auto group = GroupForBuiltinRule(rule.builtinKey);
        if (!group) {
            continue;
        }
        DetectionChange change;
        change.ruleId = rule.id;
        change.builtinKey = rule.builtinKey;
        change.name = rule.name;
        change.group = *group;

        std::vector<Program> kept;
        std::vector<std::wstring> present;  // caminhos mantidos, expandidos e em minúsculas
        for (Program& program : rule.programs) {
            if (program.kind == ProgramKind::Path) {
                const std::wstring expanded = ExpandEnv(program.path);
                if (!exists(expanded)) {
                    change.removed.push_back(program.path);
                    continue;
                }
                present.push_back(Lower(expanded));
            }
            kept.push_back(std::move(program));
        }
        for (const std::wstring& path : detectedFor(*group)) {
            const std::wstring key = Lower(ExpandEnv(path));
            if (std::find(present.begin(), present.end(), key) == present.end()) {
                present.push_back(key);
                kept.push_back(Program::FromPath(path));
                change.added.push_back(path);
            }
        }
        rule.programs = std::move(kept);
        changes.push_back(std::move(change));
    }
    return changes;
}

std::vector<Rule> DefaultRules() {
    const auto any = std::vector<Program>{Program::AnyProgram()};
    const auto dhcp = std::vector<Program>{Program::FromService(L"Dhcp")};
    std::vector<Rule> rules;
    Rule r;

    // --- Sistema ---
    r = Make(L"loopback", L"Loopback", L"Tráfego local da própria máquina (127.0.0.1, ::1).",
             Category::System, Direction::Both, any, Protocol::Any);
    r.loopbackOnly = true;
    rules.push_back(r);

    r = Make(L"dhcp-out", L"DHCP (saída)", L"Pedidos de endereço IPv4 ao servidor DHCP.",
             Category::System, Direction::Out, dhcp, Protocol::Udp);
    r.remotePorts = {P::Single(67)};
    r.localPorts = {P::Single(68)};
    rules.push_back(r);

    r = Make(L"dhcp-in", L"DHCP (entrada)",
             L"Respostas do servidor DHCP (broadcast podem não casar com o fluxo de saída).",
             Category::System, Direction::In, dhcp, Protocol::Udp);
    r.remotePorts = {P::Single(67)};
    r.localPorts = {P::Single(68)};
    rules.push_back(r);

    r = Make(L"dhcpv6", L"DHCPv6", L"Configuração de endereço IPv6 via DHCPv6.", Category::System,
             Direction::Both, dhcp, Protocol::Udp);
    r.remotePorts = {P::Single(547)};
    r.localPorts = {P::Single(546)};
    rules.push_back(r);

    r = Make(L"icmpv6", L"ICMPv6 essencial",
             L"Erros (1–4) e neighbor discovery (133–137); sem eles o IPv6 não funciona.",
             Category::System, Direction::Both, any, Protocol::IcmpV6);
    r.icmpTypes = {P::Range(1, 4), P::Range(133, 137)};
    rules.push_back(r);

    // --- Padrão ---
    r = Make(L"dns", L"DNS", L"Resolução de nomes pelo cliente DNS do Windows.", Category::Default,
             Direction::Out, {Program::FromService(L"Dnscache")}, Protocol::TcpUdp);
    r.remotePorts = {P::Single(53)};
    rules.push_back(r);

    r = Make(L"http", L"HTTP", L"Navegação web sem criptografia.", Category::Default,
             Direction::Out, Programs(ProgramGroup::Browsers), Protocol::Tcp);
    r.remotePorts = {P::Single(80)};
    rules.push_back(r);

    r = Make(L"https", L"HTTPS", L"Navegação web; inclui UDP 443 (HTTP/3, QUIC).",
             Category::Default, Direction::Out, Programs(ProgramGroup::Browsers),
             Protocol::TcpUdp);
    r.remotePorts = {P::Single(443)};
    rules.push_back(r);

    r = Make(L"ssh", L"SSH", L"Clientes SSH (também SCP e SFTP).", Category::Default,
             Direction::Out, Programs(ProgramGroup::SshClients), Protocol::Tcp);
    r.remotePorts = {P::Single(22)};
    rules.push_back(r);

    r = Make(L"ftp", L"FTP (passivo)",
             L"Clientes FTP em modo passivo. FTP ativo não é suportado; prefira SFTP.",
             Category::Default, Direction::Out, Programs(ProgramGroup::FtpClients), Protocol::Tcp);
    r.remotePorts = {P::Single(21), P::Range(1024, 65535)};
    rules.push_back(r);

    // --- Catálogo (desativadas) ---
    r = Make(L"ntp", L"NTP (hora)", L"Sincronização do relógio pelo serviço de hora do Windows.",
             Category::Catalog, Direction::Out, {Program::FromService(L"W32Time")},
             Protocol::Udp);
    r.remotePorts = {P::Single(123)};
    rules.push_back(r);

    r = Make(L"email", L"E-mail", L"Envio (587, 465) e leitura (IMAPS 993, POP3S 995).",
             Category::Catalog, Direction::Out, Programs(ProgramGroup::EmailClients),
             Protocol::Tcp);
    r.remotePorts = {P::Single(587), P::Single(465), P::Single(993), P::Single(995)};
    rules.push_back(r);

    r = Make(L"ping-v4", L"Ping (IPv4)", L"Envio de echo request ICMP.", Category::Catalog,
             Direction::Out, any, Protocol::Icmp);
    r.icmpTypes = {P::Single(8)};
    rules.push_back(r);

    r = Make(L"ping-v6", L"Ping (IPv6)", L"Envio de echo request ICMPv6.", Category::Catalog,
             Direction::Out, any, Protocol::IcmpV6);
    r.icmpTypes = {P::Single(128)};
    rules.push_back(r);

    r = Make(L"rdp-in", L"Área de Trabalho Remota", L"Aceita conexões RDP nesta máquina.",
             Category::Catalog, Direction::In, {Program::FromService(L"TermService")},
             Protocol::Tcp);
    r.localPorts = {P::Single(3389)};
    rules.push_back(r);

    r = Make(L"sshd-in", L"Servidor SSH", L"Aceita conexões SSH nesta máquina (OpenSSH Server).",
             Category::Catalog, Direction::In,
             {Program::FromPath(L"%SystemRoot%\\System32\\OpenSSH\\sshd.exe")}, Protocol::Tcp);
    r.localPorts = {P::Single(22)};
    rules.push_back(r);

    r = Make(L"smb-in", L"Compartilhamento (SMB)", L"Aceita acesso a pastas compartilhadas.",
             Category::Catalog, Direction::In, {Program::SystemProcess()}, Protocol::Tcp);
    r.localPorts = {P::Single(445)};
    rules.push_back(r);

    return rules;
}

}  // namespace fw
