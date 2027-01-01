using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using System.Text.Json.Serialization;

namespace QuotaBar_WinUI.ViewModels;

public sealed partial record Metric(string Label, string Value, double Remaining, string Reset)
{
    public bool HasBar => Remaining >= 0;
    public bool Low => Remaining is >= 0 and <= 10;
    public double Progress => HasBar ? (Used ? 100 - Remaining : Remaining) : 0;
    [JsonIgnore] public bool Used { get; set; }
}

public sealed partial record Account(ulong Id, int Logo, string Provider, string Name, string Plan, string Status,
                             bool Busy, bool Failed, Metric[] Metrics)
{
    public string Title => $"{Provider} · {Name}";
    public Uri Icon => new(Logo is 0 or 1 or >= 4 and <= 16
        ? $"ms-appx:///Providers/{Logo}.png" : "ms-appx:///Assets/Square44x44Logo.png");
    public string Description => string.IsNullOrEmpty(Plan) ? Status : $"{Plan}   ·   {Status}";
    public string Summary => Failed ? "刷新失败" : Metrics.Length == 0 ? Status :
        string.Join("    ", Metrics.Take(2).Select(m => m.Value));
    public string Periods => Failed ? "" : string.Join("    ", Metrics.Take(2).Select(m => m.Label.Split(" · ")[^1]));
    public override string ToString() => $"{Title} {Summary}";
}

public sealed record Snapshot(bool Used, bool Privacy, bool Tray, int Theme, ulong Current,
                              ulong Pinned, Account[] Accounts);

[JsonSerializable(typeof(Snapshot))]
internal partial class SnapshotJson : JsonSerializerContext { }

public partial class MainPageViewModel : ObservableObject
{
    public event Action<string>? Request;
    [ObservableProperty] public partial Account[] Accounts { get; private set; } = [];
    public string CurrentTitle => Current?.Title ?? "";
    public string CurrentDescription => Current?.Description ?? "";
    public Metric[] Metrics => Current?.Metrics ?? [];
    [NotifyPropertyChangedFor(nameof(CurrentTitle), nameof(CurrentDescription), nameof(Metrics))]
    [ObservableProperty] public partial Account? Current { get; private set; }
    [ObservableProperty] public partial string Heading { get; private set; } = "剩余额度";
    [ObservableProperty] public partial string CountLabel { get; private set; } = "全部账号";
    [ObservableProperty] public partial string Notice { get; private set; } = "正在加载账号…";
    [ObservableProperty] public partial bool Privacy { get; private set; }
    [ObservableProperty] public partial bool Pinned { get; private set; }
    [ObservableProperty] public partial bool Busy { get; private set; }
    [ObservableProperty] public partial bool Connected { get; private set; }
    [ObservableProperty] public partial string PinHint { get; private set; } = "固定到托盘";
    [ObservableProperty] public partial string PrivacyHint { get; private set; } = "开启隐私模式";
    [ObservableProperty] public partial string ModeHint { get; private set; } = "显示已用额度";

    public void Apply(Snapshot snapshot)
    {
        Connected = true;
        var accounts = snapshot.Accounts;
        foreach (var a in accounts)
            foreach (var m in a.Metrics) m.Used = snapshot.Used;
        Heading = snapshot.Used ? "已用额度" : "剩余额度";
        ModeHint = snapshot.Used ? "显示剩余额度" : "显示已用额度";
        Privacy = snapshot.Privacy;
        PrivacyHint = Privacy ? "关闭隐私模式" : "开启隐私模式";
        Busy = accounts.Any(a => a.Busy);
        CountLabel = $"全部账号  ·  {accounts.Length}";
        Accounts = accounts;
        Current = accounts.FirstOrDefault(a => a.Id == snapshot.Current) ?? accounts.FirstOrDefault();
        Pinned = Current?.Id == snapshot.Pinned;
        PinHint = Pinned ? "取消固定，托盘跟随面板" : "固定此账号到托盘";
        Notice = Current switch
        {
            null => "尚未添加账号。打开详细面板即可添加。",
            { Failed: true, Metrics.Length: > 0 } => "刷新失败，当前显示上次成功的数据。",
            { Failed: true } => "查询失败，请在详细面板查看原因。",
            { } a when a.Metrics.Any(m => m.Remaining == 0) => "部分额度已用尽，请查看重置时间。",
            { } a when a.Metrics.Any(m => m.Low) => "额度紧张，部分额度剩余不超过 10%。",
            { Busy: false, Metrics.Length: 0 } => "暂无可显示额度，请查看详细面板。",
            _ => ""
        };
    }

    public void Disconnect(string message)
    {
        Connected = Busy = false;
        Current = null;
        Accounts = [];
        CountLabel = "全部账号";
        Notice = message;
    }

    [RelayCommand] private void Select(Account account) => Request?.Invoke($"select {account.Id}");
    [RelayCommand] private void Refresh() => Request?.Invoke("refresh");
    [RelayCommand] private void ChangePrivacy() => Request?.Invoke("privacy");
    [RelayCommand] private void ChangeMode() => Request?.Invoke("used");
    [RelayCommand] private void Pin() => Request?.Invoke("pin");
    [RelayCommand] private void Details() => Request?.Invoke("details");
    [RelayCommand] private void Quit() => Request?.Invoke("quit");
}
