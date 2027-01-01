using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using QuotaBar_WinUI.ViewModels;

namespace QuotaBar_WinUI;

public sealed partial class MainPage : Page
{
    public MainPageViewModel ViewModel { get; } = new();

    public MainPage()
    {
        InitializeComponent();
        SizeChanged += (_, e) => QuotaScroll.MaxHeight = Math.Clamp(e.NewSize.Height * .45, 100, 300);
    }

    private void AccountClicked(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is Account account)
        {
            QuotaScroll.ChangeView(null, 0, null, true);
            ViewModel.SelectCommand.Execute(account);
        }
    }

    public static Visibility HasText(string? value) => string.IsNullOrEmpty(value) ? Visibility.Collapsed : Visibility.Visible;
    public static Visibility HasAccount(Account? account) => account == null ? Visibility.Collapsed : Visibility.Visible;
    public static string PinGlyph(bool pinned) => pinned ? "\uE77A" : "\uE718";
    public static string PrivacyGlyph(bool hidden) => hidden ? "\uE72E" : "\uE7B3";
}
