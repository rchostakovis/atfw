using System.IO;
using System.IO.Pipes;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Text;
using System.Text.Json.Nodes;
using AtfwUI.Localization;

namespace AtfwUI.Services;

/// <summary>Erro devolvido pelo serviço ({"ok": false, "code": ..., "error": ...}) ou de conexão.</summary>
public sealed class ServiceException(string code, string message, string key = "") : Exception(message)
{
    /// <summary>Chave de tradução enviada pelo serviço (vazia se não houver).</summary>
    public string Key { get; } = key;

    /// <summary>forbidden, not_found, invalid, internal, unavailable ou untrusted (o servidor do pipe não é o serviço).</summary>
    public string Code { get; } = code;
}

/// <summary>
/// Cliente do named pipe do AtfwService (SPEC 8): JSON delimitado por linha, UTF-8.
/// Uma instância = uma conexão; não é thread-safe.
/// </summary>
public sealed class PipeClient : IDisposable
{
    private NamedPipeClientStream? _pipe;
    private StreamReader? _reader;
    private StreamWriter? _writer;
    private int _nextId = 1;

    /// <summary>Nome curto do pipe: AtfwService, ou ATFW_PIPE (desenvolvimento e testes).</summary>
    public static string PipeName()
    {
        const string prefix = @"\\.\pipe\";
        var env = Environment.GetEnvironmentVariable("ATFW_PIPE");
        if (string.IsNullOrWhiteSpace(env))
        {
            return "AtfwService";
        }
        return env.StartsWith(prefix, StringComparison.OrdinalIgnoreCase) ? env[prefix.Length..] : env;
    }

    public void Connect(int timeoutMs = 3000)
    {
        // Identification: o serviço verifica quem somos (administrador elevado?), mas não age como nós.
        var pipe = new NamedPipeClientStream(".", PipeName(), PipeDirection.InOut, PipeOptions.None,
                                             TokenImpersonationLevel.Identification);
        try
        {
            pipe.Connect(timeoutMs);
        }
        catch (Exception ex) when (ex is TimeoutException or IOException or UnauthorizedAccessException)
        {
            pipe.Dispose();
            throw new ServiceException("unavailable", Loc.T("Err_ServiceNotRunning"));
        }
        try
        {
            VerifyServer(pipe);
        }
        catch
        {
            pipe.Dispose();
            throw;
        }
        _pipe = pipe;
        var utf8 = new UTF8Encoding(false);
        _reader = new StreamReader(pipe, utf8, false, 64 * 1024, leaveOpen: true);
        _writer = new StreamWriter(pipe, utf8, 64 * 1024, leaveOpen: true) { AutoFlush = false, NewLine = "\n" };
    }

    /// <summary>
    /// Com o serviço parado (ou no boot, antes dele), outro programa pode criar o pipe com o nome do
    /// serviço. Só vale se quem atende é o processo que o gerenciador de serviços diz ser o
    /// AtfwService (igual a fw::PipeClient::VerifyServer no C++). Com ATFW_PIPE (testes) não confere.
    /// </summary>
    private static void VerifyServer(NamedPipeClientStream pipe)
    {
        if (!string.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("ATFW_PIPE")))
        {
            return;
        }
        var known = Native.GetNamedPipeServerProcessId(pipe.SafePipeHandle, out var server);
        var service = ServiceProcessId();
        if (known && service != 0 && server == service)
        {
            return;
        }
        throw new ServiceException("untrusted", Loc.T("Err_UntrustedServer", server));
    }

    /// <summary>Processo do serviço AtfwService segundo o gerenciador de serviços (0 se parado ou inacessível).</summary>
    private static uint ServiceProcessId()
    {
        var scm = Native.OpenSCManagerW(null, null, Native.SC_MANAGER_CONNECT);
        if (scm == IntPtr.Zero)
        {
            return 0;
        }
        try
        {
            var service = Native.OpenServiceW(scm, "AtfwService", Native.SERVICE_QUERY_STATUS);
            if (service == IntPtr.Zero)
            {
                return 0;
            }
            try
            {
                var buffer = new byte[Marshal.SizeOf<Native.SERVICE_STATUS_PROCESS>()];
                if (!Native.QueryServiceStatusEx(service, Native.SC_STATUS_PROCESS_INFO, buffer, buffer.Length, out _))
                {
                    return 0;
                }
                var status = MemoryMarshal.Read<Native.SERVICE_STATUS_PROCESS>(buffer);
                return status.CurrentState == Native.SERVICE_STOPPED ? 0 : status.ProcessId;
            }
            finally
            {
                Native.CloseServiceHandle(service);
            }
        }
        finally
        {
            Native.CloseServiceHandle(scm);
        }
    }

    private static class Native
    {
        public const uint SC_MANAGER_CONNECT = 0x0001;
        public const uint SERVICE_QUERY_STATUS = 0x0004;
        public const int SC_STATUS_PROCESS_INFO = 0;
        public const uint SERVICE_STOPPED = 1;

        [StructLayout(LayoutKind.Sequential)]
        public struct SERVICE_STATUS_PROCESS
        {
            public uint ServiceType;
            public uint CurrentState;
            public uint ControlsAccepted;
            public uint Win32ExitCode;
            public uint ServiceSpecificExitCode;
            public uint CheckPoint;
            public uint WaitHint;
            public uint ProcessId;
            public uint ServiceFlags;
        }

        [DllImport("kernel32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        public static extern bool GetNamedPipeServerProcessId(Microsoft.Win32.SafeHandles.SafePipeHandle pipe, out uint serverProcessId);

        [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
        public static extern IntPtr OpenSCManagerW(string? machineName, string? databaseName, uint access);

        [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
        public static extern IntPtr OpenServiceW(IntPtr scm, string serviceName, uint access);

        [DllImport("advapi32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        public static extern bool QueryServiceStatusEx(IntPtr service, int infoLevel, byte[] buffer, int size, out int needed);

        [DllImport("advapi32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        public static extern bool CloseServiceHandle(IntPtr handle);
    }

    /// <summary>Envia um pedido e devolve "result". Lança ServiceException.</summary>
    public JsonNode? Request(string cmd, JsonObject? args = null)
    {
        if (_writer is null || _reader is null)
        {
            Connect();
        }
        var request = new JsonObject
        {
            ["id"] = _nextId++,
            ["cmd"] = cmd,
            ["args"] = args?.DeepClone() ?? new JsonObject(),
        };
        try
        {
            _writer!.WriteLine(request.ToJsonString());
            _writer.Flush();
        }
        catch (Exception ex) when (ex is IOException or ObjectDisposedException)
        {
            throw new ServiceException("unavailable", Loc.T("Err_ConnectionClosed"));
        }
        var response = ReadMessage()
            ?? throw new ServiceException("unavailable", Loc.T("Err_ConnectionClosed"));
        if (response["ok"]?.GetValue<bool>() == true)
        {
            return response["result"];
        }
        var code = Json.Str(response, "code", "internal");
        var key = Json.Str(response, "key");
        var english = Json.Str(response, "error", Loc.T("Err_Unknown"));
        throw new ServiceException(code, ServiceText.Error(code, key, response["args"] as JsonObject, english), key);
    }

    /// <summary>Próxima linha do serviço como objeto JSON; null se a conexão fechou.</summary>
    public JsonObject? ReadMessage()
    {
        var reader = _reader;  // Dispose pode rodar em outra thread (EventSubscription)
        if (reader is null)
        {
            return null;
        }
        string? line;
        try
        {
            line = reader.ReadLine();
        }
        catch (IOException)
        {
            return null;
        }
        catch (ObjectDisposedException)
        {
            return null;
        }
        if (line is null)
        {
            return null;
        }
        try
        {
            return JsonNode.Parse(line) as JsonObject
                ?? throw new ServiceException("internal", Loc.T("Err_InvalidResponse"));
        }
        catch (System.Text.Json.JsonException)
        {
            throw new ServiceException("internal", Loc.T("Err_InvalidResponse"));
        }
    }

    /// <summary>Atalho: conecta, envia um pedido e fecha.</summary>
    public static JsonNode? Call(string cmd, JsonObject? args = null)
    {
        using var client = new PipeClient();
        client.Connect();
        return client.Request(cmd, args);
    }

    public void Dispose()
    {
        // Com o pipe quebrado (serviço parou), fechar o StreamWriter tenta descarregá-lo e lança
        // IOException: fechar nunca pode falhar (a AtfwUI caía ao parar o serviço).
        Quietly(_reader);
        Quietly(_writer);
        Quietly(_pipe);
        _reader = null;
        _writer = null;
        _pipe = null;
    }

    private static void Quietly(IDisposable? d)
    {
        try
        {
            d?.Dispose();
        }
        catch (Exception ex) when (ex is IOException or ObjectDisposedException)
        {
        }
    }
}
