#include "fwcommon/DefaultRules.h"

#include "fwcommon/Text.h"

#include <algorithm>
#include <cwctype>

namespace fw {

namespace {

using P = PortRange;

std::vector<const wchar_t*> Candidates(ProgramGroup group) {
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
            };
        case ProgramGroup::SshClients:
            return {
                L"%SystemRoot%\\System32\\OpenSSH\\ssh.exe",
                L"%SystemRoot%\\System32\\OpenSSH\\scp.exe",
                L"%SystemRoot%\\System32\\OpenSSH\\sftp.exe",
                L"%ProgramFiles%\\PuTTY\\putty.exe",
                L"%ProgramFiles%\\PuTTY\\psftp.exe",
                L"%ProgramFiles(x86)%\\PuTTY\\putty.exe",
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

std::wstring Lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return s;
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

std::vector<std::wstring> DetectInstalledPrograms(ProgramGroup group) {
    std::vector<std::wstring> found;
    std::vector<std::wstring> seen;  // em minúsculas, para não repetir (x86 == x64 em 32 bits)
    for (const wchar_t* candidate : Candidates(group)) {
        const std::wstring path = ExpandEnv(candidate);
        if (path.find(L'%') != std::wstring::npos || !FileExists(path)) {
            continue;
        }
        const std::wstring key = Lower(path);
        if (std::find(seen.begin(), seen.end(), key) == seen.end()) {
            seen.push_back(key);
            found.push_back(path);
        }
    }
    return found;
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
