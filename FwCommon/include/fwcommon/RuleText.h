#pragma once
// Conversão entre o modelo de regra e texto (banco, CLI, JSON do pipe).
// As funções Parse* lançam std::invalid_argument com mensagem em português (UTF-8).

#include "fwcommon/Rule.h"

#include <string>
#include <string_view>
#include <vector>

namespace fw {

const wchar_t* ToText(Category v);
const wchar_t* ToText(Direction v);
const wchar_t* ToText(Protocol v);
const wchar_t* ToText(ProgramKind v);

Category ParseCategory(std::wstring_view text);
Direction ParseDirection(std::wstring_view text);
Protocol ParseProtocol(std::wstring_view text);
ProgramKind ParseProgramKind(std::wstring_view text);

// "80, 443, 1024-65535" <-> lista de faixas. Texto vazio = lista vazia. Portas 0–65535.
std::vector<PortRange> ParsePortList(std::wstring_view text);
std::wstring FormatPortList(const std::vector<PortRange>& ports);

// "10.0.0.0/8, 192.168.1.10, 2001:db8::/32" <-> lista de redes. Sem prefixo = host (/32 ou /128).
IpNetwork ParseIpNetwork(std::wstring_view text);
std::vector<IpNetwork> ParseAddressList(std::wstring_view text);
std::wstring FormatIpNetwork(const IpNetwork& net);
std::wstring FormatAddressList(const std::vector<IpNetwork>& nets);

// Descrição curta de um programa: "qualquer", "serviço Dnscache", "System" ou o caminho.
std::wstring Describe(const Program& program);

}  // namespace fw
