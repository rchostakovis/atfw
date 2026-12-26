#pragma once
// Tradução regra → filtros WFP (SPEC 5.3 / 5.4) e aplicação no engine.

#include "fwcommon/Rule.h"
#include "fwcommon/Warning.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace fw {

// As 4 camadas ALE usadas (SPEC 5.2).
enum class Layer { ConnectV4, ConnectV6, RecvAcceptV4, RecvAcceptV6 };

enum class Action { Permit, Block };

// Tempo de vida do filtro na WFP (SPEC 5.5).
//   Session:    some com a sessão (dinâmica: `atfw test-run` e as permissões do serviço).
//   Persistent: sobrevive ao serviço parado e ao reinício, até ser apagado (serviço, M7b).
//   BootTime:   vale do início do driver de rede até o BFE subir (só o nega-tudo).
enum class Lifetime { Session, Persistent, BootTime };

// Peso dos filtros dentro da sublayer (FWP_UINT8, 0–15).
inline constexpr std::uint8_t kBlockAllWeight = 0;
inline constexpr std::uint8_t kPermitWeight = 8;

struct Condition {
    enum class Field {
        Protocol,
        RemotePort,
        LocalPort,
        IcmpType,
        Flags,
        AppId,          // text = caminho completo do executável, ou "System" (first == 1)
        UserId,         // text = SID do serviço (S-1-5-80-...); label = nome do serviço
        RemoteAddress,  // address
    };
    Field field;
    std::uint32_t first = 0;  // Protocol: número; Flags: máscara; portas/tipos: início; AppId: 1 = "System"
    std::uint32_t last = 0;   // portas/tipos: fim (== first para valor único)
    std::wstring text;
    std::wstring label;
    IpNetwork address{};
};

// Descrição de um filtro, independente da WFP (testável sem privilégios).
// Condições do mesmo campo são combinadas com OU pela WFP; campos diferentes, com E.
struct FilterSpec {
    Layer layer;
    Action action;
    std::uint8_t weight;
    std::wstring name;
    std::vector<Condition> conditions;
    Lifetime lifetime = Lifetime::Session;
    GUID key{};  // filterKey fixa; GUID_NULL = a WFP gera uma
};

// Os 4 filtros "nega tudo" (BLOCK sem condições, peso mínimo), um por camada, na ordem de Layer.
// Persistent e BootTime usam as chaves fixas de Guids.h (kBlockAllKeys / kBootBlockKeys).
std::vector<FilterSpec> BuildBlockAllFilters(Lifetime lifetime = Lifetime::Session);

// "Liberar tudo" (SPEC 5.9): 4 filtros PERMIT sem condições, um por camada, sempre de sessão (somem
// com o serviço).
std::vector<FilterSpec> BuildAllowAllFilters();

// Filtros PERMIT de uma regra: um por programa e por camada. Lança std::invalid_argument se a
// regra for inconsistente (ex.: portas com protocolo que não é TCP/UDP). Programas que não podem
// ser usados agora (executável ausente, serviço inexistente) são pulados com um aviso em
// `warnings`; se nenhum sobrar, a regra não gera filtros.
std::vector<FilterSpec> BuildRuleFilters(const Rule& rule, std::vector<Warning>& warnings);
// O mesmo, com os avisos só em texto (inglês).
std::vector<FilterSpec> BuildRuleFilters(const Rule& rule, std::vector<std::wstring>& warnings);

// Aviso sobre uma regra: parâmetros rule, ruleKey (se for de fábrica) e id (se tiver), mais `extra`.
Warning RuleWarning(std::string code, const Rule& rule, std::wstring text,
                    std::vector<std::pair<std::string, std::wstring>> extra = {});

const wchar_t* LayerName(Layer layer);
std::wstring Describe(const FilterSpec& spec);

// --- Operações na WFP (exigem administrador). Lançam WfpError em falha. ---

// Transação RAII: aborta no destrutor se Commit() não foi chamado (SPEC 13.2).
class WfpTransaction {
public:
    explicit WfpTransaction(HANDLE engine);
    ~WfpTransaction();
    WfpTransaction(const WfpTransaction&) = delete;
    WfpTransaction& operator=(const WfpTransaction&) = delete;

    void Commit();

private:
    HANDLE engine_;
    bool active_ = false;
};

// Cria o provider e a sublayer do firewall (persistentes, para o serviço; ou da sessão).
void AddProvider(HANDLE engine, bool persistent);
void AddSublayer(HANDLE engine, bool persistent);
void AddProviderAndSublayer(HANDLE engine, bool persistent = false);

// Cria um filtro na sublayer do firewall e retorna o filterId.
std::uint64_t AddFilter(HANDLE engine, const FilterSpec& spec);

}  // namespace fw
