using System.Text.Json.Nodes;
using AtfwUI.Model;
using AtfwUI.Services;

namespace AtfwUI.Localization;

/// <summary>
/// Textos que vêm do serviço, no idioma da interface: nomes das regras de fábrica (pela
/// builtinKey), avisos (warningItems: código + parâmetros) e erros (key + args). O serviço manda
/// também o texto em inglês, usado quando o código não tem tradução (ex.: serviço mais novo).
/// </summary>
public static class ServiceText
{
    /// <summary>Nome da regra de fábrica traduzido; regra do usuário (ou chave desconhecida): o nome gravado.</summary>
    public static string RuleName(string builtinKey, string name) =>
        builtinKey.Length > 0 ? Loc.TryT($"Rule_{builtinKey}_Name") ?? name : name;

    public static string RuleDescription(string builtinKey, string description) =>
        builtinKey.Length > 0 ? Loc.TryT($"Rule_{builtinKey}_Desc") ?? description : description;

    /// <summary>Avisos de uma resposta (status, criação de regra), já traduzidos.</summary>
    public static IEnumerable<string> Warnings(JsonNode? result)
    {
        if (result?["warningItems"] is JsonArray items)
        {
            return items.OfType<JsonObject>().Select(Warning);
        }
        // Serviço antigo: só os textos em inglês.
        return Json.Strings(result, "warnings").Select(Fmt.LocalizeLeadingTime);
    }

    public static string Warning(JsonObject item)
    {
        var args = item["args"] as JsonObject;
        var template = Loc.TryT("SvcW_" + Json.Str(item, "code"));
        if (template is null)
        {
            return Fmt.LocalizeLeadingTime(Json.Str(item, "text"));
        }
        var text = Fill(template, args);
        var time = Json.Str(args, "time");
        return time.Length > 0 ? Fmt.LocalTime(time) + " " + text : text;
    }

    /// <summary>Mensagem de erro de um pedido: pela key; senão pelo código, com o detalhe em inglês.</summary>
    public static string Error(string code, string key, JsonObject? args, string english)
    {
        if (key.Length > 0 && Loc.TryT("SvcE_" + key) is { } template)
        {
            return Fill(template, args);
        }
        return Loc.TryT("SvcCode_" + code) is { } byCode ? string.Format(Loc.Instance.Culture, byCode, english) : english;
    }

    /// <summary>Troca {nome} pelos parâmetros; {rule} vira o nome traduzido se houver ruleKey.</summary>
    private static string Fill(string template, JsonObject? args)
    {
        if (args is null)
        {
            return template;
        }
        var ruleKey = Json.Str(args, "ruleKey");
        foreach (var (name, value) in args)
        {
            var text = value is JsonValue v && v.TryGetValue<string>(out var s) ? s : value?.ToJsonString() ?? "";
            if (name == "rule")
            {
                text = RuleName(ruleKey, text);
            }
            template = template.Replace("{" + name + "}", text, StringComparison.Ordinal);
        }
        return template;
    }
}
