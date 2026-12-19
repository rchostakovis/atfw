using System.IO;
using System.IO.Pipes;
using System.Security.Principal;
using System.Text;
using System.Text.Json.Nodes;

namespace FwUI.Services;

/// <summary>Erro devolvido pelo serviço ({"ok": false, "code": ..., "error": ...}) ou de conexão.</summary>
public sealed class ServiceException(string code, string message) : Exception(message)
{
    /// <summary>forbidden, not_found, invalid, internal ou unavailable.</summary>
    public string Code { get; } = code;
}

/// <summary>
/// Cliente do named pipe do FwService (SPEC 8): JSON delimitado por linha, UTF-8.
/// Uma instância = uma conexão; não é thread-safe.
/// </summary>
public sealed class PipeClient : IDisposable
{
    private NamedPipeClientStream? _pipe;
    private StreamReader? _reader;
    private StreamWriter? _writer;
    private int _nextId = 1;

    /// <summary>Nome curto do pipe: FwService, ou ATFW_PIPE (desenvolvimento e testes).</summary>
    public static string PipeName()
    {
        const string prefix = @"\\.\pipe\";
        var env = Environment.GetEnvironmentVariable("ATFW_PIPE");
        if (string.IsNullOrWhiteSpace(env))
        {
            return "FwService";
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
            throw new ServiceException("unavailable",
                "O serviço do firewall (FwService) não está rodando.");
        }
        _pipe = pipe;
        var utf8 = new UTF8Encoding(false);
        _reader = new StreamReader(pipe, utf8, false, 64 * 1024, leaveOpen: true);
        _writer = new StreamWriter(pipe, utf8, 64 * 1024, leaveOpen: true) { AutoFlush = false, NewLine = "\n" };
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
        catch (IOException)
        {
            throw new ServiceException("unavailable", "O serviço encerrou a conexão.");
        }
        var response = ReadMessage()
            ?? throw new ServiceException("unavailable", "O serviço encerrou a conexão.");
        if (response["ok"]?.GetValue<bool>() == true)
        {
            return response["result"];
        }
        throw new ServiceException(Json.Str(response, "code", "internal"),
                                   Json.Str(response, "error", "erro desconhecido no serviço"));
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
                ?? throw new ServiceException("internal", "Resposta inválida do serviço.");
        }
        catch (System.Text.Json.JsonException)
        {
            throw new ServiceException("internal", "Resposta inválida do serviço.");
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
        _reader?.Dispose();
        _writer?.Dispose();
        _pipe?.Dispose();
        _reader = null;
        _writer = null;
        _pipe = null;
    }
}
