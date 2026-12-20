using System.Text.Json.Nodes;
using AtfwUI.Localization;
using AtfwUI.Services;

namespace AtfwUI.Model;

/// <summary>Programa de uma regra (rule_programs).</summary>
public sealed record ProgramRef(string Kind, string Path, string ServiceName)
{
    public string Label => Kind switch
    {
        "any" => Loc.T("Prog_Any"),
        "path" => Path,
        "service" => Loc.T("Prog_Service", ServiceName),
        "system" => "System",
        _ => Kind,
    };
}

/// <summary>Regra como o serviço a devolve (Protocol.cpp: ToJson(Rule)).</summary>
public sealed class RuleItem
{
    public RuleItem(JsonNode node)
    {
        Raw = node.DeepClone().AsObject();
        Id = Json.Int(node, "id");
        BuiltinKey = Json.Str(node, "builtinKey");
        // Regras de fábrica: nome e descrição no idioma da interface (só exibição; Raw guarda o original).
        Name = ServiceText.RuleName(BuiltinKey, Json.Str(node, "name"));
        Description = ServiceText.RuleDescription(BuiltinKey, Json.Str(node, "description"));
        Category = Json.Str(node, "category", "user");
        Direction = Json.Str(node, "direction", "out");
        Protocol = Json.Str(node, "protocol", "any");
        RemotePorts = Json.Str(node, "remotePorts");
        LocalPorts = Json.Str(node, "localPorts");
        RemoteAddresses = Json.Str(node, "remoteAddresses");
        IcmpTypes = Json.Str(node, "icmpTypes");
        LoopbackOnly = Json.Bool(node, "loopbackOnly");
        Enabled = Json.Bool(node, "enabled");
        Builtin = Json.Bool(node, "builtin");
        if (node["programs"] is JsonArray programs)
        {
            foreach (var p in programs)
            {
                Programs.Add(new ProgramRef(Json.Str(p, "kind"), Json.Str(p, "path"),
                                            Json.Str(p, "serviceName")));
            }
        }
    }

    public JsonObject Raw { get; }
    public long Id { get; }
    public string BuiltinKey { get; }
    public string Name { get; }
    public string Description { get; }
    public string Category { get; }
    public string Direction { get; }
    public string Protocol { get; }
    public string RemotePorts { get; }
    public string LocalPorts { get; }
    public string RemoteAddresses { get; }
    public string IcmpTypes { get; }
    public bool LoopbackOnly { get; }
    public bool Enabled { get; }
    public bool Builtin { get; }
    public List<ProgramRef> Programs { get; } = [];

    // --- Exibição ---
    public string CategoryLabel => Fmt.CategoryLabel(Category);
    public int CategoryOrder => Category switch { "system" => 0, "default" => 1, "catalog" => 2, _ => 3 };
    public string EnabledLabel => Enabled ? "✔" : "";
    public string DirectionLabel => Fmt.DirectionLabel(Direction);
    public string ProtocolLabel => Fmt.ProtocolLabel(Protocol);

    public string PortsLabel
    {
        get
        {
            var parts = new List<string>();
            if (RemotePorts.Length > 0) parts.Add(Loc.T("Ports_Remote", RemotePorts));
            if (LocalPorts.Length > 0) parts.Add(Loc.T("Ports_Local", LocalPorts));
            if (IcmpTypes.Length > 0) parts.Add(Loc.T("Ports_Types", IcmpTypes));
            if (RemoteAddresses.Length > 0) parts.Add(Loc.T("Ports_To", RemoteAddresses));
            if (LoopbackOnly) parts.Add("loopback");
            return string.Join("; ", parts);
        }
    }

    public string ProgramsLabel => Programs.Count == 0
        ? Loc.T("Programs_None")
        : string.Join("\n", Programs.Select(p => p.Label));
}

/// <summary>Bloqueio registrado (Protocol.cpp: ToJson(BlockEvent)).</summary>
public sealed class BlockEventItem
{
    public BlockEventItem(JsonNode node)
    {
        Id = Json.Int(node, "id");
        Time = Json.Str(node, "time");
        Direction = Json.Str(node, "direction", "out");
        AppPath = Json.Str(node, "appPath");
        Protocol = (int)Json.Int(node, "protocol");
        LocalAddress = Json.Str(node, "localAddress");
        LocalPort = (int)Json.Int(node, "localPort");
        RemoteAddress = Json.Str(node, "remoteAddress");
        RemotePort = (int)Json.Int(node, "remotePort");
        Denied = Json.Bool(node, "denied");
    }

    public long Id { get; }
    public string Time { get; }
    public string Direction { get; }
    public string AppPath { get; }
    public int Protocol { get; }
    public string LocalAddress { get; }
    public int LocalPort { get; }
    public string RemoteAddress { get; }
    public int RemotePort { get; }
    public bool Denied { get; }

    public bool IsIcmp => Protocol is 1 or 58;

    /// <summary>"93.184.215.14:443", "[2606::1]:443"; ICMP: só o endereço.</summary>
    public string RemoteEndpoint
    {
        get
        {
            if (IsIcmp || RemotePort == 0) return RemoteAddress;
            return RemoteAddress.Contains(':') ? $"[{RemoteAddress}]:{RemotePort}" : $"{RemoteAddress}:{RemotePort}";
        }
    }

    private string OnPort => IsIcmp ? "" : Loc.T("Attempt_OnPort", LocalPort);

    /// <summary>Frase do aviso: "connect to 93.184.215.14:443 (TCP)".</summary>
    public string Attempt => Direction == "in"
        ? Loc.T("Attempt_In", Fmt.ProtocolName(Protocol), RemoteAddress) + OnPort
        : Loc.T("Attempt_Out", RemoteEndpoint, Fmt.ProtocolName(Protocol));

    /// <summary>Descrição curta do que foi bloqueado.</summary>
    public string What => Direction == "in"
        ? Loc.T("What_In", Fmt.ProtocolName(Protocol), RemoteEndpoint) + OnPort
        : Loc.T("What_Out", Fmt.ProtocolName(Protocol), RemoteEndpoint);
}

/// <summary>Programa que recebeu "Não liberar" (Protocol.cpp: ToJson(DeniedProgram)).</summary>
public sealed class DeniedItem(JsonNode node)
{
    public string Path { get; } = Json.Str(node, "path");
    public string DeniedAt { get; } = Json.Str(node, "deniedAt");
    public string LastBlockedAt { get; } = Json.Str(node, "lastBlockedAt");
    public long BlockedSince { get; } = Json.Int(node, "blockedSince");

    public string DeniedAtLabel => Fmt.LocalTime(DeniedAt);
    public string LastBlockedLabel => LastBlockedAt.Length == 0 ? "—" : Fmt.LocalTime(LastBlockedAt);
}
