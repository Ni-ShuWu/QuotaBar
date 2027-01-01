using System.Diagnostics;
using System.Text;
using System.Text.Json;
using QuotaBar_WinUI.ViewModels;

namespace QuotaBar_WinUI;

// Keep the existing native instance as the sole owner of the tray, settings,
// login files and polling. No listening socket or intermediate snapshot file.
internal sealed partial class QuotaSession : IDisposable
{
    private readonly Process engine = new();
    private bool running;
    public event Action<Snapshot>? Updated;
    public event Action<bool>? ShowRequested;
    public event Action<string>? Ended;

    public async Task RunAsync(bool demo)
    {
        var received = false;
        try
        {
            engine.StartInfo = new ProcessStartInfo(Path.Combine(AppContext.BaseDirectory, "QuotaBar.exe"))
            {
                Arguments = demo ? "--winui --demo" : "--winui",
                UseShellExecute = false,
                RedirectStandardInput = true,
                RedirectStandardOutput = true,
                StandardOutputEncoding = Encoding.UTF8,
                StandardInputEncoding = new UTF8Encoding(false),
                CreateNoWindow = true
            };
            engine.Start();
            running = true;
            string? previous = null;
            while (await engine.StandardOutput.ReadLineAsync() is { } line)
            {
                if (line is "show" or "toggle") ShowRequested?.Invoke(line == "toggle");
                else if (line != previous && JsonSerializer.Deserialize(line, SnapshotJson.Default.Snapshot) is { } state)
                {
                    previous = line;
                    received = true;
                    Updated?.Invoke(state);
                }
            }
            await engine.WaitForExitAsync();
            running = false;
            Ended?.Invoke(!received ? "无法启动额度服务，请检查是否已运行 QuotaBar。" :
                engine.ExitCode == 0 ? "" : "额度服务已停止，请重新启动 QuotaBar。");
        }
        catch (Exception ex) when (ex is IOException or System.ComponentModel.Win32Exception or JsonException)
        {
            Ended?.Invoke("无法连接额度服务，请检查安装并重新启动。");
        }
    }

    public void Send(string command)
    {
        if (!running) return;
        try { engine.StandardInput.WriteLine(command); }
        catch (IOException) { /* The reader observes shutdown. */ }
    }

    public void Dispose()
    {
        if (running) engine.StandardInput.Close();
        running = false;
        engine.Dispose();
    }
}
