using System.Text.Json.Nodes;
using System.Windows;
using AtfwUI.Localization;
using AtfwUI.Model;
using AtfwUI.Services;
using AtfwUI.Windows;

namespace AtfwUI;

/// <summary>Programa aguardando decisão: o último bloqueio e quantos houve.</summary>
public sealed class PendingNotice(string key, BlockEventItem first)
{
    public string Key { get; } = key;
    public BlockEventItem Last { get; private set; } = first;
    public int Count { get; private set; } = 1;

    public void Add(BlockEventItem e)
    {
        Last = e;
        Count++;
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
    private PendingNotice? _current;
    private NotificationWindow? _window;
    private bool _busy;  // assistente aberto ou pedido em andamento

    /// <summary>Chamado depois de uma decisão (para a janela principal se atualizar).</summary>
    public event Action? DecisionMade;

    public bool Enabled { get; set; } = true;

    public void OnBlock(BlockEventItem e)
    {
        if (!Enabled || !Policy.ShouldNotify(e))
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
            var wizard = RuleWizard.FromEvent(notice.Last);
            if (wizard.ShowDialog() == true)
            {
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
