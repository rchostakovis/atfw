#pragma once
// Tabela de regras padrão (SPEC 7.1) e detecção de programas (SPEC 7.2, `fw detect`).

#include "fwcommon/Rule.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace fw {

enum class ProgramGroup { Browsers, SshClients, FtpClients, EmailClients };

inline constexpr ProgramGroup kProgramGroups[] = {
    ProgramGroup::Browsers, ProgramGroup::SshClients, ProgramGroup::FtpClients,
    ProgramGroup::EmailClients};

// Nome do grupo no protocolo ("browsers", "ssh", "ftp", "email") e para exibição.
const char* ProgramGroupKey(ProgramGroup group);
const wchar_t* ProgramGroupLabel(ProgramGroup group);

// Grupo cujos programas preenchem a regra do produto `builtinKey` (http/https: navegadores...).
std::optional<ProgramGroup> GroupForBuiltinRule(const std::wstring& builtinKey);

// Pastas dos perfis de usuários desta máquina (registro ProfileList), sem as contas de
// sistema (SYSTEM, LocalService, NetworkService). Só as que existem.
std::vector<std::wstring> UserProfileDirs();

// Caminhos candidatos do grupo: os da máquina (com %VARIÁVEIS%, ex.: %ProgramFiles%) e, para
// cada pasta de perfil, as instalações por usuário (AppData\Local).
std::vector<std::wstring> CandidatePaths(ProgramGroup group,
                                         const std::vector<std::wstring>& profileDirs);

// Nomes de executável do grupo procurados em "App Paths" do registro.
std::vector<std::wstring> AppPathNames(ProgramGroup group);

// Executáveis do grupo que existem nesta máquina: candidatos + App Paths (HKLM), expandidos e
// sem repetição (comparação sem diferenciar maiúsculas).
std::vector<std::wstring> DetectInstalledPrograms(ProgramGroup group);
std::vector<std::wstring> DetectInstalledPrograms(ProgramGroup group,
                                                  const std::vector<std::wstring>& profileDirs);

// `path` fica dentro de uma das pastas de perfil (gravável pelo usuário, SPEC 7.3).
bool IsUnderProfile(const std::wstring& path, const std::vector<std::wstring>& profileDirs);

// Mudança nos programas de uma regra do produto feita pela detecção.
struct DetectionChange {
    std::int64_t ruleId = 0;
    std::wstring builtinKey;
    std::wstring name;
    ProgramGroup group = ProgramGroup::Browsers;
    std::vector<std::wstring> added;    // caminhos acrescentados
    std::vector<std::wstring> removed;  // caminhos retirados (arquivo não existe mais)

    [[nodiscard]] bool Changed() const { return !added.empty() || !removed.empty(); }
};

// Atualiza os programas das regras do produto ligadas a um grupo (http, https, ssh, ftp,
// email): acrescenta os detectados que faltam e retira os caminhos cujo arquivo não existe.
// Programas de outros tipos (serviço, qualquer...) e caminhos existentes são mantidos.
// Devolve uma entrada por regra do produto ligada a grupo, mesmo sem mudança.
std::vector<DetectionChange> ApplyDetectedPrograms(
    std::vector<Rule>& rules, const std::function<std::vector<std::wstring>(ProgramGroup)>& detected,
    const std::function<bool(const std::wstring&)>& exists);

// As regras da tabela 7.1, com os programas detectados preenchidos.
std::vector<Rule> DefaultRules();

}  // namespace fw
