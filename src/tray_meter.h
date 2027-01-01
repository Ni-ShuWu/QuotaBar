#pragma once
#include <windows.h>
#include <algorithm>
#include "quota.h"
#include "windows_material.h"

namespace qb {
// Render the active model's real windows into a premultiplied 32-bit tray icon.
// Rasterize at the notification area's physical size to keep track edges crisp.
inline HICON trayMeter(const Usage& u,bool used,UINT dpi) {
    double values[2]{};
    int count=0;
    u.eachWindow([&](Period,WindowData w){values[count++]=used?100-w.remaining:w.remaining;});
    if (!count) return nullptr;
    DWORD light=0,bytes=sizeof light;
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"SystemUsesLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&bytes);
    const bool contrast=highContrast();
    const COLORREF ink=contrast?GetSysColor(COLOR_BTNTEXT):light?RGB(25,25,25):RGB(255,255,255);
    const int size=std::clamp(MulDiv(16,dpi,96),16,96);
    const double scale=size/16.;
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),size,-size,1,32,BI_RGB};
    void* bits=nullptr;
    auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if (!bitmap) return nullptr;
    auto pixels=static_cast<DWORD*>(bits);
    std::fill_n(pixels,size*size,0u);
    for (int i=0;i<count;++i) {
        const int top=MulDiv(count==1?4:i?9:2,size,16);
        const int bottom=MulDiv(count==1?12:i?14:7,size,16);
        const double radius=(bottom-top)/2.;
        const double pad=std::round(scale);
        const double span=size-2*pad;
        for (int y=top;y<bottom;++y) for (int x=0;x<size;++x) {
            double dx=std::max(0.,std::abs(x+.5-size/2.)-(span/2-radius));
            double dy=y+.5-top-radius;
            double edge=radius-std::sqrt(dx*dx+dy*dy);
            double coverage=std::clamp(edge+.5,0.,1.);
            double filled=std::clamp(values[i]*span/100-(x-pad),0.,1.);
            double track=edge<scale?(contrast?1.:.65):(contrast?0.:.20);
            DWORD alpha=DWORD(255*coverage*(track+(1-track)*filled)+.5);
            auto premul=[alpha](DWORD v){return (alpha*v+127)/255;};
            pixels[y*size+x]=(alpha<<24)|(premul(GetRValue(ink))<<16)|
                              (premul(GetGValue(ink))<<8)|premul(GetBValue(ink));
        }
    }
    BYTE zero[96*96/8]{};
    auto mask=CreateBitmap(size,size,1,1,zero);
    ICONINFO icon{TRUE,0,0,mask,bitmap};
    HICON result=mask?CreateIconIndirect(&icon):nullptr;
    DeleteObject(mask);
    DeleteObject(bitmap);
    return result;
}
}
