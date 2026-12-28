#pragma once
#include "menu_ui.h"
#include "tray_position.h"
#include <micula/menu.h>

namespace menu_ui {
// Use Micula for focus, hit testing, accessibility, scrolling and submenus.
// The same paint pass is installed on both levels of the flyout.
struct ChoicePanel final : MenuPanel {
    Glass glass;
    void Paint(const Painter& p) override {
        auto& m=*menu;
        p.Shadow(rect,10,1,Menu::kShadowReach,Menu::kShadowDrop);
        p.FillRound(rect,10,Rgb(p.pal->dark?0x202037:0xE5E7FF,0.95f));
        glass.rect=rect;
        glass.Paint(p);
        const float top=rect.top+Menu::kPad;
        p.rt->PushAxisAlignedClip({rect.left,top,rect.right,top+m.viewH},D2D1_ANTIALIAS_MODE_ALIASED);
        for (int i=0;i<int(m.rows.size());++i) {
            auto& row=m.rows[i];
            float y=rect.top+row.top,cy=y+row.h/2;
            if (y+row.h<=top || y>=top+m.viewH) continue;
            float l=rect.left+Menu::kPad,r=rect.left+m.RowRight();
            using Kind=Menu::Row::Kind;
            if (row.kind==Kind::Separator) {
                p.Line(l+10,cy,r-10,cy,Fade(p.pal->textPrimary,0.15f));
                continue;
            }
            bool hot=row.enabled && (i==m.hot || (m.hot<0 && i==m.subRow && m.SubShown()));
            auto fg=hot?Rgb(0xFFFFFF):row.enabled?p.pal->textPrimary:Fade(p.pal->textPrimary,0.4f);
            auto muted=hot?Rgb(0xFFFFFF,0.88f):secondary(p);
            auto accent=hot?fg:Rgb(p.pal->dark?0x92BFFF:0x124ABB);
            if (hot || row.checked)
                p.FillRound({l+1,y+1,r-1,y+row.h-1},6,hot?blue():Fade(blue(),0.17f));
            float left=l+12,right=r-12;
            if (m.iconColumn) {
                if (row.checked) {
                    auto brush=p.Brush(accent);
                    p.rt->DrawLine({left,cy},{left+4,cy+4},brush,1.8f);
                    p.rt->DrawLine({left+3.4f,cy+4},{left+11,cy-4},brush,1.8f);
                } else if (row.icon) {
                    row.icon.Paint(p,{left,y,left+18,y+row.h},fg,p.font->iconSmall);
                }
                left+=24;
            }
            if (row.kind==Kind::Sub) {
                p.Text(glyph::kChevronRight,{right-12,y,right+2,y+row.h},p.font->iconSmall,muted);
                right-=20;
            }
            if (!row.shortcut.empty()) {
                float w=std::ceil(p.font->Measure(p.font->caption,row.shortcut));
                bool active=row.shortcut==L"使用中";
                if (active) {
                    auto ink=hot?fg:Rgb(p.pal->dark?0x91E5B0:0x156139);
                    p.FillEllipse(right-w-8,cy,3,3,ink);
                    muted=ink;
                }
                p.Text(row.shortcut,{right-w,y,right+1,y+row.h},p.font->caption,muted);
                right-=w+(active?19:10);
            }
            p.Text(row.text.Get(m.LanguageContext()),{left,y,right,y+row.h},
                   row.checked?p.font->bodyStrong:p.font->body,fg);
        }
        p.rt->PopAxisAlignedClip();
    }
};

struct FlyMenu final : Menu {
    RECT trayIcon{},overflow{},sourceRow{};
    POINT origin{};
    explicit FlyMenu(bool focus=false,bool nested=false) {
        activates=focus;
        content->Remove(panel);
        panel=Add(new ChoicePanel());
        panel->menu=this;
        bar=panel->Add(new ScrollBar([this](float to,bool glide){ BarScrolled(to,glide); }));
        if (!nested) sub=std::make_unique<FlyMenu>(false,true);
    }
    void OnPlaced() override {
        Menu::OnPlaced();
        const bool fromPanel=!IsRectEmpty(&sourceRow);
        if (!hwnd || !panel || (!fromPanel && IsRectEmpty(&trayIcon))) return;
        MONITORINFO mi{sizeof mi};
        if (!GetMonitorInfoW(MonitorFromPoint(origin,MONITOR_DEFAULTTONEAREST),&mi)) return;
        // Align the visible menu, not the transparent shadow surrounding
        // the popup HWND. OnPlaced also runs before the first visible frame.
        auto place=[&](RECT body) {
            const int width=body.right-body.left,height=body.bottom-body.top;
            if (fromPanel) return qb::placeRowMenu(mi.rcWork,sourceRow,origin.x,width,height,dpi,overflow);
            return qb::placeTrayPanel(mi.rcWork,trayIcon,width,height,dpi,mi.rcMonitor,overflow).box;
        };
        auto body=ScreenBox(panel);
        auto dest=place(body);
        const int height=dest.bottom-dest.top;
        const bool clip=height<body.bottom-body.top;
        if (clip) {
            // Micula measures against the whole monitor. Limit its scroll
            // viewport to the space above the flyout, including at fractional DPI.
            limit=panelH=(std::lround(kMargin*scale())+height)/scale()-kMargin;
            viewH=std::max(0.f,panelH-2*kPad);
            panelW+=kBarRoom-barRoom;
            barRoom=kBarRoom;
            Menu::OnPlaced();
            PlaceBar();
            body=ScreenBox(panel);
            dest=place(body);
        }
        RECT window{};
        if (!GetWindowRect(hwnd,&window) || (!clip && body.left==dest.left && body.top==dest.top)) return;
        SetWindowPos(hwnd,nullptr,window.left+dest.left-body.left,window.top+dest.top-body.top,
                     std::lround((panelW+2*kMargin)*scale()),std::lround((panelH+2*kMargin)*scale()),
                     SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER|(clip?0:SWP_NOSIZE));
        if (clip) Resize();
    }
    bool OnMessage(UINT msg,WPARAM key,LPARAM args) override {
        if (msg==WM_CLOSE) { Close(); return true; }
        if (msg==WM_KEYDOWN && SubShown()) {
            if (key==VK_LEFT) { CloseSub(); return true; }
            return sub->TakeInput(msg,key,args);
        }
        return Menu::OnMessage(msg,key,args);
    }
    void present(Surface& source,const Anchor& anchor,const std::function<void(Menu&)>& build) {
        languageHost=&source;
        origin=anchor.at;
        OpenAt(build,anchor);
        if (!Shown()) return;
        if (source.app && !app) source.app->Add(*this);
        if (activates) SetForegroundWindow(hwnd);
    }
};
inline Str shortName(Str name,float width) {
    auto& font=CurrentFonts();
    if (font.Measure(font.body,name)<=width) return name;
    size_t count=0;
    while (count<name.size()) {
        size_t next=count+1;
        if (IS_HIGH_SURROGATE(name[count]) && next<name.size()) ++next;
        if (font.Measure(font.body,name.substr(0,next)+L"…")>width) break;
        count=next;
    }
    return name.substr(0,count)+L"…";
}
}
