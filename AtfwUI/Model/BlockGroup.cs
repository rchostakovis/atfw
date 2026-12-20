using System.ComponentModel;
using System.Runtime.CompilerServices;
using AtfwUI.Localization;

namespace AtfwUI.Model;

/// <summary>Bloqueios agrupados por programa, direção, protocolo e destino (tela Bloqueios).</summary>
public sealed class BlockGroup(BlockEventItem first) : INotifyPropertyChanged
{
    public event PropertyChangedEventHandler? PropertyChanged;

    public static string KeyOf(BlockEventItem e)
    {
        var port = e.Direction == "in" ? e.LocalPort : e.RemotePort;
        return string.Join('|', Fmt.ProgramKey(e.AppPath), e.Direction, e.Protocol, e.RemoteAddress, port);
    }

    public BlockEventItem Last { get; private set; } = first;
    public int Count { get; private set; } = 1;

    public string Program => Fmt.FileName(Last.AppPath);
    public string AppPath => Last.AppPath;
    public string Description => Services.ProgramInfo.Describe(Last.AppPath);
    public string DirectionLabel => Fmt.DirectionLabel(Last.Direction);
    public string Protocol => Fmt.ProtocolName(Last.Protocol);
    public string Destination => Last.Direction == "in"
        ? (Last.IsIcmp ? Loc.T("Dest_From", Last.RemoteAddress) : Loc.T("Dest_LocalPortFrom", Last.LocalPort, Last.RemoteAddress))
        : Last.RemoteEndpoint;
    public string LastTime => Last.Time;  // ISO: ordena como texto
    public string LastLabel => Fmt.LocalTime(Last.Time);
    public string DeniedLabel => Last.Denied ? Loc.T("Label_Denied") : "";

    public void Add(BlockEventItem e)
    {
        Count++;
        if (string.CompareOrdinal(e.Time, Last.Time) >= 0)
        {
            Last = e;
        }
        OnChanged(nameof(Count));
        OnChanged(nameof(LastTime));
        OnChanged(nameof(LastLabel));
        OnChanged(nameof(DeniedLabel));
    }

    private void OnChanged([CallerMemberName] string? name = null) =>
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
}
