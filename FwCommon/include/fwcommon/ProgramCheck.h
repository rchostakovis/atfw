#pragma once
// M8: o executável de um programa liberado é identificado pelo caminho E pelo SHA-256.
// Se o arquivo mudar (atualização, substituição, exclusão), a liberação deixa de valer:
// a regra do usuário é excluída (ou só perde aquele programa) e a de fábrica é desativada.
// Não há "aprovar a mudança": o programa volta a ser um desconhecido (SPEC 7.3).

#include "fwcommon/Rule.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace fw {

// SHA-256 do arquivo em hexadecimal minúsculo; nullopt se não existir ou não puder ser lido.
std::optional<std::wstring> Sha256File(const std::wstring& path);

// Marca barata de um arquivo, para saber se ele pode ter mudado sem recalcular o hash: id do
// arquivo, tamanho, datas e o USN do NTFS (número da última alteração no diário do volume, que
// um programa comum não consegue forjar; 0 se o volume não tiver diário).
struct FileStamp {
    bool exists = false;
    std::uint64_t volume = 0;
    std::array<std::uint8_t, 16> fileId{};
    std::int64_t size = 0;
    std::int64_t lastWrite = 0;
    std::int64_t change = 0;
    std::int64_t usn = 0;
    friend bool operator==(const FileStamp&, const FileStamp&) = default;
};

FileStamp ReadFileStamp(const std::wstring& path);

// O que fazer com um programa (caminho) de uma regra depois de conferir o arquivo.
struct ProgramFix {
    enum class Action {
        RecordHash,     // hash ainda não gravado (banco antigo ou regra de fábrica): grava o atual
        RemoveProgram,  // regra do usuário com outros programas: tira só este
        DeleteRule,     // regra do usuário sem outro programa: exclui a regra
        DisableRule,    // regra de fábrica (não pode ser excluída): desativa
    };
    Action action = Action::RecordHash;
    std::int64_t ruleId = 0;
    std::wstring ruleName;
    std::wstring path;  // como está na regra (pode ter %VARIÁVEIS%)
    std::wstring hash;  // RecordHash: o hash a gravar
};

// Função que devolve o hash atual do arquivo de um caminho (nullopt = não existe / ilegível).
using CurrentHash = std::function<std::optional<std::wstring>(const std::wstring& path)>;

// Planeja as correções (função pura, testável). Para cada programa de caminho:
// - hash gravado vazio e arquivo legível: RecordHash;
// - hash gravado diferente do atual (ou arquivo sumiu): o programa mudou. Regra do usuário:
//   RemoveProgram para cada programa mudado, ou um único DeleteRule se não sobrar nenhum
//   programa; regra de fábrica ativa: DisableRule (desativada: nada, ativá-la regrava o hash).
std::vector<ProgramFix> PlanProgramFixes(const std::vector<Rule>& rules, const CurrentHash& current);

}  // namespace fw
