using Microsoft.Win32;

namespace AtfwUI.Services;

/// <summary>Início com o Windows (só na bandeja) para o usuário atual: HKCU\...\Run.</summary>
public static class Autostart
{
    private const string RunKey = @"Software\Microsoft\Windows\CurrentVersion\Run";
    private const string ValueName = "AnotherTinyFirewall";

    /// <summary>
    /// Se o início com o Windows está ligado mas aponta para outro executável (a FwUI foi movida ou
    /// renomeada, ex.: FwUI.exe → AtfwUI.exe), passa a apontar para este. Chamado ao abrir.
    /// </summary>
    public static void Refresh()
    {
        try
        {
            using var key = Registry.CurrentUser.OpenSubKey(RunKey, writable: true);
            var expected = $"\"{Environment.ProcessPath}\" --tray";
            if (key?.GetValue(ValueName) is string current &&
                !string.Equals(current, expected, StringComparison.OrdinalIgnoreCase))
            {
                key.SetValue(ValueName, expected);
            }
        }
        catch (Exception ex) when (ex is System.Security.SecurityException or UnauthorizedAccessException
                                       or System.IO.IOException)
        {
            // sem acesso: fica como está
        }
    }

    public static bool Enabled
    {
        get
        {
            using var key = Registry.CurrentUser.OpenSubKey(RunKey);
            return key?.GetValue(ValueName) is string;
        }
        set
        {
            using var key = Registry.CurrentUser.CreateSubKey(RunKey);
            if (value)
            {
                key.SetValue(ValueName, $"\"{Environment.ProcessPath}\" --tray");
            }
            else
            {
                key.DeleteValue(ValueName, throwOnMissingValue: false);
            }
        }
    }
}
