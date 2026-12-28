#pragma once
#include "menu_ui.h"
#include "tray_position.h"
#include <micula/menu.h>

namespace menu_ui {
// Use Micula for focus, hit testing, accessibility, scrolling and submenus.
// The same paint pass is installed on both levels of the flyout.
struct ChoicePanel final : MenuPanel {
    Glass glass;
    struct Quota {
        double remaining=-1;
        Str tip;
        bool active=false;
    };
    std::vector<Quota> quotas;
    Tip TipAt(float x,float y) const override {
        int i=menu->RowAt(x,y);
        if (i<0 || i>=int(quotas.size()) || quotas[i].tip.empty()) return {};
        auto& row=menu->rows[i];
        return {quotas[i].tip,{rect.left,rect.top+row.top,rect.right,rect.top+row.top+row.h},true};
    }
    int progress=0;
    float pendingX=0,pendingY=0;
    POINT screenPoint(float x,float y) const {
        const auto pt=menu->ScreenBox(this,{x,y,x,y});
        return {pt.left,pt.top};
    }
    void OnPointerMove(float x,float y) override {
        if (menu->SubShown()) {
            const int row=menu->RowAt(x,y);
            // Reuse Micula's dwell timer: opening/closing a branch already
            // cancels it. Keep moveX/Y at the last point on the opener.
            if (row!=menu->subRow && menu->armed<0 && menu->moved &&
                menu->RowAt(menu->moveX,menu->moveY)==menu->subRow) {
                auto& child=*menu->sub;
                const int dx=qb::submenuProgress(screenPoint(menu->moveX,menu->moveY),screenPoint(x,y),
                                                  child.ScreenBox(child.panel),menu->dpi);
                if (!menu->open.Running()) progress=0;
                if (dx>0 && dx+MulDiv(2,menu->dpi,96)>=progress) {
                    pendingX=x;
                    pendingY=y;
                    if (dx>progress) {
                        progress=dx;
                        menu->open.Start(menu,qb::submenu::dwellMs,[this] {
                            menu->open.Stop();
                            if (menu->SubShown() && menu->moved && menu->hovered==this)
                                MenuPanel::OnPointerMove(pendingX,pendingY);
                        });
                    }
                    return;
                }
            }
            menu->open.Stop();
            if (row==menu->subRow && menu->hot!=row) {
                // Returning from the child should not rebuild it or reset its scroll.
                menu->hot=row;
                menu->highlightByHover=true;
                Invalidate();
            }
        }
        int before=menu->hot;
        MenuPanel::OnPointerMove(x,y);
        if (before!=menu->hot && !quotas.empty()) menu->TipChanged();
    }
    void OnPress(float x,float y) override {
        if (menu->SubShown()) {
            menu->open.Stop();
            // A press overrides any pending hover. Record the actual press
            // point so dragging back to the opener is a new move.
            menu->moved=false;
            MenuPanel::OnPointerMove(x,y);
        }
        MenuPanel::OnPress(x,y);
    }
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
                auto quota=i<int(quotas.size())?&quotas[i]:nullptr;
                bool active=quota?quota->active:row.shortcut==L"使用中";
                if (active) {
                    auto ink=hot?fg:Rgb(p.pal->dark?0x91E5B0:0x156139);
                    p.FillEllipse(right-w-8,cy,3,3,ink);
                    muted=ink;
                }
                if (quota && quota->remaining>=0) {
                    auto amount=quota->remaining;
                    w=std::max(w,46.f);
                    aligned(p,row.shortcut,{right-w,y,right+1,cy+5},p.font->caption,muted);
                    p.FillRound({right-w,cy+6,right,cy+9},1.5f,Fade(fg,0.17f));
                    if (amount>0) {
                        auto fill=hot?fg:Rgb(amount<=10?0xE96058:amount<=25?0xD7922B:0x46AF81);
                        p.FillRound({right-w,cy+6,right-w+std::max(3.f,w*float(amount)/100),cy+9},1.5f,fill);
                    }
                } else p.Text(row.shortcut,{right-w,y,right+1,y+row.h},p.font->caption,muted);
                right-=w+(active?19:10);
            }
            p.Text(row.text.Get(m.LanguageContext()),{left,y,right,y+row.h},
                   row.checked?p.font->bodyStrong:p.font->body,fg);
        }
        p.rt->PopAxisAlignedClip();
    }
};

// Call immediately after adding an account row in the panel's FlyMenu.
inline void accountMeter(Menu& menu,double remaining,Str tip,bool active=false) {
    auto& quotas=static_cast<ChoicePanel*>(menu.panel)->quotas;
    quotas.resize(menu.rows.size());
    if (!(remaining>=0 && remaining<=100)) remaining=-1;
    quotas.back()={remaining,std::move(tip),active};
    menu.rows.back().shortcut=remaining>=0?L"剩余 "+percent(remaining):active?L"使用中":L"—";
}

struct FlyMenu final : Menu {
    Tips tips{*this};
    RECT trayIcon{},overflow{},sourceRow{};
    POINT origin{};
    FlyMenu* parentMenu;
    explicit FlyMenu(bool focus=false,FlyMenu* parent=nullptr):parentMenu(parent) {
        activates=focus;
        content->Remove(panel);
        panel=Add(new ChoicePanel());
        panel->menu=this;
        bar=panel->Add(new ScrollBar([this](float to,bool glide){ BarScrolled(to,glide); }));
        if (!parent) sub=std::make_unique<FlyMenu>(false,this);
    }
    RECT opener() const {
        const auto& row=rows[subRow];
        auto box=panel->rect;
        box.top+=row.top;
        box.bottom=box.top+row.h;
        return ScreenBox(panel,box);
    }
    void OnTick(float dt) override {
        float before=scrolled;
        Menu::OnTick(dt);
        if (SubShown() && scrolled!=before) {
            open.Stop();
            moved=false;
            const auto& row=rows[subRow];
            if (row.top+row.h<=kPad || row.top>=kPad+viewH) CloseSub();
            else sub->OnPlaced();
        }
    }
    void OnPlaced() override {
        Menu::OnPlaced();
        RECT parentBox{},trigger{};
        if (parentMenu) {
            if (parentMenu->subRow<0 || parentMenu->subRow>=int(parentMenu->rows.size())) return;
            parentBox=parentMenu->ScreenBox(parentMenu->panel);
            trigger=parentMenu->opener();
            origin=qb::iconCenter(parentBox);
        }
        const bool fromPanel=!IsRectEmpty(&sourceRow);
        if (!hwnd || !panel || (!parentMenu && !fromPanel && IsRectEmpty(&trayIcon))) return;
        MONITORINFO mi{sizeof mi};
        if (!GetMonitorInfoW(MonitorFromPoint(origin,MONITOR_DEFAULTTONEAREST),&mi)) return;
        // Align the visible menu, not the transparent shadow surrounding
        // the popup HWND. OnPlaced also runs before the first visible frame.
        auto place=[&](RECT body) {
            const int width=body.right-body.left,height=body.bottom-body.top;
            if (parentMenu) {
                const int pad=std::lround((kMargin+kPad)*scale())-std::lround(kMargin*scale());
                return qb::placeSubmenu(mi.rcWork,parentBox,trigger,width,height,pad,dpi,parentMenu->overflow);
            }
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
        if (msg==WM_SHOWWINDOW && !key && onHoverMoved) onHoverMoved(hovered,nullptr);
        if (msg==WM_CLOSE) { Close(); return true; }
        if (msg==WM_KEYDOWN && SubShown()) {
            if (key==VK_LEFT) { CloseSub(); return true; }
            return sub->TakeInput(msg,key,args);
        }
        return Menu::OnMessage(msg,key,args);
    }
    void present(Surface& source,const Anchor& anchor,const std::function<void(Menu&)>& build) {
        static_cast<ChoicePanel*>(panel)->quotas.clear();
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
