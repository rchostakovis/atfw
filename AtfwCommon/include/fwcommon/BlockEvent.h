#pragma once
// Bloqueio registrado (SPEC 5.6): uma conexão barrada pelo nega-tudo do firewall.

#include "fwcommon/Rule.h"

#include <cstdint>
#include <string>

namespace fw {

struct BlockEvent {
    std::int64_t id = 0;        // 0 = ainda não gravado
    std::wstring time;          // ISO 8601 UTC com milissegundos: 2026-12-13T23:29:19.123Z
    Direction direction = Direction::Out;  // Out ou In
    std::wstring appPath;       // caminho do executável (DOS se possível; vazio se desconhecido)
    std::uint8_t protocol = 0;  // número IP (6 TCP, 17 UDP, 1 ICMP, 58 ICMPv6)
    std::wstring localAddress;
    std::uint16_t localPort = 0;  // ICMP: tipo
    std::wstring remoteAddress;
    std::uint16_t remotePort = 0;  // ICMP: código
    std::wstring layer;            // CONNECT_V4, RECV_ACCEPT_V6, ...
    std::uint64_t filterId = 0;
    bool denied = false;  // o programa está na lista de negados (não gravado; calculado ao enviar)
};

// Programa que recebeu "Não liberar" (SPEC 10): continua bloqueado e não gera mais aviso.
struct DeniedProgram {
    std::wstring path;           // chave do programa (ProgramKey)
    std::wstring deniedAt;       // ISO 8601 UTC
    std::wstring lastBlockedAt;  // último bloqueio registrado (ISO 8601 UTC) ou vazio
    std::int64_t blockedSince = 0;  // bloqueios registrados desde a decisão
};

// "TCP", "UDP", "ICMP", "ICMPv6" ou o número.
std::wstring ProtocolName(std::uint8_t protocol);

// Converte o horário ISO UTC para a hora local "AAAA-MM-DD HH:MM:SS" (ou o texto original).
std::wstring LocalTimeText(const std::wstring& isoUtc);

// Aviso do serviço que começa com o horário ISO UTC ("2026-12-19T20:23:01Z texto"): troca esse
// horário pela hora local. Outros textos voltam iguais.
std::wstring LocalizeLeadingTime(const std::wstring& text);

}  // namespace fw
