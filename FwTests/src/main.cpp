// Testes de unidade do FwCommon que não exigem administrador nem tocam na WFP:
// parse/format de regras, tradução regra -> filtros e banco SQLite.
// Uso: FwTests.exe   (código de saída 0 = tudo passou)

#include "fwcommon/Console.h"
#include "fwcommon/Database.h"
#include "fwcommon/DefaultRules.h"
#include "fwcommon/NetEvents.h"
#include "fwcommon/RuleText.h"
#include "fwcommon/Text.h"
#include "fwcommon/WfpFilters.h"

#include <windows.h>

#include <cstdio>
#include <cwctype>
#include <filesystem>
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
    }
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
    CHECK(rules.size() == 17);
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
    CHECK(enabled == 10);
}

void TestDatabase() {
    const std::wstring path = TempDbPath(L"db");
    {
        fw::Database db = fw::Database::Open(path);
        CHECK(db.WasCreated());
        CHECK(db.SchemaVersion() == fw::kSchemaVersion);
        CHECK(db.LoadRules(false).size() == 17);
        CHECK(db.LoadRules(true).size() == 10);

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
        CHECK(all.size() == 18);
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
        CHECK(db.LoadRules(false).size() == 18);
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
    CHECK(mapper.ToDosPath(sys) == L"C:\\windows\\system32\\curl.exe");
    std::wstring lower = sys;
    for (auto& c : lower) c = static_cast<wchar_t>(towlower(c));
    CHECK(mapper.ToDosPath(lower) == L"C:\\windows\\system32\\curl.exe");
    CHECK(mapper.ToDosPath(L"\\device\\naoexiste\\x.exe") == L"\\device\\naoexiste\\x.exe");
}

}  // namespace

int wmain() {
    fw::InitConsoleUtf8();

    const TestCase tests[] = {
        {L"lista de portas", TestPortList},
        {L"lista de endereços", TestAddressList},
        {L"enums", TestEnums},
        {L"nega tudo", TestBlockAll},
        {L"tradução regra -> filtros", TestTranslation},
        {L"regras padrão", TestDefaultRules},
        {L"banco SQLite", TestDatabase},
        {L"bloqueios no banco", TestEvents},
        {L"bloqueios: auxiliares", TestEventHelpers},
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
