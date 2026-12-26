using System.Runtime.InteropServices;
using System.Windows.Interop;
using AtfwUI.Localization;
using Microsoft.Win32;

namespace AtfwUI.Services;

/// <summary>Atalho oferecido na aba Status. Code vazio = nenhum.</summary>
public sealed record HotkeyOption(string Code, uint Modifiers, uint Key)
{
    public override string ToString() => Code.Length > 0 ? Code : Loc.T("Hotkey_None");
}

/// <summary>
/// Atalho de teclado do bloqueio total, que vale em qualquer programa (RegisterHotKey) enquanto a
/// AtfwUI estiver rodando. A escolha fica em HKCU. Usar só na thread da interface.
/// </summary>
public sealed class LockdownHotkey : IDisposable
{
    private const string SettingsKey = @"Software\AnotherTinyFirewall\AtfwUI";
    private const string ValueName = "LockdownHotkey";
    private const int HotkeyId = 1;
    private const int WM_HOTKEY = 0x0312;
    private const uint MOD_ALT = 0x1, MOD_CONTROL = 0x2, MOD_SHIFT = 0x4, MOD_NOREPEAT = 0x4000;
    private static readonly IntPtr HWND_MESSAGE = new(-3);

    // Sem Ctrl+Alt sozinhos: em teclados com AltGr (ABNT2, espanhol) isso é digitação comum.
    public static IReadOnlyList<HotkeyOption> Options { get; } =
    [
        new("Ctrl+Alt+Shift+B", MOD_CONTROL | MOD_ALT | MOD_SHIFT, 'B'),
        new("Ctrl+Alt+Shift+F12", MOD_CONTROL | MOD_ALT | MOD_SHIFT, 0x7B),
        new("Ctrl+Shift+F12", MOD_CONTROL | MOD_SHIFT, 0x7B),
        new("", 0, 0),
    ];

    private readonly HwndSource _source;

    public LockdownHotkey()
    {
        _source = new HwndSource(new HwndSourceParameters("AtfwUI hotkey") { ParentWindow = HWND_MESSAGE, WindowStyle = 0 });
        _source.AddHook(OnMessage);
        Current = Saved();
        Register();
    }

    public event Action? Pressed;

    public HotkeyOption Current { get; private set; }

    /// <summary>Registrado no Windows. false com um atalho escolhido = outro programa já o usa.</summary>
    public bool Active { get; private set; }

    /// <summary>Texto do atalho para menus e botões; vazio se não houver um funcionando.</summary>
    public string DisplayText => Active ? Current.Code : "";

    public void Select(HotkeyOption option)
    {
        Current = option;
        Register();
        try
        {
            using var key = Registry.CurrentUser.CreateSubKey(SettingsKey);
            key.SetValue(ValueName, option.Code);
        }
        catch (Exception ex) when (ex is System.Security.SecurityException or UnauthorizedAccessException
                                       or System.IO.IOException)
        {
            // não grava, mas vale nesta execução
        }
    }

    private static HotkeyOption Saved()
    {
        try
        {
            using var key = Registry.CurrentUser.OpenSubKey(SettingsKey);
            if (key?.GetValue(ValueName) is string code)
            {
                return Options.FirstOrDefault(o => o.Code == code) ?? Options[0];
            }
        }
        catch (Exception ex) when (ex is System.Security.SecurityException or UnauthorizedAccessException
                                       or System.IO.IOException)
        {
            // sem acesso: o padrão
        }
        return Options[0];
    }

    private void Register()
    {
        if (Active)
        {
            UnregisterHotKey(_source.Handle, HotkeyId);
        }
        Active = Current.Key != 0 &&
                 RegisterHotKey(_source.Handle, HotkeyId, Current.Modifiers | MOD_NOREPEAT, Current.Key);
    }

    private IntPtr OnMessage(IntPtr hwnd, int msg, IntPtr wParam, IntPtr lParam, ref bool handled)
    {
        if (msg == WM_HOTKEY && wParam == HotkeyId)
        {
            handled = true;
            Pressed?.Invoke();
        }
        return IntPtr.Zero;
    }

    public void Dispose()
    {
        if (Active)
        {
            UnregisterHotKey(_source.Handle, HotkeyId);
            Active = false;
        }
        _source.Dispose();
    }

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool RegisterHotKey(IntPtr hwnd, int id, uint modifiers, uint key);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool UnregisterHotKey(IntPtr hwnd, int id);
}
