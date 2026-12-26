#pragma once
// Núcleo do serviço: dono do banco e dos filtros WFP (SPEC 4, 13.5). Thread-safe.

#include "fwcommon/Database.h"
#include "fwcommon/NetEvents.h"
#include "fwcommon/ProgramCheck.h"
#include "fwcommon/Protocol.h"
#include "fwcommon/Warning.h"
#include "fwcommon/WfpCleanup.h"
#include "fwcommon/WfpEngine.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fwsvc {

// Erro de um pedido, devolvido ao cliente como {"ok": false, "code": ..., "error": ...}.
class RequestError : public std::runtime_error {
public:
    // message: texto em inglês. key + args (opcionais): para o cliente traduzir (AtfwUI).
    RequestError(std::string code, const std::string& message, std::string key = {},
                 fw::Json args = fw::Json::object())
        : std::runtime_error(message), code_(std::move(code)), key_(std::move(key)),
          args_(std::move(args)) {}
    [[nodiscard]] const std::string& Code() const noexcept { return code_; }
    [[nodiscard]] const std::string& Key() const noexcept { return key_; }
    [[nodiscard]] const fw::Json& Args() const noexcept { return args_; }

private:
    std::string code_;
    std::string key_;
    fw::Json args_;
};

// O que vale no momento. Lockdown (SPEC 5.8): nada passa. AllowAll (SPEC 5.9): tudo passa.
enum class Mode { Normal, Lockdown, AllowAll };
const char* ToText(Mode mode);  // "normal", "lockdown", "allowAll"

class FirewallCore {
public:
    struct Options {
        std::wstring dbPath;  // vazio = banco padrão
        bool useWfp = true;   // false: só banco e pipe (testes sem administrador)
        bool watchFiles = true;  // vigia os executáveis liberados a cada segundo (M8)
    };

    explicit FirewallCore(Options options);
    ~FirewallCore();
    FirewallCore(const FirewallCore&) = delete;
    FirewallCore& operator=(const FirewallCore&) = delete;

    // Abre o banco e a WFP e aplica as regras ativas. Lança em falha.
    void Start();
    // Para o monitor e fecha a sessão. Os filtros persistentes continuam valendo (SPEC 5.5).
    void Stop() noexcept;

    // M8: confere agora os executáveis das regras (o vigia faz isso sozinho a cada segundo
    // quando algum arquivo muda) e reaplica as regras se alguma mudou. Para testes.
    void CheckPrograms();

    // Executa um comando do protocolo. `elevatedAdmin`: o cliente é administrador elevado.
    // Lança RequestError.
    fw::Json Handle(const std::string& cmd, const fw::Json& args, bool elevatedAdmin);

    // Assinantes de bloqueios (subscribeEvents). O callback roda na thread de eventos da WFP:
    // deve ser rápido e não bloquear.
    using EventSink = std::function<void(const fw::BlockEvent&)>;
    int Subscribe(EventSink sink);
    void Unsubscribe(int token);

    // Sem mutex: consultado pelas assinaturas.
    [[nodiscard]] Mode CurrentMode() const noexcept { return mode_; }

private:
    struct Applied {
        std::vector<std::uint64_t> permitIds;
        std::vector<fw::Warning> warnings;
        size_t activeRules = 0;
    };

    // Reconciliação (SPEC 5.5): numa transação da sessão estática, garante provider, sublayer e
    // nega-tudo persistentes e apaga os demais filtros do provider (menos as permissões atuais);
    // noutra, da sessão dinâmica, troca as permissões pelas do banco. Por fim cria os nega-tudo de
    // boot que faltarem (falha = só aviso).
    // Exige mutex_. Lança WfpError (estado anterior mantido) ou DatabaseError.
    void ApplyLocked();

    // M8 (SPEC 7.3): confere o hash dos executáveis das regras e corrige o banco: grava o hash
    // que faltar; programa que mudou tira a liberação (regra do usuário excluída ou sem aquele
    // programa; regra de fábrica desativada). Exige mutex_. Retorna true se alguma regra mudou.
    bool CheckProgramsLocked();
    // Hash atual de um caminho de programa, pelo cache (recalcula só se a marca do arquivo mudou).
    std::optional<std::wstring> CurrentHashLocked(const std::wstring& path);
    // Preenche o hash dos programas de caminho de uma regra nova/alterada; `before`: a regra como
    // estava (mantém o hash de um programa que continua nela). Lança std::invalid_argument se um
    // executável não existir.
    void HashRulePrograms(fw::Rule& rule, const fw::Rule* before);
    void WatchFiles(std::stop_token stop);
    bool FilesChangedLocked();
    void EnsureProviderAndSublayer(const fw::ProviderObjects& found);
    void OnBlock(const fw::BlockEvent& event);

    fw::Json Status();
    fw::Json ListRules(const fw::Json& args);
    fw::Json SetRuleEnabled(const fw::Json& args);
    fw::Json AddRule(const fw::Json& args);
    fw::Json UpdateRule(const fw::Json& args);
    fw::Json DeleteRule(const fw::Json& args);
    fw::Json ListEvents(const fw::Json& args);
    fw::Json ClearEvents();
    // Muda de `from` para `to`; em outro modo que não `from`, nada muda. Sem `from`: de qualquer um.
    fw::Json SetMode(std::optional<Mode> from, Mode to);
    fw::Json ListDenied();
    fw::Json DenyProgram(const fw::Json& args);
    fw::Json UndenyProgram(const fw::Json& args);

    // Tira da lista de negados os programas (caminhos) de uma regra ativa: liberar é a decisão
    // contrária a "Não liberar". Exige mutex_. Devolve os caminhos retirados.
    std::vector<std::wstring> UndenyRulePrograms(const fw::Rule& rule);
    bool IsDeniedLocked(const std::wstring& appPath) const;

    // Muda o banco com `change` e reaplica os filtros; se a WFP falhar, desfaz a mudança.
    void ChangeAndApply(const std::function<void()>& change, const std::function<void()>& undo);
    std::vector<fw::Warning> Validate(const fw::Rule& rule);
    fw::Rule RequireRule(std::int64_t id);

    Options options_;
    std::mutex mutex_;  // banco + WFP
    std::optional<fw::Database> db_;
    fw::WfpEngine engine_;        // sessão estática: provider, sublayer, nega-tudo persistente e de boot
    fw::WfpEngine permitEngine_;  // sessão DINÂMICA: as permissões somem quando o serviço termina
    std::unique_ptr<fw::NetEventCollection> collection_;
    fw::NetEventMonitor monitor_;
    std::unordered_map<std::uint64_t, fw::Layer> blockFilters_;  // nega-tudo persistentes
    size_t bootFilters_ = 0;
    std::optional<fw::Warning> bootWarning_;  // falha ao criar os filtros de boot
    bool monitoring_ = false;
    Applied applied_;
    std::unordered_set<std::wstring> denied_;  // chaves (ProgramKey) da lista de negados
    // Só o Lockdown fica no banco (settings: lockdown): o AllowAll acaba quando o serviço para.
    std::atomic<Mode> mode_ = Mode::Normal;
    std::wstring startedAt_;

    struct WatchedFile {
        std::wstring expanded;  // caminho com as %VARIÁVEIS% expandidas
        fw::FileStamp stamp;
        std::optional<std::wstring> hash;
    };
    std::unordered_map<std::wstring, WatchedFile> files_;  // por ProgramKey
    std::vector<fw::Warning> programWarnings_;  // liberações retiradas desde o início
    std::jthread watcher_;

    std::mutex sinksMutex_;
    std::map<int, EventSink> sinks_;
    int nextSink_ = 1;
};

}  // namespace fwsvc
