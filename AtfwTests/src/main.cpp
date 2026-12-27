// Testes de unidade do AtfwCommon que não exigem administrador nem tocam na WFP:
// parse/format de regras, tradução regra -> filtros e banco SQLite.
// Uso: AtfwTests.exe   (código de saída 0 = tudo passou)

#include "FirewallCore.h"

#include "fwcommon/Console.h"
#include "fwcommon/Database.h"
#include "fwcommon/DefaultRules.h"
#include "fwcommon/NetEvents.h"
#include "fwcommon/PipeClient.h"
#include "fwcommon/ProgramCheck.h"
#include "fwcommon/Protocol.h"
#include "fwcommon/RuleText.h"
#include "fwcommon/Security.h"
#include "fwcommon/Guids.h"
#include "fwcommon/Text.h"
#include "fwcommon/WfpCleanup.h"
#include "fwcommon/WfpFilters.h"

#include <windows.h>

#include <sqlite3.h>

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int g_failures = 0;
int g_checks = 0;

void Check(bool ok, const char* expr, const char* file, int line) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::wprintf(L"  FALHOU: %S  (%S:%d)\n", expr, file, line);
    }
}
#define CHECK(expr) Check(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

template <typename F>
bool Throws(F&& f) {
    try {
        f();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

struct TestCase {
    const wchar_t* name;
    std::function<void()> fn;
};

size_t Count(const std::vector<fw::FilterSpec>& specs, fw::Layer layer) {
    size_t n = 0;
    for (const auto& s : specs) {
        n += s.layer == layer;
    }
    return n;
}

bool HasField(const fw::FilterSpec& spec, fw::Condition::Field field) {
    for (const auto& c : spec.conditions) {
        if (c.field == field) {
            return true;
        }
    }
    return false;
}

std::wstring TempDbPathNoReset(const wchar_t* name) {
    wchar_t dir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, dir);
    return std::wstring(dir) + L"atfw-test-" + name + L".db";
}

std::wstring TempDbPath(const wchar_t* name) {
    wchar_t dir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, dir);
    std::wstring path = std::wstring(dir) + L"atfw-test-" + name + L".db";
    for (const wchar_t* suffix : {L"", L"-wal", L"-shm"}) {
        DeleteFileW((path + suffix).c_str());
    }
    return path;
}

// ---------------------------------------------------------------------------

void TestPortList() {
    using fw::PortRange;
    const auto ports = fw::ParsePortList(L" 80, 443 ,1024-65535");
    CHECK(ports.size() == 3);
    CHECK(ports[0] == PortRange::Single(80));
    CHECK(ports[2] == PortRange::Range(1024, 65535));
    CHECK(fw::FormatPortList(ports) == L"80, 443, 1024-65535");
    CHECK(fw::ParsePortList(L"").empty());
    CHECK(fw::ParsePortList(L"  ").empty());
    CHECK(fw::ParsePortList(L"0") == std::vector{PortRange::Single(0)});
    CHECK(Throws([] { fw::ParsePortList(L"65536"); }));
    CHECK(Throws([] { fw::ParsePortList(L"10-5"); }));
    CHECK(Throws([] { fw::ParsePortList(L"80,,443"); }));
    CHECK(Throws([] { fw::ParsePortList(L"http"); }));
    CHECK(Throws([] { fw::ParsePortList(L"-5"); }));
}

void TestAddressList() {
    const auto nets = fw::ParseAddressList(L"10.0.0.0/8, 192.168.1.10, 2001:db8::/32, ::1");
    CHECK(nets.size() == 4);
    CHECK(!nets[0].v6 && nets[0].prefix == 8 && nets[0].bytes[0] == 10);
    CHECK(!nets[1].v6 && nets[1].prefix == 32 && nets[1].bytes[3] == 10);
    CHECK(nets[2].v6 && nets[2].prefix == 32 && nets[2].bytes[0] == 0x20 && nets[2].bytes[1] == 0x01);
    CHECK(nets[3].v6 && nets[3].prefix == 128 && nets[3].bytes[15] == 1);
    CHECK(fw::FormatAddressList(nets) == L"10.0.0.0/8, 192.168.1.10, 2001:db8::/32, ::1");
    CHECK(Throws([] { fw::ParseIpNetwork(L"10.0.0.0/33"); }));
    CHECK(Throws([] { fw::ParseIpNetwork(L"::/129"); }));
    CHECK(Throws([] { fw::ParseIpNetwork(L"300.1.1.1"); }));
    CHECK(Throws([] { fw::ParseIpNetwork(L"example.com"); }));
}

void TestEnums() {
    CHECK(fw::ParseProtocol(L"tcp_udp") == fw::Protocol::TcpUdp);
    CHECK(std::wstring(fw::ToText(fw::Protocol::IcmpV6)) == L"icmpv6");
    CHECK(fw::ParseDirection(L"both") == fw::Direction::Both);
    CHECK(fw::ParseCategory(L"catalog") == fw::Category::Catalog);
    CHECK(fw::ParseProgramKind(L"service") == fw::ProgramKind::Service);
    CHECK(Throws([] { fw::ParseProtocol(L"TCP"); }));
}

void TestBlockAll() {
    const auto specs = fw::BuildBlockAllFilters();
    CHECK(specs.size() == 4);
    for (const auto& s : specs) {
        CHECK(s.action == fw::Action::Block);
        CHECK(s.weight == fw::kBlockAllWeight);
        CHECK(s.conditions.empty());
        CHECK(s.lifetime == fw::Lifetime::Session);
        CHECK(IsEqualGUID(s.key, GUID{}));
    }

    // Serviço (M7b): chaves fixas, uma por camada, diferentes entre persistente e boot.
    const auto persistent = fw::BuildBlockAllFilters(fw::Lifetime::Persistent);
    const auto boot = fw::BuildBlockAllFilters(fw::Lifetime::BootTime);
    CHECK(persistent.size() == 4 && boot.size() == 4);
    for (size_t i = 0; i < 4; ++i) {
        CHECK(persistent[i].lifetime == fw::Lifetime::Persistent);
        CHECK(boot[i].lifetime == fw::Lifetime::BootTime);
        CHECK(IsEqualGUID(persistent[i].key, fw::kBlockAllKeys[i]));
        CHECK(IsEqualGUID(boot[i].key, fw::kBootBlockKeys[i]));
        CHECK(persistent[i].layer == boot[i].layer);
        for (size_t j = 0; j < 4; ++j) {
            CHECK(!IsEqualGUID(fw::kBlockAllKeys[i], fw::kBootBlockKeys[j]));
            CHECK(i == j || !IsEqualGUID(fw::kBlockAllKeys[i], fw::kBlockAllKeys[j]));
        }
    }
}

void TestPlanFilters() {
    auto fixed = fw::BuildBlockAllFilters(fw::Lifetime::Persistent);
    for (auto& s : fw::BuildBlockAllFilters(fw::Lifetime::BootTime)) {
        fixed.push_back(s);
    }
    auto existing = [](std::uint64_t id, const GUID& key, bool persistent, bool boot) {
        fw::ProviderFilter f;
        f.id = id;
        f.key = key;
        f.persistent = persistent;
        f.bootTime = boot;
        return f;
    };

    // Primeira vez: nada existe -> cria os 8, não apaga nada.
    auto plan = fw::PlanFilters({}, fixed);
    CHECK(plan.add.size() == 8 && plan.remove.empty() && plan.kept.empty());

    // Reinício do serviço: os 8 fixos ficam; permissões antigas (chave qualquer) saem.
    std::vector<fw::ProviderFilter> all;
    for (size_t i = 0; i < 4; ++i) {
        all.push_back(existing(100 + i, fw::kBlockAllKeys[i], true, false));
        all.push_back(existing(200 + i, fw::kBootBlockKeys[i], false, true));
    }
    GUID other{};
    other.Data1 = 0x1234;
    all.push_back(existing(300, other, true, false));
    all.push_back(existing(301, GUID{}, true, false));
    plan = fw::PlanFilters(all, fixed);
    CHECK(plan.add.empty());
    CHECK(plan.kept.size() == 8);
    CHECK(plan.remove.size() == 2);
    CHECK(std::find(plan.remove.begin(), plan.remove.end(), 300u) != plan.remove.end());
    CHECK(std::find(plan.remove.begin(), plan.remove.end(), 301u) != plan.remove.end());
    for (const auto& [index, id] : plan.kept) {
        CHECK(IsEqualGUID(fixed[index].key, index < 4 ? fw::kBlockAllKeys[index]
                                                      : fw::kBootBlockKeys[index - 4]));
        CHECK(id == (index < 4 ? 100 + index : 200 + index - 4));
    }

    // Falta um de cada (alguém apagou): só esses são criados.
    std::vector<fw::ProviderFilter> partial(all.begin() + 2, all.begin() + 8);  // sem 100 e 200
    plan = fw::PlanFilters(partial, fixed);
    CHECK(plan.add.size() == 2 && plan.remove.empty() && plan.kept.size() == 6);
    CHECK(plan.add[0] == 0 && plan.add[1] == 4);

    // Chave certa com tempo de vida errado (sessão dinâmica antiga): sai e é recriado.
    plan = fw::PlanFilters({existing(400, fw::kBlockAllKeys[0], false, false)}, fixed);
    CHECK(plan.remove.size() == 1 && plan.remove[0] == 400);
    CHECK(plan.add.size() == 8);

    // Chave duplicada não é mantida duas vezes.
    plan = fw::PlanFilters({existing(1, fw::kBlockAllKeys[0], true, false),
                            existing(2, fw::kBlockAllKeys[0], true, false)},
                           fixed);
    CHECK(plan.kept.size() == 1 && plan.remove.size() == 1 && plan.remove[0] == 2);
}

void TestTranslation() {
    std::vector<std::wstring> warnings;

    // Sem programas: nenhum filtro (nunca vira "qualquer programa").
    fw::Rule none;
    none.name = L"vazia";
    none.direction = fw::Direction::Out;
    none.protocol = fw::Protocol::Tcp;
    CHECK(fw::BuildRuleFilters(none, warnings).empty());
    CHECK(warnings.size() == 1);

    // Programa inexistente é pulado; existente gera filtro com app id.
    warnings.clear();
    fw::Rule r;
    r.name = L"teste";
    r.direction = fw::Direction::Out;
    r.protocol = fw::Protocol::Tcp;
    r.remotePorts = {fw::PortRange::Single(443)};
    r.programs = {fw::Program::FromPath(L"C:\\nao\\existe.exe"),
                  fw::Program::FromPath(L"%SystemRoot%\\System32\\curl.exe")};
    auto specs = fw::BuildRuleFilters(r, warnings);
    CHECK(warnings.size() == 1);
    CHECK(specs.size() == 2);  // V4 + V6, só o curl
    CHECK(Count(specs, fw::Layer::ConnectV4) == 1 && Count(specs, fw::Layer::ConnectV6) == 1);
    CHECK(HasField(specs[0], fw::Condition::Field::AppId));
    CHECK(specs[0].name == L"atfw: teste (curl.exe)");

    // Endereços remotos limitam as camadas à família dos endereços.
    warnings.clear();
    r.programs = {fw::Program::AnyProgram()};
    r.remoteAddresses = fw::ParseAddressList(L"10.0.0.0/8");
    specs = fw::BuildRuleFilters(r, warnings);
    CHECK(specs.size() == 1 && specs[0].layer == fw::Layer::ConnectV4);
    CHECK(HasField(specs[0], fw::Condition::Field::RemoteAddress));

    // ICMP só em V4, ICMPv6 só em V6; direção "both" usa as 4 camadas.
    fw::Rule ping;
    ping.name = L"ping";
    ping.direction = fw::Direction::Both;
    ping.programs = {fw::Program::AnyProgram()};
    ping.protocol = fw::Protocol::Icmp;
    specs = fw::BuildRuleFilters(ping, warnings);
    CHECK(specs.size() == 2 && Count(specs, fw::Layer::ConnectV4) == 1 &&
          Count(specs, fw::Layer::RecvAcceptV4) == 1);
    ping.protocol = fw::Protocol::IcmpV6;
    specs = fw::BuildRuleFilters(ping, warnings);
    CHECK(specs.size() == 2 && Count(specs, fw::Layer::ConnectV6) == 1 &&
          Count(specs, fw::Layer::RecvAcceptV6) == 1);

    // Serviço: app id do svchost + user id com o SID do serviço.
    warnings.clear();
    fw::Rule dns;
    dns.name = L"dns";
    dns.programs = {fw::Program::FromService(L"Dnscache")};
    dns.protocol = fw::Protocol::Udp;
    specs = fw::BuildRuleFilters(dns, warnings);
    CHECK(warnings.empty());
    CHECK(specs.size() == 2);
    CHECK(HasField(specs[0], fw::Condition::Field::AppId));
    CHECK(HasField(specs[0], fw::Condition::Field::UserId));
    for (const auto& c : specs[0].conditions) {
        if (c.field == fw::Condition::Field::UserId) {
            CHECK(c.text.rfind(L"S-1-5-80-", 0) == 0);
        }
        if (c.field == fw::Condition::Field::AppId) {
            CHECK(c.text.ends_with(L"\\System32\\svchost.exe"));
        }
    }
    // Serviço sem SID próprio (SERVICE_SID_TYPE_NONE): libera o svchost.exe inteiro, com aviso.
    CHECK(!fw::ServiceHasNoSid(L"Dnscache"));
    CHECK(!fw::ServiceHasNoSid(L"ServicoQueNaoExiste123"));
    std::wstring noSid;
    for (const wchar_t* name : {L"Themes", L"ProfSvc", L"gpsvc", L"SysMain", L"Appinfo"}) {
        if (fw::ServiceHasNoSid(name)) {
            noSid = name;
            break;
        }
    }
    if (noSid.empty()) {
        std::wprintf(L"  (nenhum serviço sem SID próprio encontrado: teste do svchost inteiro pulado)\n");
    } else {
        dns.programs = {fw::Program::FromService(noSid)};
        std::vector<fw::Warning> items;
        specs = fw::BuildRuleFilters(dns, items);
        CHECK(specs.size() == 2);
        CHECK(HasField(specs[0], fw::Condition::Field::AppId));
        CHECK(!HasField(specs[0], fw::Condition::Field::UserId));
        CHECK(items.size() == 1 && items[0].code == "service_no_sid");
        CHECK(specs[0].name.find(noSid) != std::wstring::npos);
    }
    dns.programs = {fw::Program::FromService(L"ServicoQueNaoExiste123")};
    warnings.clear();
    CHECK(fw::BuildRuleFilters(dns, warnings).empty());
    CHECK(warnings.size() == 2);  // programa ignorado + regra sem programas

    // Inconsistências.
    fw::Rule bad;
    bad.name = L"bad";
    bad.programs = {fw::Program::AnyProgram()};
    bad.protocol = fw::Protocol::Icmp;
    bad.remotePorts = {fw::PortRange::Single(80)};
    CHECK(Throws([&] { fw::BuildRuleFilters(bad, warnings); }));
    bad.protocol = fw::Protocol::Tcp;
    bad.remotePorts.clear();
    bad.icmpTypes = {fw::PortRange::Single(8)};
    CHECK(Throws([&] { fw::BuildRuleFilters(bad, warnings); }));
}

void TestDefaultRules() {
    const auto rules = fw::DefaultRules();
    CHECK(rules.size() == 12);
    int enabled = 0;
    for (const auto& r : rules) {
        CHECK(r.builtin);
        CHECK(!r.builtinKey.empty());
        enabled += r.enabled;
        CHECK(r.enabled == (r.category != fw::Category::Catalog));
        std::vector<std::wstring> warnings;
        bool ok = true;
        try {
            fw::BuildRuleFilters(r, warnings);
        } catch (const std::invalid_argument&) {
            ok = false;
        }
        CHECK(ok);  // toda regra padrão é consistente
    }
    CHECK(enabled == 6);

    // Aviso com código: programa ausente numa regra de fábrica leva a chave da regra.
    {
        fw::Rule sshd;
        for (const auto& r : rules) {
            if (r.builtinKey == L"sshd-in") sshd = r;
        }
        sshd.programs = {fw::Program::FromPath(L"C:\\nao\\existe\\sshd.exe")};
        std::vector<fw::Warning> items;
        CHECK(fw::BuildRuleFilters(sshd, items).empty());
        CHECK(items.size() == 2);  // programa ausente + nenhum programa usável
        if (items.size() == 2) {
            CHECK(items[0].code == "program_not_found" && items[1].code == "no_usable_program");
            const auto has = [&](const std::string& name, const std::wstring& value) {
                return std::ranges::any_of(items[0].args, [&](const auto& a) {
                    return a.first == name && a.second == value;
                });
            };
            CHECK(has("ruleKey", L"sshd-in"));
            CHECK(has("path", L"C:\\nao\\existe\\sshd.exe"));
            CHECK(items[0].text.find(L"program not found") != std::wstring::npos);
        }
    }

    // DHCP só na sua família de IP.
    for (const auto& r : rules) {
        if (r.builtinKey != L"dhcp-out" && r.builtinKey != L"dhcp-in" && r.builtinKey != L"dhcpv6") {
            continue;
        }
        std::vector<std::wstring> warnings;
        const auto specs = fw::BuildRuleFilters(r, warnings);
        CHECK(!specs.empty());
        const bool wantV6 = r.builtinKey == L"dhcpv6";
        for (const auto& spec : specs) {
            const bool v6 = spec.layer == fw::Layer::ConnectV6 || spec.layer == fw::Layer::RecvAcceptV6;
            CHECK(v6 == wantV6);
        }
    }
}

void TestDatabase() {
    const std::wstring path = TempDbPath(L"db");
    {
        fw::Database db = fw::Database::Open(path);
        CHECK(db.WasCreated());
        CHECK(db.SchemaVersion() == fw::kSchemaVersion);
        CHECK(db.LoadRules(false).size() == 12);
        CHECK(db.LoadRules(true).size() == 6);

        fw::Rule r;
        r.name = L"Usuário — teste";
        r.category = fw::Category::User;
        r.direction = fw::Direction::In;
        r.protocol = fw::Protocol::TcpUdp;
        r.localPorts = fw::ParsePortList(L"8080, 9000-9010");
        r.remoteAddresses = fw::ParseAddressList(L"192.168.0.0/16, fe80::/10");
        r.programs = {fw::Program::FromPath(L"C:\\app\\servidor.exe"),
                      fw::Program::FromService(L"Spooler")};
        r.enabled = true;
        const auto id = db.InsertRule(r);
        CHECK(id > 0);

        const auto all = db.LoadRules(false);
        CHECK(all.size() == 13);
        const fw::Rule& back = all.back();
        CHECK(back.id == id);
        CHECK(back.name == r.name);
        CHECK(back.category == fw::Category::User);
        CHECK(back.direction == fw::Direction::In);
        CHECK(back.localPorts == r.localPorts);
        CHECK(back.remoteAddresses == r.remoteAddresses);
        CHECK(back.programs.size() == 2);
        CHECK(back.programs[0].path == L"C:\\app\\servidor.exe");
        CHECK(back.programs[1].kind == fw::ProgramKind::Service);
        CHECK(back.programs[1].serviceName == L"Spooler");
        CHECK(!back.builtin && back.builtinKey.empty());
        CHECK(!back.createdAt.empty());
    }
    {
        // Reabrir não recria nem duplica as regras padrão.
        fw::Database db = fw::Database::Open(path);
        CHECK(!db.WasCreated());
        CHECK(db.LoadRules(false).size() == 13);
    }
}

void TestDenied() {
    // Chave do programa.
    CHECK(fw::ProgramKey(L"  \"C:\\Program Files\\Mozilla Firefox\\firefox.exe\" ") ==
          L"c:\\program files\\mozilla firefox\\firefox.exe");
    CHECK(fw::ProgramKey(L"C:/Apps/Ação.EXE") == L"c:\\apps\\ação.exe");
    CHECK(fw::ProgramKey(L"%SystemRoot%\\System32\\curl.exe") ==
          fw::ProgramKey(fw::ExpandEnv(L"%SystemRoot%\\System32\\curl.exe")));
    CHECK(fw::ProgramKey(L"%SystemRoot%\\x.exe").find(L'%') == std::wstring::npos);
    CHECK(fw::ProgramKey(L"  \"\" ").empty());

    const std::wstring path = TempDbPath(L"denied");
    {
        fw::Database db = fw::Database::Open(path);
        CHECK(db.SchemaVersion() == fw::kSchemaVersion);
        CHECK(db.LoadDeniedPrograms().empty());
        CHECK(db.DenyProgram(L"C:\\Jogos\\Jogo.exe"));
        CHECK(!db.DenyProgram(L"c:\\jogos\\jogo.exe"));  // mesma chave
        CHECK(Throws([&] { db.DenyProgram(L"  "); }));

        // Bloqueios do programa: o último e a contagem desde a decisão.
        fw::BlockEvent e;
        e.time = L"2099-01-01T00:00:00.000Z";
        e.appPath = L"c:\\jogos\\jogo.exe";
        e.protocol = 6;
        db.InsertEvent(e);
        e.time = L"2000-01-01T00:00:00.000Z";  // antes da decisão: não conta
        db.InsertEvent(e);
        e.appPath = L"c:\\outro.exe";
        db.InsertEvent(e);

        // Evento com a grafia real (acentos em maiúsculas): casa com a chave em minúsculas.
        CHECK(db.DenyProgram(L"C:\\Área\\Ação.exe"));
        e.time = L"2099-01-02T00:00:00.000Z";
        e.appPath = L"C:\\ÁREA\\AÇÃO.EXE";
        db.InsertEvent(e);
        {
            const auto both = db.LoadDeniedPrograms();
            CHECK(both.size() == 2);
            const auto it = std::find_if(both.begin(), both.end(), [](const fw::DeniedProgram& d) {
                return d.path == L"c:\\área\\ação.exe";
            });
            CHECK(it != both.end());
            CHECK(it != both.end() && it->lastBlockedAt == L"2099-01-02T00:00:00.000Z");
            CHECK(it != both.end() && it->blockedSince == 1);
        }
        CHECK(db.UndenyProgram(L"c:\\área\\ação.exe"));

        const auto list = db.LoadDeniedPrograms();
        CHECK(list.size() == 1);
        CHECK(list[0].path == L"c:\\jogos\\jogo.exe");
        CHECK(!list[0].deniedAt.empty());
        CHECK(list[0].lastBlockedAt == L"2099-01-01T00:00:00.000Z");
        CHECK(list[0].blockedSince == 1);

        CHECK(db.UndenyProgram(L"C:\\JOGOS\\JOGO.EXE"));
        CHECK(!db.UndenyProgram(L"C:\\JOGOS\\JOGO.EXE"));
        CHECK(db.LoadDeniedPrograms().empty());
        db.DenyProgram(L"C:\\Jogos\\Jogo.exe");
    }
    {
        // Persiste entre aberturas.
        fw::Database db = fw::Database::Open(path);
        CHECK(db.LoadDeniedPrograms().size() == 1);
    }

    // Migração v1 -> v4: banco antigo sem a tabela de negados, com a coluna signer e DHCP sem família.
    {
        sqlite3* raw = nullptr;
        CHECK(sqlite3_open16(path.c_str(), &raw) == SQLITE_OK);
        CHECK(sqlite3_exec(raw,
                           "DROP INDEX events_app; DROP TABLE denied_programs; "
                           "ALTER TABLE rule_programs RENAME COLUMN sha256 TO signer; "
                           "UPDATE rules SET remote_addresses='' WHERE builtin_key LIKE 'dhcp%'; "
                           "UPDATE settings SET value='1' WHERE key='schema_version';",
                           nullptr, nullptr, nullptr) == SQLITE_OK);
        sqlite3_close(raw);
    }
    {
        fw::Database db = fw::Database::Open(path);
        CHECK(!db.WasCreated());
        CHECK(db.SchemaVersion() == fw::kSchemaVersion);
        CHECK(db.LoadRules(false).size() == 12);  // regras mantidas
        CHECK(db.SetProgramHash(11, L"%SystemRoot%\\System32\\OpenSSH\\sshd.exe", L"ab"));
        CHECK(db.GetRule(11)->programs[0].sha256 == L"ab");  // coluna renomeada
        CHECK(db.CountEvents() == 4);             // eventos mantidos
        CHECK(db.LoadDeniedPrograms().empty());
        CHECK(db.DenyProgram(L"C:\\Jogos\\Jogo.exe"));
        // v4: DHCP ganha o endereço remoto da sua família.
        for (const fw::Rule& r : db.LoadRules(false)) {
            if (r.builtinKey == L"dhcp-out" || r.builtinKey == L"dhcp-in") {
                CHECK(r.remoteAddresses.size() == 1 && !r.remoteAddresses[0].v6 &&
                      r.remoteAddresses[0].prefix == 0);
            } else if (r.builtinKey == L"dhcpv6") {
                CHECK(r.remoteAddresses.size() == 1 && r.remoteAddresses[0].v6 &&
                      r.remoteAddresses[0].prefix == 0);
            }
        }
    }
}

void TestEvents() {
    const std::wstring path = TempDbPath(L"events");
    fw::Database db = fw::Database::Open(path);
    CHECK(db.LoadRecentEvents(10).empty());

    for (int i = 0; i < 5; ++i) {
        fw::BlockEvent e;
        e.time = L"2026-12-13T23:29:1" + std::to_wstring(i) + L".000Z";
        e.direction = i % 2 ? fw::Direction::In : fw::Direction::Out;
        e.appPath = L"C:\\Windows\\System32\\curl.exe";
        e.protocol = 6;
        e.localAddress = L"10.0.2.15";
        e.localPort = static_cast<std::uint16_t>(50000 + i);
        e.remoteAddress = L"2606:4700::1";
        e.remotePort = 443;
        e.layer = L"CONNECT_V6";
        e.filterId = 68064;
        CHECK(db.InsertEvent(e) == i + 1);
    }
    const auto recent = db.LoadRecentEvents(3);
    CHECK(recent.size() == 3);
    CHECK(recent.front().id == 3 && recent.back().id == 5);  // cronológico
    CHECK(recent.back().direction == fw::Direction::Out);
    CHECK(recent[1].direction == fw::Direction::In);
    CHECK(recent.back().appPath == L"C:\\Windows\\System32\\curl.exe");
    CHECK(recent.back().remoteAddress == L"2606:4700::1");
    CHECK(recent.back().localPort == 50004 && recent.back().remotePort == 443);
    CHECK(recent.back().filterId == 68064);
    CHECK(db.LoadEventsAfter(4, 100).size() == 1);
    CHECK(db.LoadEventsAfter(0, 2).size() == 2);

    // Limpar: apaga tudo, e os ids continuam de onde estavam (quem acompanha por id não se perde).
    CHECK(db.ClearEvents() == 5);
    CHECK(db.CountEvents() == 0);
    CHECK(db.LoadRecentEvents(10).empty());
    fw::BlockEvent next;
    next.time = L"2026-12-13T23:30:00.000Z";
    next.protocol = 6;
    CHECK(db.InsertEvent(next) == 6);
    CHECK(db.LoadEventsAfter(5, 10).size() == 1);
    CHECK(db.ClearEvents() == 1);
}

void TestEventHelpers() {
    CHECK(fw::ProtocolName(6) == L"TCP");
    CHECK(fw::ProtocolName(58) == L"ICMPv6");
    CHECK(fw::ProtocolName(47) == L"47");
    CHECK(fw::LocalTimeText(L"lixo") == L"lixo");
    CHECK(fw::LocalTimeText(L"2026-12-13T23:29:19.123Z").size() == 19);

    // \Device\HarddiskVolumeN\... -> C:\...
    wchar_t device[1024] = {};
    CHECK(QueryDosDeviceW(L"C:", device, 1024) != 0);
    fw::DevicePathMapper mapper;
    const std::wstring sys = std::wstring(device) + L"\\windows\\system32\\curl.exe";
    // A WFP informa em minúsculas; sai a grafia real do arquivo.
    CHECK(mapper.ToDosPath(sys) == L"C:\\Windows\\System32\\curl.exe");
    std::wstring lower = sys;
    for (auto& c : lower) c = static_cast<wchar_t>(towlower(c));
    CHECK(mapper.ToDosPath(lower) == L"C:\\Windows\\System32\\curl.exe");
    CHECK(mapper.ToDosPath(lower) == L"C:\\Windows\\System32\\curl.exe");  // do cache
    CHECK(mapper.ToDosPath(L"\\device\\naoexiste\\x.exe") == L"\\device\\naoexiste\\x.exe");
    // Arquivo que não existe: fica como veio.
    CHECK(fw::ActualCasePath(L"c:\\nao\\existe\\x.exe") == L"c:\\nao\\existe\\x.exe");
    CHECK(fw::ActualCasePath(L"").empty());
    {
        // Nome com acento e maiúsculas, consultado em minúsculas.
        wchar_t tmp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, tmp);
        // A pasta pode vir com nome curto (C:\Users\RUNNER~1\..., no GitHub): seria outro caminho.
        GetLongPathNameW(tmp, tmp, MAX_PATH);
        const std::wstring file = std::wstring(tmp) + L"atfw-Ação-Teste.EXE";
        HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        CHECK(h != INVALID_HANDLE_VALUE);
        CloseHandle(h);
        const std::wstring real = fw::ActualCasePath(fw::ProgramKey(file));
        CHECK(real.ends_with(L"\\atfw-Ação-Teste.EXE"));
        CHECK(fw::ProgramKey(real) == fw::ProgramKey(file));
        DeleteFileW(file.c_str());
    }

    // Avisos do serviço com horário UTC no começo: vira hora local.
    const std::wstring warning = fw::LocalizeLeadingTime(L"2026-12-19T20:23:01Z rule 5 deleted");
    CHECK(warning.size() == 19 + std::wstring(L" rule 5 deleted").size());
    CHECK(warning[10] == L' ' && warning.find(L'Z') == std::wstring::npos);
    CHECK(warning.ends_with(L" rule 5 deleted"));
    CHECK(fw::LocalizeLeadingTime(L"rule 5 is invalid") == L"rule 5 is invalid");
    CHECK(fw::LocalizeLeadingTime(L"2026-12-19T20:23:01Z") == L"2026-12-19T20:23:01Z");
    CHECK(fw::LocalizeLeadingTime(L"").empty());
}

std::string ErrorCode(const std::function<void()>& f) {
    try {
        f();
    } catch (const fwsvc::RequestError& e) {
        return e.Code();
    }
    return "ok";
}

// Chave de tradução do erro (vazia se o erro não tiver).
std::string ErrorKey(const std::function<void()>& f) {
    try {
        f();
    } catch (const fwsvc::RequestError& e) {
        return e.Key().empty() ? "(no key)" : e.Key();
    }
    return "ok";
}

// Cria uma instância do pipe (sem atender): o cliente consegue abrir mesmo assim.
HANDLE CreateTestPipe(const std::wstring& name, bool first) {
    return CreateNamedPipeW(name.c_str(),
                            PIPE_ACCESS_DUPLEX | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0, nullptr);
}

void TestPipeServerCheck() {
    SetEnvironmentVariableW(L"ATFW_PIPE", nullptr);
    CHECK(!fw::PipeNameOverridden());
    CHECK(fw::PipeName() == L"\\\\.\\pipe\\AtfwService");

    // Impostor: este processo cria o pipe com o nome do serviço (que não está rodando aqui).
    HANDLE fake = CreateTestPipe(fw::PipeName(), true);
    if (fake == INVALID_HANDLE_VALUE) {
        std::wprintf(L"  (pulado: o pipe do serviço já existe nesta máquina)\n");
    } else {
        std::string code;
        std::string message;
        try {
            fw::PipeClient client;
            client.Connect(1000);
        } catch (const fw::ServiceError& e) {
            code = e.Code();
            message = e.what();
        }
        CHECK(code == "untrusted");
        CHECK(message.find(std::to_string(GetCurrentProcessId())) != std::string::npos);
        CloseHandle(fake);
    }

    // Pipe de teste (ATFW_PIPE): sem serviço por trás, não confere.
    const std::wstring testPipe = std::format(L"\\\\.\\pipe\\atfw-test-{}", GetCurrentProcessId());
    SetEnvironmentVariableW(L"ATFW_PIPE", testPipe.c_str());
    CHECK(fw::PipeNameOverridden());
    HANDLE test = CreateTestPipe(testPipe, true);
    CHECK(test != INVALID_HANDLE_VALUE);
    bool connected = false;
    try {
        fw::PipeClient client;
        client.Connect(1000);
        connected = true;
    } catch (const fw::ServiceError&) {
    }
    CHECK(connected);
    if (test != INVALID_HANDLE_VALUE) {
        CloseHandle(test);
    }
    SetEnvironmentVariableW(L"ATFW_PIPE", nullptr);
}

void TestProtocolJson() {
    fw::Rule r;
    r.id = 7;
    r.name = L"Ação — teste";
    r.category = fw::Category::User;
    r.direction = fw::Direction::Both;
    r.protocol = fw::Protocol::TcpUdp;
    r.remotePorts = fw::ParsePortList(L"53, 1000-2000");
    r.remoteAddresses = fw::ParseAddressList(L"10.0.0.0/8, ::1");
    r.programs = {fw::Program::FromPath(L"C:\\x.exe"), fw::Program::FromService(L"Dnscache")};
    r.enabled = true;
    const fw::Rule back = fw::RuleFromJson(fw::Json::parse(fw::ToJson(r).dump()));
    CHECK(back.id == 7 && back.name == r.name && back.direction == r.direction);
    CHECK(back.remotePorts == r.remotePorts && back.remoteAddresses == r.remoteAddresses);
    CHECK(back.programs.size() == 2 && back.programs[1].serviceName == L"Dnscache");
    CHECK(back.enabled);

    CHECK(Throws([] { fw::RuleFromJson(fw::Json::parse(R"({"direction":"out","protocol":"tcp"})")); }));
    CHECK(Throws([] { fw::RuleFromJson(fw::Json::parse(R"({"name":"x","direction":"up","protocol":"tcp"})")); }));
    CHECK(Throws([] {
        fw::RuleFromJson(fw::Json::parse(
            R"({"name":"x","direction":"out","protocol":"tcp","programs":[{"kind":"path"}]})"));
    }));

    fw::BlockEvent e;
    e.id = 3;
    e.direction = fw::Direction::In;
    e.appPath = L"C:\\a.exe";
    e.protocol = 17;
    e.remoteAddress = L"1.2.3.4";
    e.remotePort = 53;
    e.filterId = 99;
    const fw::BlockEvent eb = fw::EventFromJson(fw::Json::parse(fw::ToJson(e).dump()));
    CHECK(eb.id == 3 && eb.direction == fw::Direction::In && eb.appPath == e.appPath);
    CHECK(eb.protocol == 17 && eb.remotePort == 53 && eb.filterId == 99);

    CHECK(fw::IsMutatingCommand("addRule") && !fw::IsMutatingCommand("listRules"));
    CHECK(fw::IsMutatingCommand("clearEvents"));  // apagar o registro exige administrador
    CHECK(!eb.denied);
    e.denied = true;
    CHECK(fw::EventFromJson(fw::Json::parse(fw::ToJson(e).dump())).denied);

    // "Não liberar" não exige administrador: só muda avisos.
    CHECK(!fw::IsMutatingCommand("denyProgram") && !fw::IsMutatingCommand("undenyProgram"));
    CHECK(!fw::IsMutatingCommand("listDenied"));
    const fw::DeniedProgram d{L"c:\\x.exe", L"2026-12-19T10:00:00Z", L"", 4};
    const fw::DeniedProgram db = fw::DeniedFromJson(fw::Json::parse(fw::ToJson(d).dump()));
    CHECK(db.path == d.path && db.deniedAt == d.deniedAt && db.blockedSince == 4);
    CHECK(Throws([] { fw::DeniedFromJson(fw::Json::parse(R"({"deniedAt":"x"})")); }));
}

void TestCore() {
    fwsvc::FirewallCore core({TempDbPath(L"core"), false, false});
    core.Start();
    using fw::Json;

    const Json status = core.Handle("status", Json::object(), false);
    CHECK(status["rulesTotal"] == 12 && status["rulesEnabled"] == 6 && status["wfp"] == false);

    // Leitura liberada; alteração exige administrador elevado.
    CHECK(core.Handle("listRules", {{"all", true}}, false).size() == 12);
    CHECK(ErrorCode([&] { core.Handle("setRuleEnabled", {{"id", 11}, {"enabled", true}}, false); }) ==
          "forbidden");
    CHECK(ErrorCode([&] { core.Handle("deleteRule", {{"id", 1}}, false); }) == "forbidden");
    CHECK(ErrorCode([&] { core.Handle("clearEvents", Json::object(), false); }) == "forbidden");
    CHECK(core.Handle("clearEvents", Json::object(), true)["deleted"] == 0);
    CHECK(core.Handle("status", Json::object(), false)["events"] == 0);

    // Ativar regra do catálogo.
    Json r = core.Handle("setRuleEnabled", {{"id", 11}, {"enabled", true}}, true);
    CHECK(r["rule"]["enabled"] == true);
    CHECK(core.Handle("listRules", Json::object(), false).size() == 7);
    CHECK(ErrorCode([&] { core.Handle("setRuleEnabled", {{"id", 999}, {"enabled", true}}, true); }) ==
          "not_found");
    CHECK(ErrorCode([&] { core.Handle("setRuleEnabled", {{"id", 11}}, true); }) == "invalid");

    // Criar regra do usuário (categoria e builtin forçados).
    fw::Rule rule;
    rule.name = L"curl HTTPS";
    rule.category = fw::Category::System;
    rule.builtin = true;
    rule.direction = fw::Direction::Out;
    rule.protocol = fw::Protocol::Tcp;
    rule.remotePorts = {fw::PortRange::Single(443)};
    rule.programs = {fw::Program::FromPath(L"%SystemRoot%\\System32\\curl.exe")};
    rule.programs[0].sha256 = L"0000";  // o cliente não escolhe o hash (M8)
    rule.enabled = true;
    r = core.Handle("addRule", {{"rule", fw::ToJson(rule)}}, true);
    const std::int64_t id = r["rule"]["id"].get<std::int64_t>();
    CHECK(id == 13);
    CHECK(r["rule"]["category"] == "user" && r["rule"]["builtin"] == false);
    CHECK(r["warnings"].empty());
    const std::string curlHash = r["rule"]["programs"][0]["sha256"].get<std::string>();
    CHECK(fw::FromUtf8(curlHash) ==
          fw::Sha256File(fw::ExpandEnv(L"%SystemRoot%\\System32\\curl.exe")).value_or(L"?"));

    // Programa inexistente: recusado (sem executável não há hash a liberar; M8).
    fw::Rule ghost = rule;
    ghost.name = L"fantasma";
    ghost.programs = {fw::Program::FromPath(L"C:\\nao\\existe.exe")};
    CHECK(ErrorCode([&] { core.Handle("addRule", {{"rule", fw::ToJson(ghost)}}, true); }) ==
          "invalid");
    CHECK(ErrorKey([&] { core.Handle("addRule", {{"rule", fw::ToJson(ghost)}}, true); }) ==
          "program_unreadable");

    // Regra inconsistente: recusada, nada gravado.
    fw::Rule bad = rule;
    bad.protocol = fw::Protocol::Icmp;
    CHECK(ErrorCode([&] { core.Handle("addRule", {{"rule", fw::ToJson(bad)}}, true); }) == "invalid");
    CHECK(core.Handle("listRules", {{"all", true}}, false).size() == 13);

    // Alterar: o hash do programa que continua na regra é mantido.
    rule.id = id;
    rule.remotePorts = fw::ParsePortList(L"443, 8443");
    rule.programs[0].sha256.clear();
    r = core.Handle("updateRule", {{"rule", fw::ToJson(rule)}}, true);
    CHECK(r["rule"]["remotePorts"] == "443, 8443");
    CHECK(r["rule"]["category"] == "user");
    CHECK(r["rule"]["programs"][0]["sha256"] == curlHash);

    // Excluir: regra do produto não; do usuário sim.
    CHECK(ErrorCode([&] { core.Handle("deleteRule", {{"id", 1}}, true); }) == "invalid");
    CHECK(ErrorKey([&] { core.Handle("deleteRule", {{"id", 1}}, true); }) == "builtin_no_delete");
    CHECK(core.Handle("deleteRule", {{"id", id}}, true)["deleted"] == id);
    CHECK(ErrorCode([&] { core.Handle("deleteRule", {{"id", id}}, true); }) == "not_found");
    CHECK(ErrorKey([&] { core.Handle("deleteRule", {{"id", id}}, true); }) == "rule_not_found");
    CHECK(ErrorKey([&] { core.Handle("deleteRule", {{"id", 1}}, false); }) == "forbidden");
    CHECK(core.Handle("listRules", {{"all", true}}, false).size() == 12);

    CHECK(core.Handle("listEvents", {{"last", 10}}, false).empty());
    CHECK(ErrorCode([&] { core.Handle("listEvents", {{"last", -1}}, false); }) == "invalid");
    CHECK(ErrorCode([&] { core.Handle("naoExiste", Json::object(), false); }) == "invalid");
    // Programas negados: sem administrador; criar regra para o programa tira da lista.
    Json dn = core.Handle("denyProgram", {{"path", "C:\\Windows\\System32\\curl.exe"}}, false);
    CHECK(dn["added"] == true && dn["path"] == "c:\\windows\\system32\\curl.exe");
    CHECK(core.Handle("denyProgram", {{"path", "c:\\windows\\system32\\CURL.exe"}}, false)["added"] ==
          false);
    CHECK(ErrorCode([&] { core.Handle("denyProgram", {{"path", " "}}, false); }) == "invalid");
    CHECK(ErrorCode([&] { core.Handle("denyProgram", Json::object(), false); }) == "invalid");
    CHECK(core.Handle("listDenied", Json::object(), false).size() == 1);
    {
        // Um bloqueio gravado por fora (o monitor não roda sem WFP) aparece marcado.
        fw::Database other = fw::Database::Open(TempDbPathNoReset(L"core"));
        fw::BlockEvent e;
        e.time = L"2099-01-01T00:00:00.000Z";
        e.appPath = L"c:\\windows\\system32\\curl.exe";
        e.protocol = 6;
        other.InsertEvent(e);
        e.appPath = L"c:\\outro.exe";
        other.InsertEvent(e);
    }
    const Json evs = core.Handle("listEvents", {{"last", 10}}, false);
    CHECK(evs.size() == 2 && evs[0]["denied"] == true && evs[1]["denied"] == false);

    fw::Rule curl;
    curl.name = L"curl 443";
    curl.direction = fw::Direction::Out;
    curl.protocol = fw::Protocol::Tcp;
    curl.remotePorts = {fw::PortRange::Single(443)};
    curl.programs = {fw::Program::FromPath(L"%SystemRoot%\\System32\\curl.exe")};
    curl.enabled = true;
    Json added = core.Handle("addRule", {{"rule", fw::ToJson(curl)}}, true);
    CHECK(added["undenied"].size() == 1);
    CHECK(core.Handle("listDenied", Json::object(), false).empty());
    CHECK(core.Handle("listEvents", {{"last", 10}}, false)[0]["denied"] == false);
    CHECK(core.Handle("undenyProgram", {{"path", "C:\\Windows\\System32\\curl.exe"}}, false)
              ["removed"] == false);
    // Regra desativada não tira da lista; ao ativar, tira.
    const std::int64_t curlId = added["rule"]["id"].get<std::int64_t>();
    core.Handle("setRuleEnabled", {{"id", curlId}, {"enabled", false}}, true);
    core.Handle("denyProgram", {{"path", "C:\\Windows\\System32\\curl.exe"}}, false);
    CHECK(core.Handle("listDenied", Json::object(), false).size() == 1);
    CHECK(core.Handle("setRuleEnabled", {{"id", curlId}, {"enabled", true}}, true)["undenied"]
              .size() == 1);
    CHECK(core.Handle("listDenied", Json::object(), false).empty());
    core.Handle("deleteRule", {{"id", curlId}}, true);
    core.Stop();
}

// Bloqueio total: liga sem administrador, desliga só com; fica gravado; não mexe nas regras.
void TestLockdown() {
    using fw::Json;
    const Json none = Json::object();
    CHECK(!fw::IsMutatingCommand("lockdown") && fw::IsMutatingCommand("endLockdown"));
    {
        fwsvc::FirewallCore core({TempDbPath(L"lockdown"), false, false});
        core.Start();
        CHECK(core.CurrentMode() == fwsvc::Mode::Normal && core.Handle("status", none, false)["mode"] == "normal");
        CHECK(core.Handle("lockdown", none, false)["changed"] == true);
        CHECK(core.Handle("lockdown", none, false)["changed"] == false);
        CHECK(core.CurrentMode() == fwsvc::Mode::Lockdown && core.Handle("status", none, false)["mode"] == "lockdown");
        CHECK(core.Handle("status", none, false)["rulesEnabled"] == 6);
        CHECK(ErrorCode([&] { core.Handle("endLockdown", none, false); }) == "forbidden");
        CHECK(core.CurrentMode() == fwsvc::Mode::Lockdown);
        core.Stop();
    }
    fwsvc::FirewallCore core({TempDbPathNoReset(L"lockdown"), false, false});
    core.Start();
    CHECK(core.CurrentMode() == fwsvc::Mode::Lockdown);  // continua depois de reiniciar o serviço
    CHECK(core.Handle("endLockdown", none, true)["mode"] == "normal");
    CHECK(core.CurrentMode() == fwsvc::Mode::Normal);
    core.Stop();
    core.Start();
    CHECK(core.CurrentMode() == fwsvc::Mode::Normal);
    core.Stop();
}

// Liberar tudo: ligar exige administrador, desligar não; não fica gravado; não desfaz o bloqueio.
void TestAllowAll() {
    using fw::Json;
    using fwsvc::Mode;
    const auto specs = fw::BuildAllowAllFilters();
    CHECK(specs.size() == 4);
    const auto block = fw::BuildBlockAllFilters();
    for (size_t i = 0; i < specs.size(); ++i) {
        CHECK(specs[i].action == fw::Action::Permit && specs[i].conditions.empty());
        CHECK(specs[i].layer == block[i].layer && specs[i].weight > block[i].weight);
        CHECK(specs[i].lifetime == fw::Lifetime::Session);
    }

    const Json none = Json::object();
    CHECK(fw::IsMutatingCommand("allowAll") && !fw::IsMutatingCommand("endAllowAll"));
    fwsvc::FirewallCore core({TempDbPath(L"allowall"), false, false});
    core.Start();
    CHECK(ErrorCode([&] { core.Handle("allowAll", none, false); }) == "forbidden");
    CHECK(core.CurrentMode() == Mode::Normal);
    CHECK(core.Handle("allowAll", none, true)["mode"] == "allowAll");
    CHECK(core.Handle("endLockdown", none, true)["changed"] == false);
    CHECK(core.Handle("endAllowAll", none, false)["mode"] == "normal");
    // Bloquear tudo vence o liberar tudo, e o endAllowAll (sem administrador) não o desfaz.
    core.Handle("allowAll", none, true);
    CHECK(core.Handle("lockdown", none, false)["mode"] == "lockdown");
    CHECK(core.Handle("endAllowAll", none, false)["changed"] == false);
    CHECK(core.CurrentMode() == Mode::Lockdown);
    // Reiniciar o serviço volta ao normal, mesmo vindo de um bloqueio total.
    CHECK(core.Handle("allowAll", none, true)["mode"] == "allowAll");
    core.Stop();
    core.Start();
    CHECK(core.CurrentMode() == Mode::Normal);
    core.Stop();
}

void TestProgramCheck() {
    // SHA-256 conhecido ("abc") e arquivo inexistente.
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / L"atfw-test-programs";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::wstring abc = (dir / L"abc.txt").wstring();
    std::ofstream(abc, std::ios::binary) << "abc";
    CHECK(fw::Sha256File(abc) ==
          L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(!fw::Sha256File((dir / L"nada.exe").wstring()));

    // Marca do arquivo: igual sem mudança; diferente depois de escrever.
    const fw::FileStamp s1 = fw::ReadFileStamp(abc);
    CHECK(s1.exists && s1.size == 3 && s1 == fw::ReadFileStamp(abc));
    std::ofstream(abc, std::ios::binary | std::ios::app) << "d";
    const fw::FileStamp s2 = fw::ReadFileStamp(abc);
    CHECK(s2.exists && s2 != s1 && s2.size == 4);
    if (s1.usn != 0) {
        CHECK(s2.usn > s1.usn);  // NTFS com diário (o normal no C:)
    }
    CHECK(!fw::ReadFileStamp((dir / L"nada.exe").wstring()).exists);

    // Plano (função pura).
    const auto rule = [](std::int64_t id, bool builtin, bool enabled,
                         std::vector<fw::Program> programs) {
        fw::Rule r;
        r.id = id;
        r.name = L"r" + std::to_wstring(id);
        r.builtin = builtin;
        r.enabled = enabled;
        r.programs = std::move(programs);
        return r;
    };
    const auto path = [](const wchar_t* p, const wchar_t* hash) {
        fw::Program prog = fw::Program::FromPath(p);
        prog.sha256 = hash;
        return prog;
    };
    const std::vector<fw::Rule> rules = {
        rule(1, false, true, {path(L"C:\\igual.exe", L"h1")}),                      // nada
        rule(2, false, true, {path(L"C:\\mudou.exe", L"h1")}),                      // exclui
        rule(3, false, true, {path(L"C:\\mudou.exe", L"h1"), path(L"C:\\igual.exe", L"h1"),
                              fw::Program::FromService(L"Dnscache")}),              // tira 1
        rule(4, false, false, {path(L"C:\\sumiu.exe", L"h1")}),                     // exclui
        rule(5, false, true, {path(L"C:\\novo.exe", L"")}),                         // grava
        rule(6, true, true, {path(L"C:\\mudou.exe", L"h1")}),                       // desativa
        rule(7, true, false, {path(L"C:\\mudou.exe", L"h1")}),                      // nada
        rule(8, false, true, {path(L"C:\\sumiu.exe", L"")}),                        // nada
        rule(9, false, true, {fw::Program::AnyProgram()}),                          // nada
    };
    const auto current = [](const std::wstring& p) -> std::optional<std::wstring> {
        if (p == L"C:\\igual.exe") return L"h1";
        if (p == L"C:\\mudou.exe") return L"h2";
        if (p == L"C:\\novo.exe") return L"h9";
        return std::nullopt;
    };
    using A = fw::ProgramFix::Action;
    const auto fixes = fw::PlanProgramFixes(rules, current);
    CHECK(fixes.size() == 5);
    if (fixes.size() == 5) {
        CHECK(fixes[0].action == A::DeleteRule && fixes[0].ruleId == 2);
        CHECK(fixes[1].action == A::RemoveProgram && fixes[1].ruleId == 3 &&
              fixes[1].path == L"C:\\mudou.exe");
        CHECK(fixes[2].action == A::DeleteRule && fixes[2].ruleId == 4);
        CHECK(fixes[3].action == A::RecordHash && fixes[3].ruleId == 5 && fixes[3].hash == L"h9");
        CHECK(fixes[4].action == A::DisableRule && fixes[4].ruleId == 6);
    }

    // No serviço: executável liberado é trocado -> a regra some; regra com outro programa só
    // perde aquele; hash que faltava é gravado.
    const std::wstring app = (dir / L"app.exe").wstring();
    std::filesystem::copy_file(fw::ExpandEnv(L"%SystemRoot%\\System32\\curl.exe"), app);
    const std::wstring dbPath = TempDbPath(L"programs");
    fwsvc::FirewallCore core({dbPath, false, false});
    core.Start();
    using fw::Json;
    fw::Rule only;
    only.name = L"app";
    only.direction = fw::Direction::Out;
    only.protocol = fw::Protocol::Tcp;
    only.programs = {fw::Program::FromPath(app)};
    only.enabled = true;
    const std::int64_t onlyId = core.Handle("addRule", {{"rule", fw::ToJson(only)}}, true)
                                    ["rule"]["id"].get<std::int64_t>();
    fw::Rule both = only;
    both.name = L"app + curl";
    both.programs.push_back(fw::Program::FromPath(L"%SystemRoot%\\System32\\curl.exe"));
    const std::int64_t bothId = core.Handle("addRule", {{"rule", fw::ToJson(both)}}, true)
                                    ["rule"]["id"].get<std::int64_t>();
    core.CheckPrograms();
    CHECK(core.Handle("listRules", {{"all", true}}, false).size() == 14);  // nada mudou

    std::ofstream(app, std::ios::binary | std::ios::app) << "x";  // "nova versão"
    core.CheckPrograms();
    const Json all = core.Handle("listRules", {{"all", true}}, false);
    CHECK(all.size() == 13);
    bool onlyGone = true;
    for (const auto& r : all) {
        onlyGone = onlyGone && r["id"] != onlyId;
        if (r["id"] == bothId) {
            CHECK(r["programs"].size() == 1);
            CHECK(r["programs"][0]["path"] == "%SystemRoot%\\System32\\curl.exe");
        }
    }
    CHECK(onlyGone);
    const Json status = core.Handle("status", Json::object(), false);
    const Json& warnings = status["warnings"];
    CHECK(warnings.size() == 2);
    // Também com código e parâmetros, para a AtfwUI traduzir.
    const Json& items = status["warningItems"];
    CHECK(items.size() == 2);
    bool deleted = false;
    bool removed = false;
    for (const auto& item : items) {
        deleted = deleted || item["code"] == "exe_changed_deleted";
        removed = removed || item["code"] == "exe_changed_removed";
        CHECK(item["args"].contains("time") && item["args"].contains("rule") &&
              item["args"].contains("path") && item["args"].contains("id"));
        CHECK(item["text"].get<std::string>().starts_with(item["args"]["time"].get<std::string>()));
    }
    CHECK(deleted && removed);

    // Banco antigo (hash vazio): o hash é gravado ao conferir.
    {
        fw::Database other = fw::Database::Open(TempDbPathNoReset(L"programs"));
        fw::Rule old = only;
        old.name = L"antiga";
        old.programs = {fw::Program::FromPath(L"%SystemRoot%\\System32\\curl.exe")};
        other.InsertRule(old);
    }
    core.CheckPrograms();
    const Json after = core.Handle("listRules", {{"all", true}}, false);
    CHECK(after.back()["name"] == "antiga" && after.back()["programs"][0]["sha256"].get<std::string>().size() == 64);
    core.Stop();

    // O vigia (thread de 1 s) percebe a troca sozinho.
    {
        const std::wstring app2 = (dir / L"app2.exe").wstring();
        std::filesystem::copy_file(fw::ExpandEnv(L"%SystemRoot%\\System32\\curl.exe"), app2);
        fwsvc::FirewallCore watched({TempDbPath(L"watch"), false, true});
        watched.Start();
        fw::Rule r2 = only;
        r2.programs = {fw::Program::FromPath(app2)};
        watched.Handle("addRule", {{"rule", fw::ToJson(r2)}}, true);
        CHECK(watched.Handle("listRules", {{"all", true}}, false).size() == 13);
        std::ofstream(app2, std::ios::binary | std::ios::app) << "x";
        Sleep(2500);
        CHECK(watched.Handle("listRules", {{"all", true}}, false).size() == 12);
        watched.Stop();
    }
    std::filesystem::remove_all(dir);
}

}  // namespace

int wmain() {
    fw::InitConsoleUtf8();

    const TestCase tests[] = {
        {L"lista de portas", TestPortList},
        {L"lista de endereços", TestAddressList},
        {L"enums", TestEnums},
        {L"nega tudo", TestBlockAll},
        {L"reconciliação: plano dos filtros", TestPlanFilters},
        {L"tradução regra -> filtros", TestTranslation},
        {L"regras padrão", TestDefaultRules},
        {L"banco SQLite", TestDatabase},
        {L"bloqueios no banco", TestEvents},
        {L"programas negados", TestDenied},
        {L"bloqueios: auxiliares", TestEventHelpers},
        {L"protocolo JSON", TestProtocolJson},
        {L"cliente: servidor do pipe é o serviço", TestPipeServerCheck},
        {L"núcleo do serviço (sem WFP)", TestCore},
        {L"bloqueio total", TestLockdown},
        {L"liberar tudo", TestAllowAll},
        {L"executáveis: hash e conferência (M8)", TestProgramCheck},
    };

    for (const TestCase& t : tests) {
        const int before = g_failures;
        try {
            t.fn();
        } catch (const std::exception& e) {
            ++g_failures;
            std::wprintf(L"  EXCEÇÃO: %s\n", fw::FromUtf8(e.what()).c_str());
        }
        std::wprintf(L"%s %s\n", g_failures == before ? L"[ ok ]" : L"[FALHA]", t.name);
    }
    std::wprintf(L"\n%d verificações, %d falhas\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
