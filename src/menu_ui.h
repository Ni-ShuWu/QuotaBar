#pragma once
#include <micula/button.h>
#include <micula/row_layout.h>
#include <micula/scroll_view.h>
#include <micula/text.h>
#include <micula/tip.h>
#include <d2d1_3.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <ctime>
#include "quota_presentation.h"

namespace menu_ui {
using namespace micula;
using Microsoft::WRL::ComPtr;
using Str=std::wstring;
inline auto tint(bool google) { return Rgb(google?0x60BA7E:0x49A3B0); }
inline auto blue() { return Rgb(0x3478F6); }
// Dimensions are in logical pixels. The reference menu is 620 px wide at 2x.
constexpr int menuWidth=310;
constexpr float edge=6,inset=16-edge;
inline auto secondary(const Painter& p) { return Fade(p.pal->textPrimary,0.58f); }
inline void configureFonts() {
    auto& f=CurrentFonts();
    auto set=[&](IDWriteTextFormat*& format,float size,DWRITE_FONT_WEIGHT weight) {
        if (auto next=MakeFormat(f.dw,L"Segoe UI Variable Text",weight,size)) {
            if (format) format->Release();
            format=next;
        }
    };
    set(f.body,13.5f,DWRITE_FONT_WEIGHT_NORMAL);
    set(f.bodyStrong,13.5f,DWRITE_FONT_WEIGHT_SEMI_BOLD);
    set(f.caption,10.75f,DWRITE_FONT_WEIGHT_MEDIUM);
    set(f.subtitle,14.f,DWRITE_FONT_WEIGHT_BOLD);
    ++f.formatGeneration;
    for (auto& widths:f.widths) widths.clear();
}

// Tint the system blur, keeping the menu readable over a busy desktop.
struct Glass : View {
    PointF slideOffset{};
    PointF ChildVisualOffset(const Widget&) const override { return slideOffset; }
    ComPtr<ID2D1RadialGradientBrush> glow;
    ComPtr<ID2D1DeviceContext> device;
    void Paint(const Painter& p) override {
        bool dark=p.pal->dark;
        if (device.Get()!=p.rt || dark!=lastDark) {
            device=p.rt;
            lastDark=dark;
            glow.Reset();
            D2D1_GRADIENT_STOP stops[]={
                {0,Rgb(dark?0x6A456D:0xFFDAFF,0.82f)},
                {1,Rgb(dark?0x403E68:0xD0D5FF,0.f)}
            };
            ComPtr<ID2D1GradientStopCollection> colors;
            if (SUCCEEDED(p.rt->CreateGradientStopCollection(stops,2,&colors)))
                p.rt->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties({54,105},{0,0},304,165),
                    colors.Get(),&glow);
        }
        p.FillRound(rect,10,Rgb(dark?0x212238:0xBCC2FF,0.84f));
        auto box=D2D1::RoundedRect(rect,10,10);
        if (glow) p.rt->FillRoundedRectangle(box,glow.Get());
        p.StrokeRound(rect,10,Rgb(0xFFFFFF,dark?0.21f:0.67f),0.8f);
    }
    bool lastDark=false;
};
inline Str percent(double n) {
    wchar_t s[24];
    swprintf(s,24,n==int(n)?L"%.0f%%":L"%.1f%%",n);
    return s;
}
inline Str resetText(int64_t reset,bool clockTime) {
    if (reset<=0 || reset>32503680000LL) return L"";
    auto mins=(reset-std::time(nullptr)+59)/60;
    if (mins<=0) return L"等待重置";
    if (clockTime) {
        std::time_t t=reset;
        tm local{};
        if (localtime_s(&local,&t)) return L"";
        wchar_t when[32];
        wcsftime(when,32,L"%m/%d %H:%M",&local);
        return Str(when)+L" 重置";
    }
    Str left;
    if (mins>=1440) left=std::to_wstring(mins/1440)+L" 天 ";
    if (mins>=60) left+=std::to_wstring(mins/60%24)+L" 小时 ";
    if (mins<1440) left+=std::to_wstring(mins%60)+L" 分钟 ";
    return left+L"后重置";
}
inline void aligned(const Painter& p,const Str& text,RectF box,IDWriteTextFormat* f,
                    D2D1_COLOR_F color,float alignment=1) {
    box.left+=std::max(0.f,Width(box)-std::ceil(p.font->Measure(f,text)))*alignment;
    p.Text(text,box,f,color);
}
inline void track(const Painter& p,RectF box,double value,bool google,float opacity=1.f) {
    float r=Height(box)/2;
    p.FillRound(box,r,Fade(p.pal->textPrimary,opacity*(Height(box)>4?0.075f:0.24f)));
    if (value<=0) return;
    box.right=box.left+std::max(2*r,Width(box)*float(value/100));
    p.FillRound(box,r,Fade(tint(google),opacity));
}

struct Divider : Widget {
    micula::Want Measure(const Room&) const override { return {Axis::Fill(),Axis::Fixed(13)}; }
    void Paint(const Painter& p) override {
        p.Fill({rect.left+inset,rect.top+6,rect.right-inset,rect.top+7},Fade(p.pal->textPrimary,0.16f));
    }
    bool Covers(float,float) const override { return false; }
};

enum class Symbol { None, Key, Chart, Pulse, Settings, Pin, More };
struct Item : Button {
    Symbol symbol;
    bool marked=false;
    Item(Str label,Symbol icon,std::function<void()> cb)
        : Button(std::move(label),ButtonStyle::Subtle,std::move(cb)),symbol(icon) {}
    micula::Want Measure(const Room&) const override {
        return {symbol==Symbol::Pin || symbol==Symbol::More?Axis::Fixed(34):Axis::Fill(),Axis::Fixed(24)};
    }
    void icon(const Painter& p,D2D1_COLOR_F color) const {
        auto old=p.Save();
        p.rt->SetTransform(D2D1::Matrix3x2F::Translation(rect.left+inset+1,rect.top+5)*old);
        auto brush=p.Brush(color);
        auto line=[&](float x,float y,float endX,float endY) {
            p.rt->DrawLine({x,y},{endX,endY},brush,1.15f);
        };
        if (symbol==Symbol::Key) {
            p.rt->DrawEllipse(D2D1::Ellipse({7,4.1f},3,3),brush,1.1f);
            p.FillEllipse(7,3.4f,0.88f,0.88f,color);
            line(6,7,6,12); line(6,11.7f,7.6f,13); line(7.3f,13,9,11.6f);
            line(8.6f,12,7.7f,10.5f); line(7.5f,11,9,9.5f); line(9,9.7f,7.7f,8.3f); line(7.8f,8.5f,8,7);
        } else if (symbol==Symbol::Chart) {
            for (int i=0;i<3;++i) {
                float x=1+i*4.75f;
                p.StrokeRound({x,7.f-i*2.5f,x+3.5f,13},1.2f,color,1.1f);
            }
        } else if (symbol==Symbol::Pulse) {
            line(1.5f,7.5f,4.8f,7.5f); line(4.3f,8,6,2);
            line(6,2,8,12); line(8,12,10,5); line(10,5,11,7.5f); line(10.7f,7.5f,13,7.5f);
            for (auto pt:{Point(6,2),Point(8,12),Point(10,5)}) p.FillEllipse(pt.x,pt.y,0.58f,0.58f,color);
        }
        p.Restore(old);
    }
    void Paint(const Painter& p) override {
        auto fg=enabled?p.pal->textPrimary:Fade(p.pal->textPrimary,0.43f);
        if (enabled && (hoverT>0 || marked)) {
            const float t=marked?1.f:hoverT;
            p.FillRound(rect,5,Fade(blue(),t));
            fg=Mix(fg,Rgb(0xFFFFFF),t);
        }
        auto box=rect;
        box.left+=inset; box.right-=inset;
        if (symbol==Symbol::Pin || symbol==Symbol::More) {
            p.Text(symbol==Symbol::Pin?glyph::kPin:glyph::kMore,box,p.font->iconSmall,fg);
            return;
        }
        if (symbol==Symbol::Settings) {
            p.Text(glyph::kSettings,box,p.font->iconSmall,fg);
            box.left+=23;
        } else if (symbol!=Symbol::None) {
            icon(p,fg);
            box.left+=23;
        }
        p.Text(GetLabel(),box,p.font->body,fg);
    }
};

// The same menu can open from different controls. Carry its actual source
// and distinguish a pointer release from keyboard activation.
struct MenuSource {
    Widget* widget;
    bool pointer;
    bool context=false;
};
template<class Base>
struct MenuTrigger : Base {
    using Action=std::function<void(MenuSource)>;
    Action open;
    template<class Style>
    MenuTrigger(Str label,Style style,Action action)
        : Base(std::move(label),style,{}),open(std::move(action)) {}
    void OnClick() override { if (this->enabled) open({this,true}); }
    void OnActivate() override { if (this->enabled) open({this,false}); }
};
using PopupItem=MenuTrigger<Item>;

struct Footer : View {
    PopupItem* settings;
    menu_ui::Item* pin;
    Footer(PopupItem::Action options,std::function<void()> toggle,PopupItem::Action more) {
        auto layout=new RowLayout();
        layout->spec.rowGap=2;
        SetLayout(layout);
        settings=Add(new PopupItem(L"设置…",Symbol::Settings,std::move(options)));
        pin=Add(new menu_ui::Item(L"固定面板",Symbol::Pin,std::move(toggle)));
        setPinned(false);
        Add(new PopupItem(L"更多",Symbol::More,std::move(more)))->SetTips(L"更多操作");
    }
    void setPinned(bool pinned) {
        pin->marked=pinned;
        const auto label=pinned?L"取消固定面板":L"固定面板";
        pin->SetAccessibleName(label);
        pin->SetTips(label);
        pin->Invalidate();
    }
};

// A shared selection plate stays continuous when the user changes direction.
struct Switcher : View {
    motion::Track slot;
    std::function<void(int,int)> reorder;
    std::function<void(int)> cycle;
    int dragFrom=-1,dragTo=-1;
    float wheel=0;
    bool OnWheel(float,float,float notches) override {
        if (!cycle || dragFrom>=0) return false;
        if (wheel*notches<0) wheel=0;
        wheel+=notches;
        if (std::abs(wheel)>=1) {
            cycle(wheel>0?-1:1);
            wheel=0;
        }
        return true;
    }
    void select(int index,bool animate) {
        if (animate && Animations()) slot.To(float(index));
        else slot.Set(float(index));
        Invalidate();
    }
    bool Animating() const override { return slot.Moving() || View::Animating(); }
    void Tick(float dt) override {
        View::Tick(dt);
        slot.Step(dt,0.175f,motion::InOut);
    }
    void Paint(const Painter& p) override {
        auto first=children.front()->rect;
        const float stride=children[1]->rect.left-first.left;
        const float x=rect.left+first.left+Width(first)/2+slot.value*stride;
        const float w=std::min(Width(first)/2,34.f);
        p.FillRound({x-w,rect.top,x+w,rect.bottom},6,blue());
    }
};

inline int logoId(Str id) {
    if (id==L"zhipu") id=L"zai";
    if (id.starts_with(L"moonshot")) id=L"kimi";
    if (id==L"codex") return 0;
    if (id==L"antigravity") return 1;
    constexpr const wchar_t* names[]={L"claude",L"copilot",L"kimi",L"zai",L"minimax",L"deepseek",L"openrouter",L"siliconflow",L"clinepass",L"opencodego",L"gemini",L"cursor",L"openkodo"};
    for (int i=0;i<int(std::size(names));++i)
        if (id==names[i] || id.starts_with(Str(names[i])+L"-")) return 4+i;
    return 3;
}
// SVGs are embedded, with their license in NOTICE.txt.
struct ServiceIcon {
    int service;
    ComPtr<ID2D1SvgDocument> doc;
    ComPtr<ID2D1SvgPaint> ink;
    ComPtr<ID2D1DeviceContext5> device;
    bool load(const Painter& p) {
        if (device.Get()==p.rt) return doc && ink;
        device.Reset(); doc.Reset(); ink.Reset();
        if (FAILED(p.rt->QueryInterface(IID_PPV_ARGS(&device)))) return false;
        auto resource=FindResourceW(nullptr,MAKEINTRESOURCEW(102+service),RT_RCDATA);
        if (!resource) return false;
        auto data=static_cast<BYTE*>(LockResource(LoadResource(nullptr,resource)));
        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(data,SizeofResource(nullptr,resource)));
        if (!stream || FAILED(device->CreateSvgDocument(stream.Get(),{100,100},&doc))) return false;
        ComPtr<ID2D1SvgElement> root,path;
        doc->GetRoot(&root);
        if (!root) return false;
        if (service<2) root->GetFirstChild(&path);
        else path=root;
        auto white=Rgb(0xffffff);
        if (!path || FAILED(doc->CreatePaint(D2D1_SVG_PAINT_TYPE_COLOR,&white,nullptr,&ink))) return false;
        if (service==10) path->SetAttributeValue(L"stroke",ink.Get());
        return SUCCEEDED(path->SetAttributeValue(L"fill",ink.Get()));
    }
    void draw(const Painter& p,float x,float y,float size,D2D1_COLOR_F fg) {
        if (service!=2 && service!=3 && load(p)) {
            ink->SetColor(&fg);
            auto transform=p.Save();
            p.rt->SetTransform(D2D1::Matrix3x2F::Scale(size/100,size/100)*
                               D2D1::Matrix3x2F::Translation(x-size/2,y-size/2)*transform);
            device->DrawSvgDocument(doc.Get());
            p.Restore(transform);
        } else if (service==3) {
            for (float dx:{-6.f,0.f,6.f}) p.FillEllipse(x+dx,y,1.9f,1.9f,fg);
        } else if (service<2) {
            aligned(p,service?L"A":L"C",{x-size/2,y-size/2,x+size/2,y+size/2},p.font->bodyStrong,fg,0.5f);
        } else {
            for (float dx:{-6.f,1.f}) for (float dy:{-6.f,1.f})
                p.FillRound({x+dx,y+dy,x+dx+5,y+dy+5},1.5f,fg);
        }
    }
};

// Reuse the tab's device-bound SVG for every account from the same provider.
struct OverviewTitle final : MenuTrigger<Button> {
    ServiceIcon& logo;
    Str name;
    bool active;
    OverviewTitle(ServiceIcon& icon,Str label,const Str& title,bool current,Action action)
        :MenuTrigger(L"",ButtonStyle::Subtle,std::move(action)),logo(icon),name(std::move(label)),active(current) {
        if (active && name.starts_with(L"● ")) name.erase(0,2);
        SetAccessibleName(title+(active?L" 使用中":L""));
        SetTips(title+L" · 左键查看详情，右键管理账号");
    }
    bool HandCursor() const override { return true; }
    bool AcceptsMouseButton(MouseButton b) const override {
        return b==MouseButton::Left || b==MouseButton::Right;
    }
    using MenuTrigger<Button>::OnClick;
    void OnClick(MouseButton b) override {
        if (enabled) open({this,true,b==MouseButton::Right});
    }
    float padding() const { return 2*inset+26+(active?55.f:0.f); }
    micula::Want Measure(const Room& room) const override {
        float h=room.fonts->WrappedHeight(room.fonts->bodyStrong,name,std::max(1.f,room.width-padding()));
        return {Axis::Fill(),Axis::Content(std::max(20.f,h)+6)};
    }
    void Paint(const Painter& p) override {
        if (!p.IntersectsClip(rect)) return;
        if (hoverT>0) p.FillRound(rect,5,Fade(blue(),hoverT*0.2f));
        const float x=rect.left+inset,y=rect.top+13,r=rect.right-inset;
        auto fg=p.pal->textPrimary;
        auto color=logo.service==1?Rgb(p.pal->dark?0x99BFFF:0x295FCF):fg;
        logo.draw(p,x+9,y,20,color);
        RectF text{x+26,rect.top+3,r-(active?55.f:0.f),rect.bottom-3};
        p.TextWrapped(name,text,p.font->bodyStrong,fg,false,true);
        if (active) {
            auto green=Rgb(p.pal->dark?0x91E5B0:0x156139);
            float w=std::ceil(p.font->Measure(p.font->caption,L"使用中"));
            p.FillEllipse(r-w-8,y,3,3,green);
            p.Text(L"使用中",{r-w,y-10,r+1,y+10},p.font->caption,green);
        }
    }
};

// Keep comparable periods in the same column even for weekly-only models.
struct OverviewQuota final : Widget {
    Str model,five,week;
    static constexpr float columns=152.f;
    OverviewQuota(Str title,const qb::Usage& usage,bool used):model(std::move(title)) {
        Str description=model;
        usage.eachWindow([&](qb::Period period,qb::WindowData w) {
            auto& value=period.weekly?week:five;
            value=percent(used?100-w.remaining:w.remaining);
            description+=L" "+Str(period.label)+L" "+value;
        });
        SetAccessibleName(description);
    }
    micula::Want Measure(const Room& room) const override {
        auto width=std::max(1.f,room.width-2*inset-columns);
        auto h=room.fonts->WrappedHeight(room.fonts->body,model,width);
        return {Axis::Fill(),Axis::Content(h+6)};
    }
    void Paint(const Painter& p) override {
        if (!p.IntersectsClip(rect)) return;
        float x=rect.left+inset,y=rect.top+3,r=rect.right-inset;
        p.TextWrapped(model,{x,y,r-columns,rect.bottom-3},p.font->body,p.pal->textPrimary,false,true);
        auto cell=[&](float right,const wchar_t* period,const Str& value) {
            if (value.empty()) return;
            p.Text(period,{right-64,y,right-48,y+18},p.font->caption,secondary(p));
            aligned(p,value,{right-48,y,right,y+18},p.font->body,p.pal->textPrimary);
        };
        cell(r-77,L"5h",five);
        cell(r,L"7d",week);
    }
    int AccessibleType() const override { return UIA_TextControlTypeId; }
};

struct Tile : MenuTrigger<Button> {
    ServiceIcon logo;
    int slot;
    Switcher& row;
    float pressX=0;
    bool mayDrag=false,dragged=false;
    double value=-1;
    ComPtr<IDWriteTextFormat> tileFont;
    Tile(Switcher& owner,int id,Str label,Action cb)
        : MenuTrigger(std::move(label),ButtonStyle::Subtle,std::move(cb)),logo{id},slot(id),row(owner) {}
    bool AcceptsMouseButton(MouseButton b) const override {
        return b==MouseButton::Left || (slot!=3 && b==MouseButton::Right);
    }
    void OnPress(float x,float,MouseButton button) override {
        pressX=x;
        mayDrag=slot!=3 && button==MouseButton::Left && row.reorder;
        dragged=false;
    }
    bool Dragging() const override { return mayDrag; }
    void OnDrag(float x,float y) override {
        if (!mayDrag || (!dragged && std::abs(x-pressX)<5)) return;
        dragged=true;
        int target=-1;
        for (int i=0;i<3;++i)
            if (Inside(row.children[i]->rect,x,y)) target=i;
        if (row.dragFrom==slot && row.dragTo==target) return;
        row.dragFrom=slot;
        row.dragTo=target;
        row.Invalidate();
    }
    void OnPressCanceled() override {
        mayDrag=false;
        if (row.dragFrom==slot) {
            row.dragFrom=row.dragTo=-1;
            row.Invalidate();
        }
    }
    void OnRelease() override {
        int target=row.dragTo;
        OnPressCanceled();
        if (dragged && target>=0 && target!=slot) row.reorder(slot,target);
    }
    using MenuTrigger<Button>::OnClick;
    void OnClick(MouseButton b) override {
        if (!dragged && enabled) open({this,true,b==MouseButton::Right});
    }
    micula::Want Measure(const Room&) const override { return {Axis::Fill(),Axis::Fixed(36)}; }
    void Paint(const Painter& p) override {
        const float x=(rect.left+rect.right)*0.5f,y=rect.top+10;
        float w=std::min(Width(rect)/2,34.f);
        RectF plate{x-w,rect.top,x+w,rect.bottom};
        float outside=std::clamp((std::abs(row.slot.value-slot)-0.2f)*3.2f,0.f,1.f);
        if (hoverT>0) p.FillRound(plate,6,Fade(p.pal->textPrimary,0.09f*hoverT*outside));
        if (row.dragTo==slot && row.dragFrom!=slot) {
            p.FillRound(plate,6,Fade(blue(),0.2f));
            p.StrokeRound({plate.left+1,plate.top+1,plate.right-1,plate.bottom-1},5,
                          outside>0.5f?blue():Rgb(0xFFFFFF),1.5f);
        }
        auto fg=Mix(Rgb(0xFFFFFF),secondary(p),outside);
        if (row.dragFrom==slot) fg=Fade(fg,0.5f);
        logo.draw(p,x,y,18,fg);
        if (!tileFont) tileFont.Attach(MakeFormat(p.font->dw,L"Segoe UI Variable Text",DWRITE_FONT_WEIGHT_SEMI_BOLD,9.5f));
        aligned(p,GetLabel(),{rect.left,y+6,rect.right,y+20},tileFont?tileFont.Get():p.font->caption,fg,0.5f);
        if (outside>0 && value>=0) track(p,{x-18,y+21,x+18,y+25},value,logo.service==1,outside);
    }
};

struct HeadingRow : MenuTrigger<Button> {
    Str subtitle,plan,account;
    bool choose=false,canBack=false,busy=false;
    bool refreshHit=false,backHit=false;
    ULONGLONG checkedUntil=0;
    std::function<void()> refresh,back;
    HeadingRow(Action cb,std::function<void()> reload)
        : MenuTrigger(L"",ButtonStyle::Subtle,std::move(cb)),refresh(std::move(reload)) {}
    micula::Want Measure(const Room&) const override { return {Axis::Fill(),Axis::Fixed(37)}; }
    void setRefresh(bool running,bool success) {
        if (running || !success) checkedUntil=0;
        else if (busy) checkedUntil=GetTickCount64()+1100;
        busy=running;
        Invalidate();
    }
    bool Animating() const override {
        return (busy && Animations()) || checkedUntil || Button::Animating();
    }
    void Tick(float dt) override {
        Button::Tick(dt);
        if (checkedUntil && GetTickCount64()>=checkedUntil) checkedUntil=0;
    }
    void OnPress(float x,float y) override {
        refreshHit=y>=rect.top+20;
        backHit=canBack && !refreshHit && x<rect.left+inset+19;
    }
    void OnClick() override {
        if (backHit && canBack && back) back();
        else if (refreshHit || !choose) refresh();
        else MenuTrigger::OnClick();
    }
    void OnActivate() override {
        backHit=refreshHit=false;
        if (!choose) refresh();
        else MenuTrigger::OnActivate();
    }
    bool OnKey(WPARAM key) override {
        if (key!=VK_BACK || !canBack || !back) return false;
        back();
        return true;
    }
    void Paint(const Painter& p) override {
        if (hoverT>0) p.FillRound(rect,5,Fade(p.pal->textPrimary,hoverT*0.065f));
        const float x=rect.left+inset,y=rect.top,r=rect.right-inset;
        if (canBack) p.Text(glyph::kChevronLeft,{x,y+1,x+17,y+23},p.font->iconSmall,p.pal->textPrimary);
        const float labelX=canBack?x+19:x;
        p.Text(GetLabel(),{labelX,y+1,r,y+23},p.font->subtitle,p.pal->textPrimary);
        float left=labelX+p.font->Measure(p.font->subtitle,GetLabel())+10;
        aligned(p,account,{left,y+1,r-(choose?14:0),y+23},p.font->caption,secondary(p));
        if (choose) p.Text(glyph::kChevronDown,{r-12,y+1,r,y+23},p.font->iconSmall,secondary(p));
        bool done=checkedUntil && GetTickCount64()<checkedUntil;
        auto old=p.Save();
        if (busy && Animations())
            p.rt->SetTransform(D2D1::Matrix3x2F::Rotation(float(GetTickCount64()%900)*0.4f,{x+6,y+29})*old);
        p.Text(done?glyph::kCheck:glyph::kRefresh,{x,y+20,x+16,y+38},p.font->iconSmall,
               done?Rgb(p.pal->dark?0x91E5B0:0x156139):secondary(p));
        p.Restore(old);
        p.Text(subtitle,{x+18,y+20,r-68,y+38},p.font->caption,secondary(p));
        aligned(p,plan,{x,y+20,r,y+38},p.font->caption,secondary(p));
    }
};

struct QuotaCard : ScrollView {
    using MeterKey=std::pair<std::string,bool>;
    std::vector<MeterKey> resetOverrides;
    bool highlight=false,active=false,overview=false,compact=false;
    void Paint(const Painter& p) override {
        active=false;
        if (!highlight || overview) return;
        for (auto w=surface()?surface()->hovered:nullptr;w;w=w->parent) if (w==this) { active=true; break; }
        if (active) p.FillRound(rect,5,Rgb(0x0058D0));
    }
    D2D1_COLOR_F ink(const Painter& p,bool muted=false) const {
        if (active) return Rgb(0xFFFFFF);
        return muted?menu_ui::secondary(p):p.pal->textPrimary;
    }
};
struct CardLabel : Label {
    const QuotaCard& card;
    CardLabel(const QuotaCard& c,Str text,TextRole role):Label(text,role),card(c){}
    void Paint(const Painter& p) override {
        if (!card.active) return Label::Paint(p);
        auto palette=*p.pal;
        palette.textPrimary=palette.textSecondary=Rgb(0xFFFFFF);
        auto highlighted=p;
        highlighted.pal=&palette;
        Label::Paint(highlighted);
    }
};
inline Str durationText(int64_t seconds) {
    auto m=std::max<int64_t>(1,seconds/60);
    if (m>=1440) return std::to_wstring(m/1440)+L" 天 "+std::to_wstring(m/60%24)+L" 小时";
    return (m>=60?std::to_wstring(m/60)+L" 小时 ":Str())+std::to_wstring(m%60)+L" 分钟";
}
struct Meter : Widget {
    using Key=QuotaCard::MeterKey;
    Key key;
    motion::Track fill;
    QuotaCard& card;
    Str title,amount,when,alternate,pace;
    qb::WindowData window;
    double value,marker=-1;
    bool google,used;
    int minutes,workdays;
    const qb::PaceHistory* history;
    qb::QuotaTone tone=qb::QuotaTone::Normal;
    bool clockDefault=false,inverted=false,resetPressed=false;
    float resetWidth=0;
    mutable bool stacked=false;
    void animateFrom(float start) {
        fill.Set(Animations()?start:float(value));
        fill.To(float(value));
    }
    bool Animating() const override { return fill.Moving() || Widget::Animating(); }
    void Tick(float dt) override {
        Widget::Tick(dt);
        fill.Step(dt,0.260f);
    }
    Meter(QuotaCard& c,Str label,qb::WindowData w,int duration,bool isGoogle,bool showUsed,bool clockTime,
          int days,const qb::PaceHistory* log=nullptr)
        :card(c),title(std::move(label)),window(w),value(showUsed?100-w.remaining:w.remaining),google(isGoogle),
         used(showUsed),minutes(duration),workdays(days),history(log) {
        amount=(used?L"已用 ":L"剩余 ")+percent(value);
        title+=L" "+amount;
        fill.Set(float(value));
        update(clockTime);
    }
    void bind(Key id,bool clockTime) {
        key=std::move(id);
        auto& overrides=card.resetOverrides;
        inverted=std::find(overrides.begin(),overrides.end(),key)!=overrides.end();
        if (inverted) update(clockTime);
    }
    bool overReset(float x,float y) const {
        float top=rect.top+(stacked?20:4);
        return window.reset>std::time(nullptr) && !when.empty() && y>=top-3 && y<top+20 && x>=rect.right-19-resetWidth;
    }
    bool HandCursor() const override { auto p=Cursor(); return overReset(p.x,p.y); }
    bool Focusable() const override { return window.reset>std::time(nullptr) && !when.empty(); }
    void OnPress(float x,float y) override { resetPressed=overReset(x,y); }
    void OnClick() override {
        if (resetPressed && HandCursor()) OnActivate();
        resetPressed=false;
    }
    void OnActivate() override {
        if (!Focusable()) return;
        if (inverted) std::erase(card.resetOverrides,key);
        else card.resetOverrides.push_back(key);
        inverted=!inverted;
        update(clockDefault);
        InvalidateLayout();
    }
    bool update(bool clockTime) {
        clockDefault=clockTime;
        clockTime^=inverted;
        bool hadPace=!pace.empty();
        auto old=when;
        auto now=std::time(nullptr);
        pace.clear();
        marker=-1;
        Str tooltip=L"实际剩余  "+percent(window.remaining);
        auto v=qb::pace(window,minutes,now,workdays,history);
        tone=qb::quotaTone(window.remaining,v);
        if (v) {
            marker=used?v->expectedUsed:100-v->expectedUsed;
            auto expected=100-v->expectedUsed;
            tooltip+=L"\n按进度应剩  "+percent(expected);
            double diff=window.remaining-expected;
            wchar_t points[48];
            swprintf(points,48,L"\n剩余差值  %+.1f 个百分点",diff);
            tooltip+=points;
            if (tone==qb::QuotaTone::Critical) pace=window.remaining<=0?L"额度已用尽":L"即将用尽";
            else if (tone==qb::QuotaTone::Tight) pace=L"用量紧张";
            else if (!v->deficit) pace=L"进度正常";
            else pace=L"节余 "+std::to_wstring(-v->deficit)+L" 个百分点";
            if (window.remaining<=0) tooltip+=L"\n额度已用尽";
            else if (v->runsOutIn>0) {
                pace+=L" · 预计 "+durationText(v->runsOutIn)+L"后用尽";
                auto eta=resetText(now+v->runsOutIn,true);
                tooltip+=L"\n预计用尽  "+eta.substr(0,eta.find(L" 重置"));
            } else {
                pace+=L" · 可用至重置";
                tooltip+=L"\n预计可用至重置";
            }
            if (v->risk>=0) tooltip+=L"\n提前用尽概率 "+std::to_wstring(int(std::round(v->risk*20))*5)+L"%";
        } else if (!window.remaining) pace=L"额度已用尽";
        else if (tone==qb::QuotaTone::Tight) pace=L"剩余额度较低";
        when=resetText(window.reset,clockTime);
        alternate=resetText(window.reset,!clockTime);
        if (!when.empty()) {
            tooltip+=L"\n"+(clockTime?when:alternate);
            if (window.reset>now) tooltip+=L"  ·  "+(clockTime?alternate:when)+L"\n点击重置时间切换显示";
        }
        if (!v && !pace.empty()) tooltip+=L"\n"+pace;
        SetAccessibleName(title+L" "+when+L" "+pace);
        SetTips(tooltip);
        Invalidate();
        return hadPace!=(!pace.empty()) || old!=when;
    }
    micula::Want Measure(const Room& room) const override {
        auto f=room.fonts;
        // Toggling this one time label should not move the row under the pointer.
        auto timeWidth=std::max(f->Measure(f->caption,when),f->Measure(f->caption,alternate));
        stacked=!when.empty() && f->Measure(f->bodyStrong,title)+timeWidth+8>room.width-28;
        return {Axis::Fill(),Axis::Fixed((card.compact || pace.empty()?40:58)+(stacked?16:0))};
    }
    void Paint(const Painter& p) override {
        const float x=rect.left+14,y=rect.top,r=rect.right-14,bar=y+(stacked?42:26);
        auto ink=card.ink(p),muted=card.ink(p,true);
        const float resetY=y+(stacked?20:4);
        p.Text(title,{x,y+1,r,y+23},p.font->bodyStrong,ink);
        resetWidth=p.font->Measure(p.font->caption,when);
        aligned(p,when,{x,resetY,r,resetY+18},p.font->caption,HandCursor()?ink:muted);
        RectF box{x,bar,r,bar+6};
        p.FillRound(box,3,Fade(ink,card.active?0.26f:0.11f));
        if (fill.value>0) {
            box.right=x+std::max(6.f,(r-x)*fill.value/100);
            auto color=tone==qb::QuotaTone::Critical?Rgb(0xE6595D):
                tone==qb::QuotaTone::Tight?Rgb(0xDC9134):tint(google);
            p.FillRound(box,3,card.active?ink:color);
        }
        if (marker>=0) {
            float tick=std::clamp(x+(r-x)*float(marker/100),x+2,r-2);
            auto bg=card.active?Rgb(0x0058D0):p.pal->textPrimary;
            p.Fill({tick-2,bar,tick+2,bar+6},Fade(bg,0.36f));
            p.Fill({tick-0.9f,bar,tick+0.9f,bar+6},card.active && marker<=fill.value?bg:ink);
        }
        if (!card.compact) p.Text(pace,{x,bar+10,r,bar+28},p.font->caption,muted);
    }
};
}
