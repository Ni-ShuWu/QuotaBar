using System.Runtime.InteropServices;
using System.Runtime.InteropServices.Marshalling;
using QuotaBar_WinUI.ViewModels;

namespace QuotaBar_WinUI;

// ITaskbarList3 extends ITaskbarList2. Keep the inherited vtable slots in order.
internal sealed partial class TaskbarProgress
{
    [GeneratedComInterface, Guid("EA1AFB91-9E28-4B86-90E9-9E9F8A5EEFAF")]
    internal partial interface ITaskbarList3
    {
        void HrInit();
        void AddTab(nint hwnd);
        void DeleteTab(nint hwnd);
        void ActivateTab(nint hwnd);
        void SetActiveAlt(nint hwnd);
        void MarkFullscreenWindow(nint hwnd, [MarshalAs(UnmanagedType.Bool)] bool fullscreen);
        void SetProgressValue(nint hwnd, ulong completed, ulong total);
        void SetProgressState(nint hwnd, uint flags);
    }

    [LibraryImport("ole32.dll")]
    private static partial int CoCreateInstance(in Guid clsid, nint outer, uint context, in Guid iid,
                                                out ITaskbarList3 taskbar);

    private ITaskbarList3? taskbar;
    public void Update(nint hwnd, Account? account)
    {
        const uint none = 0, normal = 2, error = 4;
        try
        {
            if (taskbar is null)
            {
                var clsid = new Guid("56FDF344-FD6D-11D0-958A-006097C9A090");
                var iid = typeof(ITaskbarList3).GUID;
                if (CoCreateInstance(clsid, 0, 1, iid, out var instance) < 0) return;
                instance.HrInit();
                taskbar = instance;
            }
            if (account is not { Failed: false } || account.Metrics.FirstOrDefault(m => m.HasBar) is not { } meter)
            {
                taskbar.SetProgressState(hwnd, none);
                return;
            }
            taskbar.SetProgressValue(hwnd, (ulong)Math.Round(meter.Progress * 10), 1000);
            taskbar.SetProgressState(hwnd, meter.Low ? error : normal);
        }
        catch (Exception e) when (e is COMException or InvalidCastException) { taskbar = null; } // Explorer may be restarting.
    }
}
