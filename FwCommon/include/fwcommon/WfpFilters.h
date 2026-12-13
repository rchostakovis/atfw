#pragma once
// Tradução regra → filtros WFP (SPEC 5.3 / 5.4) e aplicação no engine.

#include "fwcommon/Rule.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace fw {

// As 4 camadas ALE usadas (SPEC 5.2).
enum class Layer { ConnectV4, ConnectV6, RecvAcceptV4, RecvAcceptV6 };

enum class Action { Permit, Block };

// Peso dos filtros dentro da sublayer (FWP_UINT8, 0–15).
inline constexpr std::uint8_t kBlockAllWeight = 0;
inline constexpr std::uint8_t kPermitWeight = 8;

struct Condition {
    enum class Field { Protocol, RemotePort, LocalPort, IcmpType, Flags };
    Field field;
    std::uint32_t first = 0;  // Protocol: número do protocolo; Flags: máscara; portas/tipos: início
    std::uint32_t last = 0;   // portas/tipos: fim (== first para valor único)
};

// Descrição de um filtro, independente da WFP (testável sem privilégios).
// Condições do mesmo campo são combinadas com OU pela WFP; campos diferentes, com E.
struct FilterSpec {
    Layer layer;
    Action action;
    std::uint8_t weight;
    std::wstring name;
    std::vector<Condition> conditions;
};

// Os 4 filtros "nega tudo" (BLOCK sem condições, peso mínimo).
std::vector<FilterSpec> BuildBlockAllFilters();

// Filtros PERMIT de uma regra. Lança std::invalid_argument se a regra for inconsistente
// (ex.: portas com protocolo que não é TCP/UDP).
std::vector<FilterSpec> BuildRuleFilters(const Rule& rule);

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

// Cria o provider e a sublayer do firewall (não persistentes).
void AddProviderAndSublayer(HANDLE engine);

// Cria um filtro na sublayer do firewall e retorna o filterId.
std::uint64_t AddFilter(HANDLE engine, const FilterSpec& spec);

}  // namespace fw
