using System.Text.Json.Nodes;
using AtfwUI.Model;

namespace AtfwUI.Services;

/// <summary>
/// Assinatura dos bloqueios (subscribeEvents) numa thread própria, com reconexão automática.
/// Os eventos chegam nessa thread: quem assina deve passar para a thread da interface.
/// </summary>
public sealed class EventSubscription : IDisposable
{
    private readonly CancellationTokenSource _cts = new();
    private readonly object _lock = new();
    private PipeClient? _client;
    private Thread? _thread;

    public event Action<BlockEventItem>? EventReceived;
    public event Action<bool>? ConnectionChanged;
    /// <summary>Modo (normal, bloquear tudo, liberar tudo): ao conectar e a cada mudança (inclusive pelo atfw.exe).</summary>
    public event Action<FirewallMode>? ModeReceived;

    public bool Connected { get; private set; }

    public void Start()
    {
        _thread = new Thread(Run) { IsBackground = true, Name = "AtfwUI events" };
        _thread.Start();
    }

    private void Run()
    {
        var token = _cts.Token;
        while (!token.IsCancellationRequested)
        {
            try
            {
                var client = new PipeClient();
                lock (_lock)
                {
                    _client = client;
                }
                client.Connect(2000);
                client.Request("subscribeEvents");
                SetConnected(true);
                while (!token.IsCancellationRequested)
                {
                    var message = client.ReadMessage();
                    if (message is null)
                    {
                        break;
                    }
                    if (message["mode"] is JsonValue m && m.TryGetValue<string>(out var mode))
                    {
                        ModeReceived?.Invoke(mode switch
                        {
                            "lockdown" => FirewallMode.Lockdown,
                            "allowAll" => FirewallMode.AllowAll,
                            _ => FirewallMode.Normal,
                        });
                    }
                    if (message["event"] is JsonObject e)
                    {
                        try
                        {
                            EventReceived?.Invoke(new BlockEventItem(e));
                        }
                        catch (Exception ex)
                        {
                            System.Diagnostics.Debug.WriteLine("AtfwUI: erro ao tratar bloqueio: " + ex);
                        }
                    }
                }
            }
            catch (ServiceException)
            {
                // serviço parado ou reiniciando: tenta de novo
            }
            catch (Exception ex) when (!token.IsCancellationRequested)
            {
                // Nada nesta thread pode derrubar a AtfwUI: registra e tenta de novo.
                System.Diagnostics.Debug.WriteLine("AtfwUI: erro na assinatura de bloqueios: " + ex);
            }
            finally
            {
                lock (_lock)
                {
                    _client?.Dispose();
                    _client = null;
                }
                SetConnected(false);
            }
            token.WaitHandle.WaitOne(TimeSpan.FromSeconds(3));
        }
    }

    private void SetConnected(bool value)
    {
        if (Connected != value)
        {
            Connected = value;
            ConnectionChanged?.Invoke(value);
        }
    }

    public void Dispose()
    {
        _cts.Cancel();
        lock (_lock)
        {
            _client?.Dispose();  // desbloqueia a leitura
        }
        _thread?.Join(TimeSpan.FromSeconds(2));
        _cts.Dispose();
    }
}
