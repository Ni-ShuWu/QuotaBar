#pragma once
#include <windows.h>
#include <algorithm>
#include "quota.h"

namespace qb {
// Render the active model's real windows into a premultiplied 32-bit tray icon.
// Windows scales the 32px image to the notification area's current DPI.
inline HICON trayMeter(const Usage& u,bool used) {
    double values[2]{};
    int count=0;
    u.eachWindow([&](Period,WindowData w){values[count++]=used?100-w.remaining:w.remaining;});
    if (!count) return nullptr;
    DWORD light=0,bytes=sizeof light;
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"SystemUsesLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&bytes);
    // Reference grid at 2x: 15pt wide, 6pt and 4pt high, or one 8pt bar.
    constexpr int size=36;
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),size,-size,1,32,BI_RGB};
    void* bits=nullptr;
    auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if (!bitmap) return nullptr;
    auto pixels=static_cast<DWORD*>(bits);
    std::fill_n(pixels,size*size,0u);
    for (int i=0;i<count;++i) {
        int cy=count==1?18:(i?27:11);
        int radius=count==1?8:(i?4:6);
        for (int y=-radius;y<radius;++y) for (int x=3;x<33;++x) {
            double dx=std::max(0.,std::abs(x-17.5)-(15-radius));
            double d=std::sqrt(dx*dx+(y+.5)*(y+.5));
            double coverage=std::clamp(radius+.5-d,0.,1.);
            double filled=std::clamp(values[i]*.30-(x-3),0.,1.);
            double track=d>=radius-2?0.60:0.28;
            DWORD alpha=DWORD(255*coverage*(track+(1-track)*filled)+.5);
            DWORD channel=light?alpha/9:alpha;
            pixels[(cy+y)*size+x]=(alpha<<24)|channel*0x010101;
        }
    }
    BYTE zero[((size+15)/16)*2*size]{};
    auto mask=CreateBitmap(size,size,1,1,zero);
    ICONINFO icon{TRUE,0,0,mask,bitmap};
    HICON result=mask?CreateIconIndirect(&icon):nullptr;
    DeleteObject(mask);
    DeleteObject(bitmap);
    return result;
}
}
