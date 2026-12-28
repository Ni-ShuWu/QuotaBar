#pragma once
#include <windows.h>
#include <algorithm>
#include "submenu.h"

namespace qb {
inline POINT iconCenter(const RECT& r) {
    return {r.left+(r.right-r.left)/2,r.top+(r.bottom-r.top)/2};
}

// Explorer can already be reporting the overflow chevron by the time we
// receive the mouse callback. In that case keep the actual click location.
inline RECT clickedIcon(RECT icon,POINT click,int radius) {
    if (PtInRect(&icon,click)) return icon;
    return {click.x-radius,click.y-radius,click.x+radius,click.y+radius};
}

// Read Explorer's flyout before either of our windows takes focus. Never
// dismiss, move or change the z-order of the shell's window.
inline RECT overflowAt(POINT point) {
    for (auto name:{L"TopLevelWindowForOverflowXamlIsland",L"NotifyIconOverflowWindow"}) {
        HWND popup=nullptr;
        while ((popup=FindWindowExW(nullptr,popup,name,nullptr))!=nullptr) {
            RECT bounds{};
            if (IsWindowVisible(popup) && GetWindowRect(popup,&bounds) && PtInRect(&bounds,point))
                return bounds;
        }
    }
    return {};
}

struct TrayPlacement {
    RECT box;
    int dx,dy; // direction of the reveal animation
};
inline int centeredLeft(RECT work,int center,int width,int margin) {
    const int spare=std::max<int>(0,work.right-work.left-width);
    const int inset=std::min(margin,spare/2);
    return std::clamp<int>(center-width/2,work.left+inset,work.left+spare-inset);
}

// Keep the clicked row clear, with the visible menu centered on the release.
// The keyboard uses the middle of the row as its point of reference.
inline RECT placeRowMenu(RECT work,RECT row,int x,int width,int desired,int dpi,RECT overflow={}) {
    const int gap=MulDiv(2,dpi,96);
    const int margin=MulDiv(10,dpi,96);
    const int left=centeredLeft(work,x,width,margin);
    if (!IsRectEmpty(&overflow)) {
        if (row.bottom<=overflow.top) work.bottom=std::min(work.bottom,overflow.top);
        if (row.top>=overflow.bottom) work.top=std::max(work.top,overflow.bottom);
    }
    const int above=row.top-gap-work.top-margin;
    const int below=work.bottom-margin-row.bottom-gap;
    const bool down=above<desired && below>above;
    const int height=std::min(desired,std::max(1,down?below:above));
    const int top=down?row.bottom+gap:row.top-gap-height;
    return {left,top,left+width,top+height};
}

inline submenu::Rect menuRect(RECT r) {
    return {int(r.left),int(r.top),int(r.right),int(r.bottom)};
}
inline RECT placeSubmenu(RECT work,RECT parent,RECT row,int width,int desired,int pad,int dpi,RECT overflow={}) {
    auto b=submenu::place(menuRect(work),menuRect(parent),menuRect(row),width,desired,pad,
                          MulDiv(6,dpi,96),menuRect(overflow));
    return {b.left,b.top,b.right,b.bottom};
}
inline int submenuProgress(POINT start,POINT point,RECT child,int dpi) {
    return submenu::progress({int(start.x),int(start.y)},{int(point.x),int(point.y)},menuRect(child),MulDiv(5,dpi,96));
}

inline TrayPlacement placeTrayPanel(RECT work,RECT icon,int width,int desired,int dpi,RECT monitor={},RECT overflow={}) {
    auto px=[dpi](int dip){return MulDiv(dip,dpi,96);};
    const auto center=iconCenter(icon);
    const int gap=px(10);
    const int available=work.bottom-work.top;
    const int x=centeredLeft(work,center.x,width,gap);
    // Keep the clicked column, even when Explorer has multiple rows. The
    // visible flyout's top edge replaces the taskbar edge for this opening.
    if (PtInRect(&overflow,center)) {
        const int above=overflow.top-work.top-gap;
        const int below=work.bottom-overflow.bottom-gap;
        // A flyout against the top of the screen can only open downwards.
        const bool down=above<px(80) && below>above;
        const int height=std::min(desired,std::max(1,down?below:above));
        const int y=down?overflow.bottom:overflow.top-height;
        return {{x,y,x+width,y+height},0,down?-1:1};
    }
    enum Edge { Bottom,Top,Left,Right };
    Edge edge=Bottom;
    if (center.y<work.top) edge=Top;
    else if (center.y>=work.bottom) edge=Bottom;
    else if (center.x<work.left) edge=Left;
    else if (center.x>=work.right) edge=Right;
    else if (!IsRectEmpty(&monitor)) {
        int nearest=INT_MAX;
        auto consider=[&](Edge e,int inset,int distance) {
            if (inset>0 && distance<nearest) { nearest=distance; edge=e; }
        };
        consider(Bottom,monitor.bottom-work.bottom,work.bottom-center.y);
        consider(Top,work.top-monitor.top,center.y-work.top);
        consider(Left,work.left-monitor.left,center.x-work.left);
        consider(Right,monitor.right-work.right,work.right-center.x);
    }
    if (edge==Left || edge==Right) {
        const bool left=edge==Left;
        const int height=std::min(desired,available-2*gap);
        const int sideX=left?work.left:work.right-width;
        const int y=std::clamp<int>(center.y-height/2,work.top+gap,work.bottom-height-gap);
        return {{sideX,y,sideX+width,y+height},left?-1:1,0};
    }
    const int height=std::min(desired,available-gap);
    const int y=edge==Top?work.top:work.bottom-height;
    return {{x,y,x+width,y+height},0,edge==Top?-1:1};
}
}
