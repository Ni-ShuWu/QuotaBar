using Microsoft.UI.Composition.SystemBackdrops;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Media;
using QuotaBar_WinUI.ViewModels;
using System.Runtime.InteropServices;
using Windows.Graphics;
using WinRT.Interop;

namespace QuotaBar_WinUI;

public sealed partial class MainWindow : Window
{
    [DllImport("user32.dll")]
    private static extern uint GetDpiForWindow(nint hwnd);

    private readonly QuotaSession session = new();
    private readonly TaskbarProgress progress = new();
    private readonly nint hwnd;
    private bool hasTray;

    public MainWindow(bool demo)
    {
        InitializeComponent();
        hwnd = WindowNative.GetWindowHandle(this);
        ExtendsContentIntoTitleBar = true;
        SetTitleBar(AppTitleBar);
        if (demo) AppTitleBar.Subtitle = "离线演示";
        AppWindow.SetIcon(Path.Combine(AppContext.BaseDirectory, "Assets", "AppIcon.ico"));

        if (OperatingSystem.IsWindowsVersionAtLeast(10, 0, 22000) && MicaController.IsSupported())
            SystemBackdrop = new MicaBackdrop();
        else if (DesktopAcrylicController.IsSupported())
            SystemBackdrop = new DesktopAcrylicBackdrop();
        else
            Root.Background = (Brush)Application.Current.Resources["ApplicationPageBackgroundThemeBrush"];

        var scale = GetDpiForWindow(hwnd) / 96.0;
        int Px(int dip) => (int)Math.Round(dip * scale);
        var area = DisplayArea.GetFromWindowId(AppWindow.Id, DisplayAreaFallback.Primary).WorkArea;
        var width = Math.Min(Px(460), area.Width);
        var height = Math.Min(Px(680), area.Height);
        if (AppWindow.Presenter is OverlappedPresenter presenter)
        {
            presenter.PreferredMinimumWidth = Math.Min(Px(360), width);
            presenter.PreferredMinimumHeight = Math.Min(Px(420), height);
        }
        AppWindow.MoveAndResize(new RectInt32(area.X + (area.Width - width) / 2,
            area.Y + (area.Height - height) / 2, width, height));

        Dashboard.ViewModel.Request += Send;
        session.Updated += Update;
        session.ShowRequested += ShowDashboard;
        session.Ended += message =>
        {
            hasTray = false;
            if (message.Length == 0) Close();
            else
            {
                Dashboard.ViewModel.Disconnect(message);
                progress.Update(hwnd, null);
                ShowDashboard(false);
            }
        };
        AppWindow.Closing += (_, e) =>
        {
            if (!hasTray) return;
            e.Cancel = true;
            AppWindow.Hide();
        };
        Closed += (_, _) => session.Dispose();
    }

    internal void Start(bool demo) => _ = session.RunAsync(demo);

    private void Send(string command)
    {
        if (command == "quit" && !Dashboard.ViewModel.Connected) Close();
        else session.Send(command);
    }

    private void Update(Snapshot snapshot)
    {
        if (!snapshot.Tray && hasTray) ShowDashboard(false);
        hasTray = snapshot.Tray;
        Root.RequestedTheme = snapshot.Theme switch
        {
            1 => ElementTheme.Light, 2 => ElementTheme.Dark, _ => ElementTheme.Default
        };
        Dashboard.ViewModel.Apply(snapshot);
        progress.Update(hwnd, Dashboard.ViewModel.Current);
    }

    private void ShowDashboard(bool toggle)
    {
        var presenter = AppWindow.Presenter as OverlappedPresenter;
        if (presenter?.State == OverlappedPresenterState.Minimized) presenter.Restore();
        else if (toggle && AppWindow.IsVisible && hasTray)
        {
            AppWindow.Hide();
            return;
        }
        AppWindow.Show();
        Activate();
        progress.Update(hwnd, Dashboard.ViewModel.Current);
    }
}
