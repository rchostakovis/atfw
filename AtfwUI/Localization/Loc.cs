using System.ComponentModel;
using System.Globalization;
using System.Resources;
using Microsoft.Win32;

namespace AtfwUI.Localization;

/// <summary>Idioma da interface (nome nativo para a lista da aba Status).</summary>
public sealed record LanguageOption(string Code, string NativeName)
{
    public override string ToString() => NativeName;
}

/// <summary>
/// Textos da interface (Localization/Strings*.resx). O idioma é escolhido na aba Status e
/// gravado em HKCU; o padrão é o inglês, qualquer que seja o idioma do Windows.
/// No XAML: <c>{l:Tr Chave}</c>, que se atualiza quando o idioma muda. No código: <c>Loc.T("Chave")</c>.
/// Thread-safe para leitura (o cliente do pipe roda fora da thread da interface).
/// </summary>
public sealed class Loc : INotifyPropertyChanged
{
    public const string DefaultLanguage = "en";
    private const string SettingsKey = @"Software\AnotherTinyFirewall\AtfwUI";
    // Chave de antes da troca de nome (FwUI → AtfwUI): só lida, se a nova ainda não existe.
    private const string OldSettingsKey = @"Software\AnotherTinyFirewall\FwUI";
    private const string LanguageValue = "Language";

    public static IReadOnlyList<LanguageOption> Languages { get; } =
    [
        new("en", "English"),
        new("pt-BR", "Português (Brasil)"),
        new("es", "Español"),
    ];

    private static readonly ResourceManager Resources =
        new("AtfwUI.Localization.Strings", typeof(Loc).Assembly);

    public static Loc Instance { get; } = new();

    private volatile CultureInfo _culture = CultureInfo.GetCultureInfo(DefaultLanguage);

    private Loc()
    {
    }

    public event PropertyChangedEventHandler? PropertyChanged;

    /// <summary>Depois de trocar o idioma (thread da interface): para refazer os textos montados no código.</summary>
    public event Action? LanguageChanged;

    public string Language => _culture.Name;

    /// <summary>Cultura usada nos textos e nas datas.</summary>
    public CultureInfo Culture => _culture;

    /// <summary>Usado pelas ligações do XAML: <c>Loc.Instance["Chave"]</c>.</summary>
    public string this[string key] => Get(key);

    public static string T(string key) => Instance.Get(key);

    public static string T(string key, params object?[] args) =>
        string.Format(Instance._culture, Instance.Get(key), args);

    /// <summary>Texto da chave, ou null se não houver (textos opcionais, como os que vêm do serviço).</summary>
    public static string? TryT(string key) => Resources.GetString(key, Instance._culture);

    private string Get(string key)
    {
        var text = Resources.GetString(key, _culture);
        System.Diagnostics.Debug.Assert(text is not null, "Texto sem tradução: " + key);
        return text ?? key;
    }

    /// <summary>Código suportado mais próximo ("pt" → "pt-BR", "es-MX" → "es"); senão o padrão.</summary>
    public static string Normalize(string? code)
    {
        if (string.IsNullOrWhiteSpace(code))
        {
            return DefaultLanguage;
        }
        code = code.Trim();
        var exact = Languages.FirstOrDefault(l => l.Code.Equals(code, StringComparison.OrdinalIgnoreCase));
        if (exact is not null)
        {
            return exact.Code;
        }
        var prefix = code.Split('-')[0];
        return Languages.FirstOrDefault(l => l.Code.Split('-')[0].Equals(prefix, StringComparison.OrdinalIgnoreCase))
                   ?.Code ?? DefaultLanguage;
    }

    /// <summary>Idioma gravado para este usuário (ou o padrão).</summary>
    public static string Saved()
    {
        try
        {
            using var key = Registry.CurrentUser.OpenSubKey(SettingsKey)
                            ?? Registry.CurrentUser.OpenSubKey(OldSettingsKey);
            return Normalize(key?.GetValue(LanguageValue) as string);
        }
        catch (Exception ex) when (ex is System.Security.SecurityException or UnauthorizedAccessException)
        {
            return DefaultLanguage;
        }
    }

    /// <summary>Se este usuário já escolheu um idioma (o instalador não troca uma escolha feita).</summary>
    public static bool HasSaved()
    {
        try
        {
            using var key = Registry.CurrentUser.OpenSubKey(SettingsKey)
                            ?? Registry.CurrentUser.OpenSubKey(OldSettingsKey);
            return key?.GetValue(LanguageValue) is string;
        }
        catch (Exception ex) when (ex is System.Security.SecurityException or UnauthorizedAccessException)
        {
            return false;
        }
    }

    /// <summary>Troca o idioma; <paramref name="save"/> grava a escolha para as próximas vezes.</summary>
    public void SetLanguage(string code, bool save)
    {
        code = Normalize(code);
        if (save)
        {
            try
            {
                using var key = Registry.CurrentUser.CreateSubKey(SettingsKey);
                key.SetValue(LanguageValue, code);
            }
            catch (Exception ex) when (ex is System.Security.SecurityException or UnauthorizedAccessException)
            {
                // não grava, mas troca nesta execução
            }
        }
        var culture = CultureInfo.GetCultureInfo(code);
        if (culture.Name == _culture.Name)
        {
            return;
        }
        _culture = culture;
        CultureInfo.DefaultThreadCurrentUICulture = culture;
        CultureInfo.CurrentUICulture = culture;
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs("Item[]"));
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Language)));
        LanguageChanged?.Invoke();
    }
}
