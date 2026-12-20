using System.Text.Json.Nodes;

namespace AtfwUI.Services;

/// <summary>Leitura tolerante de campos JSON.</summary>
public static class Json
{
    public static string Str(JsonNode? node, string key, string fallback = "")
    {
        try
        {
            return node?[key]?.GetValue<string>() ?? fallback;
        }
        catch (InvalidOperationException)
        {
            return fallback;
        }
    }

    public static long Int(JsonNode? node, string key, long fallback = 0)
    {
        // TryGetValue: o valor pode vir do texto (JsonElement) ou ter sido criado em código (int).
        if (node?[key] is not JsonValue v)
        {
            return fallback;
        }
        if (v.TryGetValue<long>(out var l)) return l;
        if (v.TryGetValue<int>(out var i)) return i;
        if (v.TryGetValue<ulong>(out var u)) return (long)u;
        if (v.TryGetValue<uint>(out var ui)) return ui;
        return fallback;
    }

    public static bool Bool(JsonNode? node, string key, bool fallback = false)
    {
        try
        {
            return node?[key]?.GetValue<bool>() ?? fallback;
        }
        catch (InvalidOperationException)
        {
            return fallback;
        }
    }

    public static IEnumerable<string> Strings(JsonNode? node, string key)
    {
        if (node?[key] is JsonArray array)
        {
            foreach (var item in array)
            {
                if (item is JsonValue v && v.TryGetValue<string>(out var s))
                {
                    yield return s;
                }
            }
        }
    }
}
