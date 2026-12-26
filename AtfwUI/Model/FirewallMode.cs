namespace AtfwUI.Model;

/// <summary>O que vale no momento: as regras, o bloqueio total (SPEC 5.8) ou o liberar tudo (SPEC 5.9).</summary>
public enum FirewallMode
{
    Normal,
    Lockdown,
    AllowAll,
}
