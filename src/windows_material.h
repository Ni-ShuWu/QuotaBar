#pragma once
#include <windows.h>
#include <dwmapi.h>

namespace qb {
inline bool highContrast() {
    HIGHCONTRASTW contrast{sizeof contrast};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof contrast,&contrast,0) &&
           (contrast.dwFlags&HCF_HIGHCONTRASTON);
}

inline DWORD windowsBuild() {
    OSVERSIONINFOW os{sizeof os};
    using Version=LONG (WINAPI*)(OSVERSIONINFOW*);
    auto version=reinterpret_cast<Version>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"RtlGetVersion"));
    return version && version(&os)==0?os.dwBuildNumber:0;
}

// Clip the actual HWND, including the acrylic behind DirectComposition.
// Windows 11 supplies its own antialiased corners.
inline void clipPanel(HWND hwnd,int width,int height) {
    static const bool needsRegion=windowsBuild()<22000;
    if (!needsRegion || width<1 || height<1) return;
    const int diameter=MulDiv(20,GetDpiForWindow(hwnd),96);
    // The lower-right bounds are exclusive. Windows owns the region on success.
    auto region=CreateRoundRectRgn(0,0,width+1,height+1,diameter,diameter);
    if (region && !SetWindowRgn(hwnd,region,TRUE)) DeleteObject(region);
}

// Micula already requests DWMSBT_MAINWINDOW. Only older DWM versions
// need a compatibility path. Never paint through a failed backdrop.
inline bool legacyMaterial(HWND hwnd,bool dark) {
    const auto build=windowsBuild();
    if (build<17763 || build>=22621) return false;
    DWORD enabled=1,bytes=sizeof enabled;
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"EnableTransparency",RRF_RT_REG_DWORD,nullptr,&enabled,&bytes);
    BOOL allow=enabled && !highContrast() && !GetSystemMetrics(SM_REMOTESESSION);
    if (build>=22000) {
        // Windows 11 21H2, before DWMWA_SYSTEMBACKDROP_TYPE.
        return SUCCEEDED(DwmSetWindowAttribute(hwnd,1029,&allow,sizeof allow)) && allow;
    }
    // Windows 10 has no documented DWM acrylic attribute. Resolve the
    // optional WCA_ACCENT_POLICY entry point and disable it on opt-out.
    struct Accent { int state,flags; DWORD tint,animation; };
    struct Attribute { int id; Accent* data; SIZE_T size; };
    using Apply=BOOL (WINAPI*)(HWND,Attribute*);
    auto apply=reinterpret_cast<Apply>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetWindowCompositionAttribute"));
    Accent accent{allow?4:0,0,dark?0xCC202020u:0xCCF5F5F5u,0};
    Attribute attribute{19,&accent,sizeof accent};
    return apply && apply(hwnd,&attribute) && allow;
}
}
