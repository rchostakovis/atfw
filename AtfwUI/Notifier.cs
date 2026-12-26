using System.Text.Json.Nodes;
using System.Windows;
using AtfwUI.Localization;
using AtfwUI.Model;
using AtfwUI.Services;
using AtfwUI.Windows;

namespace AtfwUI;

/// <summary>
/// Programa aguardando decisão: o último bloqueio, quantos houve e as tentativas distintas
/// (protocolo e porta remota), para o aviso e o assistente mostrarem tudo o que ele tentou.
/// </summary>
public sealed class PendingNotice
{
    private readonly Dictionary<(int Protocol, int Port), BlockEventItem> _attempts = [];

    public PendingNotice(string key, BlockEventItem first)
    {
        Key = key;
        Last = first;
        _attempts[(first.Protocol, first.RemotePort)] = first;
    }

    public string Key { get; }
    public BlockEventItem Last { get; private set; }
    public int Count { get; private set; } = 1;
    public IReadOnlyList<BlockEventItem> Attempts => [.. _attempts.Values];

    public void Add(BlockEventItem e)
    {
        Last = e;
        Count++;
        _attempts[(e.Protocol, e.RemotePort)] = e;
    }
}

/// <summary>
/// Fila de avisos de bloqueio (SPEC 10): um aviso por programa; os demais esperam.
/// Roda na thread da interface.
/// </summary>
public sealed class Notifier
{
    private static readonly TimeSpan SnoozeTime = TimeSpan.FromMinutes(30);

    private readonly List<PendingNotice> _queue = [];
    private readonly Dictionary<string, DateTime> _snoozed = [];
    // Programa liberado -> quando a regra foi gravada (UTC). Bloqueios dele com horário anterior
    // já estavam a caminho (ou na fila) e não geram aviso: a regra nova pode cobri-los.
    private readonly Dictionary<string, DateTimeOffset> _allowedAt = [];
    private PendingNotice? _current;
    private NotificationWindow? _window;
    private bool _busy;  // assistente aberto ou pedido em andamento

    /// <summary>Chamado depois de uma decisão (para a janela principal se atualizar).</summary>
    public event Action? DecisionMade;

    public bool Enabled { get; set; } = true;

    private bool _paused;
    private DateTimeOffset _resumedAt = DateTimeOffset.MinValue;

    /// <summary>
    /// Bloquear tudo ou liberar tudo ligado: as regras não valem, então não há o que decidir. Ao voltar,
    /// os bloqueios de antes (ainda a caminho) também não geram aviso.
    /// </summary>
    public bool Paused
    {
        get => _paused;
        set
        {
            if (_paused == value)
            {
                return;
            }
            _paused = value;
            if (value)
            {
                _queue.Clear();
                TakeCurrent();
            }
            else
            {
                _resumedAt = DateTimeOffset.UtcNow;
            }
        }
    }

    public void OnBlock(BlockEventItem e)
    {
        if (!Enabled || _paused || !Policy.ShouldNotify(e) || IsBefore(e, _resumedAt))
        {
            return;
        }
        var key = Fmt.ProgramKey(e.AppPath);
        if (_snoozed.TryGetValue(key, out var until))
        {
            if (until > DateTime.Now)
            {
                return;
            }
            _snoozed.Remove(key);
        }
        if (IsBeforeAllow(key, e))
        {
            return;
        }
        if (_current?.Key == key)
        {
            _current.Add(e);
            ShowCurrent();
            return;
        }
        var queued = _queue.FirstOrDefault(n => n.Key == key);
        if (queued is not null)
        {
            queued.Add(e);
        }
        else
        {
            _queue.Add(new PendingNotice(key, e));
        }
        if (_current is null)
        {
            ShowNext();
        }
        else
        {
            ShowCurrent();  // atualiza "+N aguardando"
        }
    }

    private void ShowNext()
    {
        if (_busy || _current is not null || _queue.Count == 0)
        {
            return;
        }
        _current = _queue[0];
        _queue.RemoveAt(0);
        ShowCurrent();
    }

    private void ShowCurrent()
    {
        if (_current is null || _busy)
        {
            return;
        }
        _window ??= new NotificationWindow(this);
        _window.Show(_current, _queue.Count);
    }

    private PendingNotice? TakeCurrent()
    {
        var notice = _current;
        _current = null;
        _window?.Hide();
        return notice;
    }

    public void Allow()
    {
        var notice = TakeCurrent();
        if (notice is null)
        {
            return;
        }
        _busy = true;
        try
        {
            var wizard = RuleWizard.FromAttempts(notice.Attempts);
            if (wizard.ShowDialog() == true)
            {
                OnRuleSaved(notice.Last.AppPath);
                DecisionMade?.Invoke();
            }
            else
            {
                Snooze(notice.Key);  // cancelou: não insiste logo em seguida
            }
        }
        finally
        {
            _busy = false;
        }
        ShowNext();
    }

    public async void Deny()
    {
        var notice = TakeCurrent();
        if (notice is null)
        {
            return;
        }
        _busy = true;
        try
        {
            var path = notice.Last.AppPath;
            await Task.Run(() => PipeClient.Call("denyProgram", new JsonObject { ["path"] = path }));
            // Bloqueios do mesmo programa que já estavam na fila.
            _queue.RemoveAll(n => n.Key == notice.Key);
            DecisionMade?.Invoke();
        }
        catch (ServiceException ex)
        {
            MessageBox.Show(Loc.T("Msg_DenyFailed", ex.Message), "Firewall",
                            MessageBoxButton.OK, MessageBoxImage.Error);
            Snooze(notice.Key);
        }
        finally
        {
            _busy = false;
        }
        ShowNext();
    }

    public void Later()
    {
        var notice = TakeCurrent();
        if (notice is not null)
        {
            Snooze(notice.Key);
        }
        ShowNext();
    }

    /// <summary>
    /// Uma regra foi criada para o programa (pelo aviso ou pela janela): os bloqueios dele que
    /// estão na fila ou que ainda chegarem com horário anterior não geram mais aviso. Um destino
    /// que a regra não cobre volta a avisar na próxima tentativa.
    /// </summary>
    public void OnRuleSaved(string appPath)
    {
        var key = Fmt.ProgramKey(appPath);
        var now = DateTimeOffset.UtcNow;
        _allowedAt[key] = now;
        foreach (var old in _allowedAt.Where(p => now - p.Value > TimeSpan.FromMinutes(10)).ToList())
        {
            _allowedAt.Remove(old.Key);
        }
        _queue.RemoveAll(n => n.Key == key);
        if (_current?.Key == key)
        {
            TakeCurrent();
        }
        ShowNext();
    }

    private bool IsBeforeAllow(string key, BlockEventItem e) =>
        _allowedAt.TryGetValue(key, out var allowed) && IsBefore(e, allowed);

    private static bool IsBefore(BlockEventItem e, DateTimeOffset limit) =>
        DateTimeOffset.TryParse(e.Time, System.Globalization.CultureInfo.InvariantCulture,
                                System.Globalization.DateTimeStyles.AssumeUniversal, out var time) &&
        time < limit;

    private void Snooze(string key) => _snoozed[key] = DateTime.Now + SnoozeTime;

    /// <summary>Idioma trocado: refaz o texto do aviso aberto.</summary>
    public void RefreshTexts() => ShowCurrent();

    public void Close()
    {
        if (_window is not null)
        {
            _window.AllowClose = true;
            _window.Close();
        }
        _window = null;
    }
}
