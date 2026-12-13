#pragma once
// GUIDs fixos do firewall na WFP. Definidos UMA única vez aqui (SPEC 13.4).
// Não alterar: filtros persistentes (a partir da M7) e o `fw panic` dependem deles.

#include <guiddef.h>

namespace fw {

// Provider do firewall: {552D98EE-1224-4339-A7E6-84D5BE1FCD43}
inline constexpr GUID kProviderKey = {
    0x552d98ee, 0x1224, 0x4339, {0xa7, 0xe6, 0x84, 0xd5, 0xbe, 0x1f, 0xcd, 0x43}};

// Sublayer do firewall: {779D4EBC-BD57-4F23-BA47-336343213989}
inline constexpr GUID kSublayerKey = {
    0x779d4ebc, 0xbd57, 0x4f23, {0xba, 0x47, 0x33, 0x63, 0x43, 0x21, 0x39, 0x89}};

// Peso da sublayer (alto, para ser avaliada antes das demais).
inline constexpr unsigned short kSublayerWeight = 0xFFFF;

}  // namespace fw
