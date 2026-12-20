using System.Windows;
using AtfwUI.Localization;
using AtfwUI.Model;

namespace AtfwUI.Windows;

/// <summary>Aviso de bloqueio no canto da tela (SPEC 10): Liberar / Não liberar / Decidir depois.</summary>
public partial class NotificationWindow : Window
{
    private readonly Notifier _notifier;

    public NotificationWindow(Notifier notifier)
    {
        InitializeComponent();
        _notifier = notifier;
        SizeChanged += (_, _) => PlaceBottomRight();
        Closing += (_, e) =>
        {
            if (!AllowClose)
            {
                e.Cancel = true;  // Alt+F4: o mesmo que "Decidir depois"
                _notifier.Later();
            }
        };
    }

    /// <summary>Só o Notifier fecha de verdade (ao sair do programa).</summary>
    public bool AllowClose { get; set; }

    public void Show(PendingNotice notice, int waiting)
    {
        var e = notice.Last;
        ProgramName.Text = Fmt.FileName(e.AppPath);
        ProgramPath.Text = e.AppPath;
        ProgramInfoText.Text = Services.ProgramInfo.Describe(e.AppPath);
        ProgramInfoText.Visibility = ProgramInfoText.Text.Length > 0 ? Visibility.Visible : Visibility.Collapsed;
        // Uma tentativa: "Tentou conectar a 1.2.3.4:443 (TCP)."; várias: "Tentou: TCP 443, UDP 53."
        var attempts = notice.Attempts;
        Details.Text = (attempts.Count > 1 ? Loc.T("Notice_TriedMany", Policy.Summary(attempts))
                                           : Loc.T("Notice_Tried", e.Attempt)) +
                       (notice.Count > 1 ? "\n" + Loc.T("Notice_Attempts", notice.Count) : "");
        Queue.Text = waiting > 0 ? Loc.T("Notice_Waiting", waiting) : "";
        if (!IsVisible)
        {
            Show();
        }
        PlaceBottomRight();
    }

    private void PlaceBottomRight()
    {
        var area = SystemParameters.WorkArea;
        Left = area.Right - ActualWidth - 12;
        Top = area.Bottom - ActualHeight - 12;
    }

    private void OnAllow(object sender, RoutedEventArgs e) => _notifier.Allow();
    private void OnDeny(object sender, RoutedEventArgs e) => _notifier.Deny();
    private void OnLater(object sender, RoutedEventArgs e) => _notifier.Later();
}
