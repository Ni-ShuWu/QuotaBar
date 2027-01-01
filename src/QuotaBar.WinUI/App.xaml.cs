using Microsoft.UI.Xaml;

namespace QuotaBar_WinUI;

public partial class App : Application
{
    private MainWindow? window;

    public App() => InitializeComponent();

    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        var demo = Environment.GetCommandLineArgs().Contains("--demo") || args.Arguments == "--demo";
        window = new MainWindow(demo);
        window.Activate();
        window.Start(demo);
    }
}
