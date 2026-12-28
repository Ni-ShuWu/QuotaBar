#pragma once
#include "menu_ui.h"
#include "windows_services.h"
#include <micula/custom_layout.h>
#include <micula/text_box.h>

namespace menu_ui {
using qb::AuthMethod;

struct AccountField : TextBox {
    AccountField() {
        showAccentUnderline=false;
    }
    void Paint(const Painter& p) override {
        auto pal=*p.pal;
        const auto frame=pal.dark?Rgb(0x0C0D20,.36f):Rgb(0xffffff,.76f);
        p.FillRound(rect,7,frame);
        p.StrokeRound(rect,7,focus?Rgb(pal.dark?0x85B6FF:0x2869DE):
                      Fade(pal.textPrimary,.16f+.16f*hoverT),focus?1.5f:1.f);
        pal.controlBg=pal.controlBgHover=pal.controlBgInput=pal.controlStroke=pal.controlStrokeBottom=Rgb(0,0.f);
        pal.textDisabled=Fade(pal.textPrimary,.54f);
        auto field=p;
        field.pal=&pal;
        TextBox::Paint(field);
    }
};

// Keep only bullets in the text layout, selection, IME and accessibility tree.
// Token wipes its storage on replacement, cancellation or destruction.
struct KeyField final : AccountField {
    qb::Token key;
    std::function<void(const wchar_t*)> reject;
    void reset() {
        qb::Token old;
        old.value.swap(key.value);
        SetText(L"");
    }
    bool replace(size_t start,size_t end,std::wstring_view incoming) {
        if (key.value.size()-(end-start)+incoming.size()>CRED_MAX_CREDENTIAL_BLOB_SIZE/sizeof(wchar_t)) {
            reject(L"密钥过长，无法存入 Windows 凭据管理器");
            return false;
        }
        if (std::any_of(incoming.begin(),incoming.end(),[](auto c){return c<33 || c>126;})) {
            reject(L"请输入密钥原文，不含空格、换行或 Bearer 前缀");
            return false;
        }
        qb::Token next;
        next.value.reserve(key.value.size()+incoming.size());
        next.value.append(key.value,0,start).append(incoming).append(key.value,end);
        key.value.swap(next.value);
        SetText(Str(key.value.size(),L'•'));
        caret=anchor=start+incoming.size();
        ScrollToCaret();
        if (onChange) onChange(text);
        Invalidate();
        return true;
    }
    bool AccessibleValue(Str&) const override { return false; }
    bool AccessibleSetValue(const Str& s) override { return replace(0,key.value.size(),s); }
    void OnComposition(const Str&,int) override {}
    bool OnChar(wchar_t c) override {
        if (c>=32) replace(SelLo(),SelHi(),{&c,1});
        return true;
    }
    bool OnKey(WPARAM vk) override {
        bool ctrl=GetKeyState(VK_CONTROL)<0;
        if (ctrl && (vk=='C' || vk=='X')) return true;
        if ((ctrl && vk=='V') || (vk==VK_INSERT && GetKeyState(VK_SHIFT)<0)) {
            qb::Token paste;
            paste.value=micula::ClipboardText(surface()->hwnd);
            if (!paste.value.empty()) replace(SelLo(),SelHi(),paste.value);
            return true;
        }
        if (vk==VK_BACK || vk==VK_DELETE) {
            size_t start=SelLo(),end=SelHi();
            if (start==end) {
                if (vk==VK_BACK && start) --start;
                if (vk==VK_DELETE && end<text.size()) ++end;
            }
            if (start!=end) replace(start,end,{});
            return true;
        }
        return TextBox::OnKey(vk);
    }
};

struct FormButton final : Button {
    enum Role { Method, Cancel, Submit } role;
    bool chosen=false;
    FormButton(const Str& label,Role role,std::function<void()> cb)
        :Button(label,ButtonStyle::Subtle,std::move(cb)),role(role) {}
    int AccessibleToggle() const override { return role==Method?int(chosen):-1; }
    bool HandCursor() const override { return true; }
    void Paint(const Painter& p) override {
        auto fg=p.pal->textPrimary;
        float rad=role==Method?6:8;
        if (role==Submit) {
            p.FillRound(rect,rad,Mix(Mix(blue(),Rgb(0x5693FF),hoverT),Rgb(0x2459BD),pressT));
            fg=Rgb(0xffffff);
        } else if (role==Cancel) {
            p.FillRound(rect,rad,Fade(fg,.085f+.06f*hoverT+.08f*pressT));
            p.StrokeRound(rect,rad,Fade(fg,.10f));
        } else if (chosen) fg=Rgb(0xffffff);
        else {
            p.FillRound(rect,rad,Fade(fg,.07f*hoverT+.08f*pressT));
            fg=Fade(fg,.77f+.23f*hoverT);
        }
        aligned(p,GetLabel(),rect,role==Submit || chosen?p.font->bodyStrong:p.font->body,fg,.5f);
    }
};

struct AccountForm final : View {
    qb::ServiceSetup setup;
    ServiceIcon logo{3};
    AccountField* name;
    KeyField* key;
    FormButton *local,*manual,*env,*cancel,*submit;
    std::function<void()> resize,save,back;
    bool renamed=false,detected=false,editingName=false;
    Str error;
    motion::Track slot;
    static constexpr float methodsTop=147;
    static constexpr float detailsTop=195;
    AccountForm() {
        SetLayout(new CustomLayout([this](Widget*,const Room&,const RectF& box){ arrange(box); }));
        name=Add(new AccountField());
        name->maxLength=36;
        name->SetAccessibleName(L"账号名称");
        name->SetPlaceholder(L"为这个账号取个名字");
        name->onChange=[this](const Str&){ renamed=true; message({}); };
        auto option=[this](const wchar_t* label,AuthMethod method){
            return Add(new FormButton(label,FormButton::Method,[this,method]{choose(method,true);}));
        };
        local=option(L"桌面登录",AuthMethod::Local);
        manual=option(L"密钥",AuthMethod::Key);
        env=option(L"环境变量",AuthMethod::Environment);
        key=Add(new KeyField());
        key->SetAccessibleName(L"密钥或令牌");
        key->SetPlaceholder(L"粘贴密钥或令牌");
        key->onChange=[this](const Str&){message({});};
        key->reject=[this](const wchar_t* reason){message(reason);};
        cancel=Add(new FormButton(L"取消",FormButton::Cancel,[this]{back();}));
        submit=Add(new FormButton(L"添加账号",FormButton::Submit,[this]{save();}));
    }
    void begin(qb::ServiceSetup initial) {
        editingName=false;
        manual->visible=env->visible=true;
        submit->SetLabel(L"添加账号");
        setup=std::move(initial);
        renamed=false;
        detected=setup.kimi() && setup.method==AuthMethod::Local;
        logo=ServiceIcon{logoId(setup.provider)};
        local->visible=setup.local;
        local->SetLabel(setup.kimi()?L"桌面登录":L"本机登录");
        SetAccessibleName(L"添加 "+qb::utf16(setup.spec->name)+L" 账号");
        choose(setup.method,false);
    }
    void rename(const Str& platform,const Str& label,int icon) {
        editingName=true;
        key->reset();
        error.clear();
        local->visible=manual->visible=env->visible=key->visible=false;
        submit->SetLabel(L"保存");
        logo=ServiceIcon{icon};
        SetAccessibleName(L"重命名 · "+platform);
        name->SetText(label);
        InvalidateLayout();
    }
    void message(Str reason) {
        if (error==reason) return;
        error=std::move(reason);
        InvalidateLayout();
        resize();
    }
    void choose(AuthMethod method,bool animate) {
        if (animate && setup.method==method) return;
        setup.method=method;
        local->chosen=method==AuthMethod::Local;
        manual->chosen=method==AuthMethod::Key;
        env->chosen=method==AuthMethod::Environment;
        int index=local->chosen?0:int(setup.local)+int(env->chosen);
        if (animate && Animations()) slot.To(float(index));
        else slot.Set(float(index));
        error.clear();
        if (!renamed) name->SetText(setup.suggestion());
        key->reset();
        key->visible=manual->chosen;
        InvalidateLayout();
        if (animate) resize();
    }
    bool Animating() const override { return slot.Moving() || View::Animating(); }
    void Tick(float dt) override { View::Tick(dt); slot.Step(dt,.16f,motion::InOut); }
    float footer() const { return (editingName?130:detailsTop+(manual->chosen?74:54))+(error.empty()?0:36); }
    micula::Want Measure(const Room&) const override { return {Axis::Fill(),Axis::Fixed(footer()+51)}; }
    float segmentWidth() const { return (Width(rect)-6)/(setup.local?3:2); }
    void arrange(const RectF& box) {
        const float l=box.left,t=box.top,r=box.right,y=t+footer();
        name->rect={l,t+81,r,t+115};
        float x=l+3;
        for (auto w:{local,manual,env}) if (w->visible) {
            w->rect={x,t+methodsTop+3,x+segmentWidth(),t+methodsTop+33};
            x+=segmentWidth();
        }
        key->rect={l,t+detailsTop,r,t+detailsTop+34};
        float split=l+.37f*Width(box);
        cancel->rect={l,y,split-4,y+35};
        submit->rect={split+4,y,r,y+35};
    }
    void Paint(const Painter& p) override {
        const float l=rect.left,t=rect.top,r=rect.right;
        auto fg=p.pal->textPrimary,muted=Fade(fg,.69f);
        auto line=[&](const Str& text,float y,IDWriteTextFormat* font,D2D1_COLOR_F ink,float indent=0.f) {
            p.Text(text,{l+indent,t+y,r,t+y+19},font,ink);
        };
        p.FillRound({l,t+11,l+36,t+47},10,Fade(fg,.105f));
        p.StrokeRound({l,t+11,l+36,t+47},10,Fade(fg,.13f));
        logo.draw(p,l+18,t+29,22,fg);
        line(GetAccessibleName(),10,p.font->subtitle,fg,46);
        line(L"账号名称",58,p.font->body,Fade(fg,.88f));
        if (editingName) {
            line(L"仅更改本机显示名称，留空恢复默认",28,p.font->caption,muted,46);
            if (!error.empty()) line(error,119,p.font->caption,muted);
            return;
        }
        p.Text(glyph::kLock,{l+46,t+28,l+60,t+47},p.font->iconSmall,muted);
        line(qb::utf16(setup.spec->host),28,p.font->caption,muted,60);
        line(L"授权方式",124,p.font->body,Fade(fg,.88f));
        float y=t+methodsTop;
        p.FillRound({l,y,r,y+36},8,p.pal->dark?Rgb(0x0B0D20,.34f):Rgb(0xffffff,.52f));
        p.StrokeRound({l,y,r,y+36},8,Fade(fg,.1f));
        float x=l+3+slot.value*segmentWidth();
        p.FillRound({x,y+3,x+segmentWidth(),y+33},6,blue());
        if (manual->chosen) {
            p.Text(glyph::kShield,{l,t+detailsTop+39,l+16,t+detailsTop+58},p.font->iconSmall,muted);
            line(L"密钥保存在 Windows 凭据管理器中",detailsTop+39,p.font->caption,muted,17);
        } else {
            Str title,note;
            if (env->chosen) {
                title=qb::utf16(setup.spec->env);
                note=L"从此环境变量读取，修改后请重启 QuotaBar";
            } else if (!setup.kimi()) {
                title=L"使用 Claude Code 当前登录";
                note=L"只读本机登录文件，由 Claude Code 续期";
            } else {
                title=detected?L"已找到 Kimi Code Desktop 登录信息":L"使用 Kimi Code Desktop 当前账号";
                note=L"随桌面端切换账号和续期，无需填写密钥";
            }
            if (local->chosen && detected) {
                auto ok=Rgb(p.pal->dark?0x7CE4AB:0x146D43);
                p.FillEllipse(l+7,t+detailsTop+10,7,7,Fade(ok,.18f));
                p.Text(glyph::kCheck,{l+2,t+detailsTop+1,l+16,t+detailsTop+20},p.font->iconSmall,ok);
                line(title,detailsTop,p.font->body,fg,21);
            } else line(title,detailsTop,p.font->body,fg);
            line(note,detailsTop+19,p.font->caption,muted);
        }
        if (!error.empty())
            p.TextWrapped(error,{l,t+footer()-40,r,t+footer()-4},p.font->caption,
                          Rgb(p.pal->dark?0xFFACA6:0xA32128));
    }
};
}
