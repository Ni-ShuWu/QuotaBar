#include <micula/micula.h>
#include "viewer.h"
#include "popup_menu.h"
#include "tray_meter.h"
#include <commctrl.h>
#include <map>
#include <thread>
#include <cwchar>

using namespace micula;
using namespace menu_ui;
namespace {
constexpr UINT trayMessage=WM_APP+417;
constexpr UINT_PTR tick=0x5142;
constexpr int panelWidth=menu_ui::menuWidth;
using qb::Str;

Str summary(const qb::Usage& usage,bool used) {
    Str text;
    usage.eachWindow([&](qb::Period period,qb::WindowData w) {
        if (!text.empty()) text+=L"     ";
        text+=period.shortName+Str(L"  ")+percent(used?100-w.remaining:w.remaining);
    });
    return text;
}
// Micula overlays its scrollbar. Reserve its strip only on a long list.
struct AccountColumn : StackLayout {
    float gutter=0;
    Want Measure(const Room& room) const override {
        auto inner=room;
        inner.width-=gutter;
        return StackLayout::Measure(inner);
    }
    void Arrange(const Room& room,const D2D1_RECT_F& box) override {
        auto inner=box;
        inner.right-=gutter;
        StackLayout::Arrange(room,inner);
    }
};
Str wide(const std::string& s) {
    wchar_t text[180]{};
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.c_str(),-1,text,180);
    return text;
}
struct Account {
    qb::Profile profile;
    qb::Groups groups;
    qb::Report pending;
    std::atomic<bool> cancel{false};
    uint64_t viewerId=0;
    bool viewerActive=false;
    int64_t captured=0,staleAt=0;
    ULONGLONG observedWrite=0,checkAfter=0;
    const wchar_t* fallback=nullptr;
    std::thread worker;
    std::atomic<bool> done{false};
    ULONGLONG next=0;
    Str state=L"等待查询";
    ULONGLONG updated=0;
    Str subtitle() const {
        if (profile.viewer() && !captured) return L"Context Viewer  ·  未知时间";
        if (!updated || worker.joinable() || !usage() || usage()->error) return state;
        if (captured) {
            std::time_t observed=captured;
            tm local{};
            wchar_t stamp[32]{};
            if (!localtime_s(&local,&observed)) wcsftime(stamp,32,L"%m/%d %H:%M",&local);
            if (profile.viewer()) return Str(std::time(nullptr)>staleAt?L"已过期  ·  ":L"插件快照  ·  ")+stamp;
            return Str(L"快照  ·  ")+stamp;
        }
        auto minutes=(GetTickCount64()-updated)/60000;
        return minutes?std::to_wstring(minutes)+L" 分钟前更新":Str(L"刚刚更新");
    }
    ~Account() { cancel=true; if (worker.joinable()) worker.join(); }
    const qb::Usage* usage() const { return groups.empty()?nullptr:&groups.front().usage; }
    bool snapshotChanged(ULONGLONG now) {
        if (!profile.google() || profile.source==qb::Source::Cli || now<checkAfter || worker.joinable()) return false;
        if (profile.source==qb::Source::Auto && usage() && !usage()->error && !captured) return false;
        checkAfter=now+2000;
        return observedWrite!=qb::writeTime(qb::snapshotPath(qb::snapshotKey(profile)));
    }
    void start(bool demo,int index,bool login=false,bool passive=false) {
        if (worker.joinable()) return;
        state=L"正在刷新…";
        done=false;
        pending={};
        if (!demo && profile.google() && profile.source!=qb::Source::Cli)
            observedWrite=qb::writeTime(qb::snapshotPath(qb::snapshotKey(profile)));
        worker=std::thread([this,demo,index,login,passive] {
            try {
                if (demo) {
                    auto t=std::time(nullptr);
                    pending.groups={{profile.google()?"Gemini Models":"",{{72.0-index*17,t+7260},{48.0+index*8,t+298800}}}};
                    if (index==0) pending.groups.front().usage={{},{97,t+596700},nullptr,L"Pro"};
                    if (index==1) pending.groups.front().usage.plan=L"Plus";
                    if (profile.google()) pending.groups.push_back({"Claude & GPT",{{25.0+index*10,t+600},{80,t+240000}}});
                } else if (login) {
                    auto error=qb::openAgy(profile,true);
                    pending.groups=qb::failure(error?error:L"请在官方 CLI 完成登录，然后刷新");
                } else if (profile.google()) {
                    auto p=profile;
                    if (passive) p.source=qb::Source::StatusLine;
                    pending=qb::fetchAgy(p,&cancel);
                    if (passive && profile.source==qb::Source::Auto)
                        pending.fallback=fallback?fallback:(usage()?usage()->error:nullptr);
                }
                else pending.groups={{"",qb::fetch(profile.home)}};
            } catch (...) { pending.groups=qb::failure(L"查询失败，请稍后重试"); }
            done=true;
        });
    }
    void apply() {
        worker.join();
        done=false;
        groups=std::move(pending.groups);
        captured=pending.captured;
        fallback=pending.fallback;
        received();
    }
    void received() {
        updated=GetTickCount64();
        if (!captured || !next || updated>=next) next=updated+300000;
        SYSTEMTIME now;
        GetLocalTime(&now);
        wchar_t buf[48];
        swprintf(buf,48,L"%02d:%02d  ·  %ls",now.wHour,now.wMinute,
                 groups.front().usage.error?L"未获取额度":L"已更新");
        state=buf;
    }
};
struct Panel final : Window {
    int service=0; // Codex, Antigravity, all accounts
    Account* selected[2]{};
    Account* renderedAccount=nullptr;
    Switcher* switcher=nullptr;
    Tile* tabs[3]{};
    HeadingRow* heading=nullptr;
    FlyMenu choices,trayChoices{true};
    Button *settingsButton=nullptr,*addButton=nullptr;
    Button* quickAgy=nullptr;
    Button* dashboard=nullptr;
    Button* statusPage=nullptr;
    std::vector<menu_ui::Meter*> meters;
    bool used=false,clockTime=false,systemTheme=false;
    HICON original=nullptr,dynamicIcon=nullptr;
    bool demo=false, quitting=false, tray=false, menuOpen=false;
    ULONGLONG ignoreClickUntil=0;
    POINT anchor{};
    RECT targetBox{};
    PointF slide{};
    motion::Track reveal, panelHeight, page{1};
    bool closing=false;
    UINT taskbar=RegisterWindowMessageW(L"TaskbarCreated");
    NOTIFYICONDATAW icon{};
    ScrollView* list=nullptr;
    AccountColumn* column=nullptr;
    std::vector<std::unique_ptr<Account>> accounts;
    qb::ViewerReader viewer;
    bool viewerEnabled=true,hideClaude=false;
    Str viewerMessage;
    ULONGLONG clearMessageAt=0;
    ULONGLONG redraw=0;
    const wchar_t* ClassName() const override { return L"QuotaBar.Panel"; }
    const wchar_t* Title() const override { return L"QuotaBar"; }
    // Micula normally reserves and paints its own draggable caption.
    D2D1_RECT_F RootBox() const override { return Surface::RootBox(); }
    float PopupTopInset() const override { return 0; }
    void PaintFurniture(const Painter&) override {}
    static LRESULT CALLBACK popupProc(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR) {
        if (m==WM_NCHITTEST) return HTCLIENT;
        if (m==WM_NCDESTROY) RemoveWindowSubclass(h,popupProc,id);
        return DefSubclassProc(h,m,w,l);
    }
    Account* current() const {
        if (service<2) return selected[service];
        return selected[0]?selected[0]:selected[1];
    }
    void append(qb::Profile profile) {
        auto& a=accounts.emplace_back(std::make_unique<Account>());
        a->profile=std::move(profile);
        auto& pick=selected[a->profile.google()];
        if (!pick) pick=a.get();
    }
    void select(int index) {
        if (Animations() && IsWindowVisible(hwnd) && (index!=service || current()!=renderedAccount)) {
            page.Set(0.25f);
            page.To(1);
            list->opacity=heading->opacity=page.value;
        }
        service=index;
        list->ScrollTo(0,false);
        updateTray();
    }
    void openLink(const wchar_t* url) {
        if (demo) return warn(L"离线演示不会打开网站。正常启动 QuotaBar 即可使用此功能。");
        if (tray) ShowWindow(hwnd,SW_HIDE);
        if (INT_PTR(ShellExecuteW(hwnd,L"open",url,nullptr,nullptr,SW_SHOWNORMAL))<=32)
            warn(L"无法打开默认浏览器");
    }
    void build() {
        showCommand=SW_HIDE;
        onInput=[this](UINT m,WPARAM w,LPARAM l) {
            if (m==WM_SETTINGCHANGE && w==SPI_SETWORKAREA && IsWindowVisible(hwnd) && !closing) position();
            if (!choices.Shown()) return false;
            if (m==WM_DPICHANGED || m==WM_DISPLAYCHANGE || m==WM_CLOSE) choices.Close();
            if (choices.TakeInput(m,w,l)) return true;
            return m==WM_KEYDOWN && (w==VK_LEFT || w==VK_RIGHT || w==VK_F5);
        };
        backdrop=kDwmBackdropAcrylic;
        SetCaptionButtons({});
        content=std::make_unique<Glass>();
        content->host=this;
        auto stack=new StackLayout();
        stack->padX=menu_ui::edge;
        stack->padY=4;
        stack->gaps=false;
        SetLayout(stack);
        switcher=Add(new Switcher());
        auto layout=new RowLayout();
        layout->spec.rowGap=1;
        switcher->SetLayout(layout);
        const wchar_t* names[]={L"Codex",L"Antigravity",L"总览"};
        for (int i=0;i<3;i++)
            tabs[i]=switcher->Add(new Tile(*switcher,i,names[i],[this,i]{ select(i); }));
        Add(new menu_ui::Divider());
        heading=Add(new HeadingRow([this]{ menu(Mode::Switch); },[this]{ refresh(); }));
        Add(new menu_ui::Divider());
        list=Add(new ScrollView());
        column=new AccountColumn();
        column->padX=0;
        column->padY=7;
        column->gaps=false;
        list->content->SetLayout(column);
        Add(new menu_ui::Divider());
        quickAgy=Add(new menu_ui::Item(L"使用当前 Antigravity 登录…",Symbol::Key,[this]{ menu(Mode::CurrentAgy); }));
        addButton=Add(new menu_ui::Item(L"添加账号…",Symbol::Key,[this]{ menu(Mode::Add); }));
        dashboard=Add(new menu_ui::Item(L"用量仪表盘",Symbol::Chart,[this]{
            openLink(L"https://chatgpt.com/settings/usage?tab=overview");
        }));
        statusPage=Add(new menu_ui::Item(L"服务状态",Symbol::Pulse,[this]{
            openLink(service==0?L"https://status.openai.com/":
                L"https://www.google.com/appsstatus/dashboard/products/npdyhgECDJ6tB66MxXyo/history");
        }));
        Add(new menu_ui::Divider());
        settingsButton=Add(new menu_ui::Item(L"设置…",Symbol::None,[this]{ menu(Mode::Settings); }));
        Add(new menu_ui::Item(L"关于 QuotaBar",Symbol::None,[this]{ menu(Mode::About); }));
        Add(new menu_ui::Item(L"退出",Symbol::None,[this]{ quit(); }));
        if (demo) {
            append({L"Personal",L""}); append({L"Work",L""});
            append({L"Personal",L"demo"}); append({L"Work",L"demo"});
        } else {
            for (auto& p:qb::loadProfiles()) append(p);
            DWORD flags=0,bytes=sizeof flags;
            RegGetValueW(HKEY_CURRENT_USER,qb::reg,L"Display",RRF_RT_REG_DWORD,nullptr,&flags,&bytes);
            used=flags&1;
            clockTime=flags&2;
            systemTheme=flags&4;
            viewerEnabled=!(flags&8);
            hideClaude=flags&16;
            wchar_t saved[4096]{};
            bytes=sizeof saved;
            if (!RegGetValueW(HKEY_CURRENT_USER,qb::reg,L"ViewerBridge",RRF_RT_REG_SZ,nullptr,saved,&bytes)) {
                auto found=qb::viewerBridge();
                if (found.ready() && found.node+L"|"+found.module==saved) viewer.bridge=std::move(found);
            }
        }
        Theme(systemTheme?ThemeMode::Auto:ThemeMode::Light);
        configureFonts();
        if (!selected[0] && selected[1]) service=1;
    }
    void updateSubtitle() {
        auto a=current();
        Str text=service==2?std::to_wstring(accounts.size())+L" 个账号  ·  点击刷新":
            a?a->subtitle():Str(L"尚未添加账号");
        if (demo) text+=L"  ·  离线演示";
        heading->subtitle=std::move(text);
        heading->SetAccessibleName(heading->GetLabel()+L" "+heading->account+L" "+heading->subtitle+L" "+heading->plan);
        heading->Invalidate();
    }
    void render() {
        const bool animate=hwnd && IsWindowVisible(hwnd) && !closing && Animations();
        // Query completion rebuilds the list, sometimes several times in one
        // refresh. Carry an interrupted fill only within the same account.
        std::map<menu_ui::Meter::Key,motion::Track> previous;
        if (animate && renderedAccount==current())
            for (auto m:meters) previous.emplace(m->key,m->fill);
        renderedAccount=service==2?nullptr:current();
        meters.clear();
        auto body=list->content;
        while (!body->children.empty()) body->Remove(body->children.back().get());
        auto line=[&](Str text,TextRole role=TextRole::Body) {
            auto slot=list->Add(new View());
            auto pad=new StackLayout();
            pad->padX=inset;
            pad->padY=4;
            slot->SetLayout(pad);
            auto label=slot->Add(new Label(text,role));
            label->wrap=true;
            label->secondary=role==TextRole::Caption;
        };
        switcher->select(service,animate);
        for (int i=0;i<3;i++) {
            auto tab=tabs[i];
            tab->value=-1;
            if (i<2 && selected[i] && selected[i]->usage()) {
                auto u=qb::visibleUsage(selected[i]->groups,i==1 && hideClaude).value_or(qb::Usage{});
                auto n=u.five.remaining>=0?u.five.remaining:u.week.remaining;
                if (n>=0) tab->value=used?100-n:n;
            }
            tab->Invalidate();
        }
        bool overview=service==2;
        addButton->SetLabel(addLabel());
        quickAgy->visible=service==1 && !selected[1] && !demo;
        dashboard->visible=service==0;
        statusPage->visible=!overview;
        auto a=current();
        auto count=std::count_if(accounts.begin(),accounts.end(),[&](auto& p){return int(p->profile.google())==service;});
        heading->choose=!overview && count>1;
        heading->SetLabel(overview?Str(L"账号总览"):tabs[service]->GetLabel());
        heading->account=(!overview && a && (a->profile.google() || !a->profile.home.empty() || count>1))?a->profile.name():L"";
        heading->plan=overview?(used?L"已用额度":L"剩余额度"):a && a->usage()?a->usage()->plan:L"";
        updateSubtitle();
        heading->SetTips(heading->choose?L"点击账号名切换，点击更新时间刷新":L"点击刷新  ·  F5");
        if (!a) line(service==1?L"通过官方 CLI 读取本机登录，或添加独立账号。":L"点击下方「添加账号」开始监控额度。",TextRole::Caption);
        if (!viewerMessage.empty()) line(viewerMessage,TextRole::Caption);
        bool first=true;
        for (auto& account:accounts) {
            if (!overview && account.get()!=a) continue;
            if (overview) {
                if (!first) list->Add(new menu_ui::Divider());
                auto& profile=account->profile;
                list->Add(new OverviewTitle(tabs[profile.google()]->logo,profile.name(),profile.title(),account->viewerActive));
                first=false;
            }
            if (account->profile.viewer() && !overview && account->captured && std::time(nullptr)>account->staleAt)
                line(L"Context Viewer 的缓存已过期，请刷新后核对。",TextRole::Caption);
            if (overview && account->captured) line(account->subtitle(),TextRole::Caption);
            if (account->fallback && account->captured) line(Str(account->fallback)+L"，显示上次快照。",TextRole::Caption);
            bool shown=false;
            for (auto& g:account->groups) {
                if (!qb::visibleGroup(g,hideClaude && account->profile.google())) continue;
                shown=true;
                if (g.usage.error) { line(g.usage.error,TextRole::Caption); continue; }
                if (overview) {
                    if (g.name.empty()) line(summary(g.usage,used));
                    else list->Add(new OverviewQuota(wide(g.name),g.usage,used));
                } else if (!g.name.empty()) line(wide(g.name),TextRole::Strong);
                if (g.weeklyBlocked) line(L"本周额度已用尽，5 小时额度暂停使用。",TextRole::Caption);
                for (auto& d:g.details) {
                    wchar_t amount[64];
                    swprintf(amount,64,L"%.10g",d.value);
                    auto value=d.amount?Str(L"剩余 ")+amount:percent(used?100-d.value:d.value);
                    line(wide(d.label)+L"   ·   "+value+L"  "+resetText(d.reset,clockTime));
                }
                if (overview) continue;
                g.usage.eachWindow([&](qb::Period period,qb::WindowData w) {
                    auto m=list->Add(new menu_ui::Meter(period.label,w,period.weekly,a->profile.google(),used,clockTime));
                    m->key={g.name,period.weekly};
                    auto old=previous.find(m->key);
                    if (old!=previous.end()) {
                        m->fill=old->second;
                        m->fill.To(float(m->value));
                    } else if (animate) m->animateFrom(0);
                    meters.push_back(m);
                });
            }
            if (account->groups.empty()) line(account->state,TextRole::Caption);
            else if (!shown) line(L"Claude 额度已隐藏，可在设置中恢复。",TextRole::Caption);
        }
        list->InvalidateLayout();
    }
    void save() {
        std::vector<qb::Profile> profiles;
        for (auto& a:accounts) profiles.push_back(a->profile);
        if (!qb::saveProfiles(profiles)) warn(L"未能保存账号路径，重启后将恢复原配置");
        updateTray();
    }
    void warn(const wchar_t* msg) { MessageBoxW(hwnd,msg,L"QuotaBar",MB_ICONINFORMATION); }
    void manage(bool remove,int choice) {
        if (demo || !choice || (remove && size_t(choice)>accounts.size())) return;
        if (remove) {
            auto it=accounts.begin()+choice-1;
            if ((*it)->profile.viewer()) return warn(L"插件账号由 Context Viewer 管理，可在设置中隐藏整个账号池。");
            auto question=L"从列表移除 "+(*it)->profile.title()+L"？\n"+(*it)->profile.home+L"\n登录文件将保留。";
            if ((*it)->profile.google()) question+=L"\n如已启用 statusLine，请先在设置中移除回调。";
            if (MessageBoxW(hwnd,question.c_str(),L"QuotaBar",MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
            if ((*it)->worker.joinable()) return warn(L"该账号正在查询，请稍后移除");
            const bool id=(*it)->profile.google();
            if (renderedAccount==it->get()) renderedAccount=nullptr;
            if (selected[id]==it->get()) selected[id]=nullptr;
            accounts.erase(it);
            for (auto& item:accounts)
                if (!selected[id] && item->profile.google()==id) selected[id]=item.get();
            if (service==int(id) && !selected[id] && selected[1-id]) service=1-id;
            save();
            return;
        }
        qb::Profile p;
        bool google=choice==2 || choice==4 || choice==5;
        bool login=choice==2;
        if (choice==1 || choice==5) {
            p.home=qb::pick(hwnd,true,choice==1?L"选择包含 auth.json 的 Codex 目录":L"选择已有登录的独立 HOME（含 .gemini）");
            if (p.home.empty()) return;
            if (!qb::local(p.home)) return warn(L"请选择本机固定磁盘上的目录");
            if (choice==1 && !qb::fileExists(p.home+L"\\auth.json")) return warn(L"该目录没有 auth.json");
            if (choice==5 && !_wcsicmp(p.home.c_str(),qb::env(L"USERPROFILE").c_str()))
                return warn(L"这是当前用户目录，请选择「使用当前登录」。");
            if (choice==5 && !qb::agyLogin(p.home)) return warn(L"没有找到独立登录，请选择包含 .gemini 的 HOME 目录。");
        }
        for (auto& a:accounts) {
            auto& other=a->profile;
            if (other.viewer() || other.google()!=google || login) continue;
            auto resolve=[google](Str s) {
                if (google) return s.empty()?qb::env(L"USERPROFILE"):s;
                if (s.empty()) s=qb::env(L"CODEX_HOME");
                if (s.empty()) s=qb::env(L"USERPROFILE")+L"\\.codex";
                return s;
            };
            if (!_wcsicmp(resolve(p.home).c_str(),resolve(other.home).c_str()))
                return warn(L"这个账号目录已经添加");
        }
        if (google) {
            for (auto& a:accounts) if (qb::agyExe(a->profile.exe)) { p.exe=a->profile.exe; break; }
            if (p.exe.empty()) p.exe=qb::findAgy();
            if (p.exe.empty()) {
                int action=MessageBoxW(hwnd,L"查询额度还需要官方 agy.exe。\n\n是  ·  打开官方 CLI 安装说明\n否  ·  手动选择已安装的 agy.exe",
                    L"未找到 Antigravity CLI",MB_YESNOCANCEL|MB_ICONINFORMATION);
                if (action==IDYES) return openLink(L"https://antigravity.google/docs/getting-started/?tab=cli");
                if (action!=IDNO) return;
                p.exe=qb::pick(hwnd,false,L"选择你信任的官方 agy.exe");
            }
            if (p.exe.empty()) return;
            if (!qb::agyExe(p.exe)) return warn(L"请选择本机的 agy.exe");
            Str note=login?L"将在以下位置创建独立目录并启动 agy login。":
                choice==4?L"将通过 agy usage --json 查询当前 CLI 登录，跟随 CLI 切换账号。":
                          L"将通过 agy usage --json 查询此独立账号。";
            if (login || choice==5) note+=L"\n"+(login?qb::agyRoot()+L"\\Profiles":p.home);
            note+=L"\n请确认程序来源可信。\n"+p.exe;
            if (MessageBoxW(hwnd,note.c_str(),L"Antigravity",MB_OKCANCEL)!=IDOK) return;
            if (login) {
                p.home=qb::newHome();
                if (p.home.empty() || !qb::local(p.home)) return warn(L"无法在 APPDATA 下创建本地独立账号目录。");
            }
        }
        for (auto& a:accounts)
            if (!_wcsicmp(p.title().c_str(),a->profile.title().c_str()))
                return warn(L"存在同名账号，请使用不同的目录名");
        append(p);
        service=p.google();
        selected[service]=accounts.back().get();
        list->ScrollTo(0,false);
        accounts.back()->start(false,int(accounts.size()-1),login);
        save();
    }
    void updateTray() {
        render();
        Str tip=demo?L"QuotaBar · 离线演示":used?L"QuotaBar · 已用":L"QuotaBar · 剩余";
        auto active=current();
        qb::Usage activeUsage;
        auto describe=[&](Account* a) {
            if (!a || !a->usage()) return;
            tip+=L"\n"+a->profile.title()+L"  ";
            auto visible=qb::visibleUsage(a->groups,hideClaude && a->profile.google());
            if (!visible) { tip+=L"Claude 额度已隐藏"; return; }
            if (a==active) activeUsage=*visible;
            if (visible->error) tip+=L"查询失败";
            else {
                if (a->captured) tip+=a->profile.viewer() && std::time(nullptr)>a->staleAt?L"已过期 ":L"快照 ";
                auto text=summary(*visible,used);
                tip+=text.empty()?L"查看明细":text;
            }
        };
        describe(active);
        for (auto& a:accounts) if (a.get()!=active) describe(a.get());
        HICON previous=dynamicIcon;
        dynamicIcon=qb::trayMeter(activeUsage,used);
        icon.hIcon=dynamicIcon?dynamicIcon:original;
        wcsncpy_s(icon.szTip,tip.c_str(),_TRUNCATE);
        tray=(tray && Shell_NotifyIconW(NIM_MODIFY,&icon)) || Shell_NotifyIconW(NIM_ADD,&icon);
        if (previous) DestroyIcon(previous);
        if (!tray && !IsWindowVisible(hwnd)) show();
        else if (IsWindowVisible(hwnd) && !closing) position();
    }
    void syncViewer(qb::Pool pool) {
        uint64_t keep=0;
        if (selected[1] && selected[1]->profile.viewer()) {
            if (!selected[1]->viewerActive) keep=selected[1]->viewerId;
            selected[1]=nullptr;
        }
        uint64_t renderedId=0;
        if (renderedAccount && renderedAccount->profile.viewer()) {
            renderedId=renderedAccount->viewerId;
            renderedAccount=nullptr;
        }
        std::erase_if(accounts,[](auto& a){return a->profile.viewer();});
        int index=0;
        for (auto& entry:pool) {
            qb::Profile p;
            p.viewerLabel=(entry.active?Str(L"● "):Str())+wide(entry.label);
            if (p.viewerLabel.empty()) p.viewerLabel=L"Viewer "+std::to_wstring(index+1);
            ++index;
            append(std::move(p));
            auto a=accounts.back().get();
            a->viewerId=entry.id;
            a->viewerActive=entry.active;
            a->captured=entry.captured;
            a->staleAt=entry.staleAt;
            a->groups=std::move(entry.groups);
            a->received();
            if (renderedId && renderedId==entry.id) renderedAccount=a;
            if (keep && keep==entry.id) selected[1]=a;
        }
        if (!selected[1]) for (auto& a:accounts) if (a->profile.google()) { selected[1]=a.get(); break; }
        if (!selected[0] && service==0 && selected[1]) service=1;
    }
    bool pollViewer(ULONGLONG now) {
        if (demo || !viewerEnabled || menuOpen) return false;
        bool changed=false;
        if (viewer.done) {
            viewer.worker.join();
            viewer.done=false;
            viewer.requesting=false;
            if (viewer.pending) syncViewer(std::move(*viewer.pending));
            else {
                viewer.stamp={};
                viewerMessage=L"插件账号池暂时不可读，保留上次快照。";
            }
            if (viewer.result && viewer.pending) viewerMessage=viewer.result;
            clearMessageAt=now+15000;
            changed=true;
        }
        if (!viewerMessage.empty() && !viewer.requesting && now>=clearMessageAt) {
            viewerMessage.clear();
            changed=true;
        }
        viewer.start();
        return changed;
    }
    void refresh(bool manual=true) {
        if (!demo && viewerEnabled) {
            if (manual && viewer.bridge.ready() && viewer.stamp.primary && GetTickCount64()<viewer.allowedAt) {
                viewerMessage=L"主动刷新间隔为 60 秒，本次仅读取缓存。";
                clearMessageAt=GetTickCount64()+5000;
            }
            viewer.start(manual,true);
            if (viewer.requesting) viewerMessage=L"正在通过 Context Viewer 刷新账号池…";
        }
        int i=0;
        for (auto& a:accounts) if (!a->profile.viewer()) a->start(demo,i++);
        render();
        if (IsWindowVisible(hwnd)) position();
    }
    void start(HICON image) {
        SetWindowLongPtrW(hwnd,GWL_STYLE,WS_POPUP|WS_CLIPCHILDREN);
        SetWindowLongPtrW(hwnd,GWL_EXSTYLE,
            (GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&~WS_EX_APPWINDOW)|WS_EX_TOOLWINDOW);
        SetWindowSubclass(hwnd,popupProc,1,0);
        SetWindowPos(hwnd,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        const DWORD round=2; // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd,33,&round,sizeof round);
        icon.cbSize=sizeof icon;
        icon.hWnd=hwnd;
        icon.uID=1;
        icon.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
        original=image;
        icon.uCallbackMessage=trayMessage;
        updateTray();
        SetTimer(hwnd,tick,300,nullptr);
        refresh(false);
    }
    bool trayRect(RECT& r) const {
        NOTIFYICONIDENTIFIER id{sizeof id,hwnd,icon.uID};
        return SUCCEEDED(Shell_NotifyIconGetRect(&id,&r)) && !IsRectEmpty(&r);
    }
    void position(bool reveal=false) {
        MONITORINFO mi{sizeof mi};
        if (!GetMonitorInfoW(MonitorFromPoint(anchor,MONITOR_DEFAULTTONEAREST),&mi)) return;
        const auto& work=mi.rcWork;
        const UINT scale=dpiapi::ForPoint(anchor);
        auto px=[scale](int dip){ return MulDiv(dip,scale,96); };
        const int gap=px(10);
        const bool top=anchor.y<work.top;
        const bool side=!top && anchor.y<work.bottom && (anchor.x<work.left || anchor.x>=work.right);
        const int width=std::min<int>(px(panelWidth),work.right-work.left-2*gap);
        // Measure the complete column once, then let it scroll within the cap.
        Room room{&fonts,&content->layout->spec,width*96.f/scale,0};
        column->gutter=0;
        list->shrink=true;
        float requested=content->Measure(room).h.size;
        list->shrink=false;
        const int natural=int(std::ceil(requested*scale/96.f));
        const int height=std::min<int>({px(710),natural,int(work.bottom-work.top)-(side?2:1)*gap});
        if (height<natural) column->gutter=ScrollBar::kSize+2;
        // Only the edges away from the taskbar need a desktop margin.
        int x=work.right-width-gap, y=top?work.top:work.bottom-height;
        if (side) {
            bool left=anchor.x<work.left;
            x=left?work.left:work.right-width;
            y=std::clamp<int>(anchor.y-height/2,work.top+gap,work.bottom-height-gap);
            slide={left?-10.f:10.f,0};
        } else {
            if (top || anchor.y>=work.bottom)
                x=std::clamp<int>(anchor.x-width/2,work.left+gap,x);
            slide={0,top?-10.f:10.f};
        }
        targetBox={x,y,x+width,y+height};
        if (Animations() && IsWindowVisible(hwnd) && !closing)
            panelHeight.To(float(height));
        else panelHeight.Set(float(height));
        placePanel(reveal);
    }
    // Animate the contents in DIPs. The HWND stays inside the work area even
    // mid-reveal, and changes in height grow away from a bottom taskbar.
    void placePanel(bool opening=false) {
        const float distance=1-reveal.value;
        const int height=int(std::round(panelHeight.value));
        const int x=targetBox.left;
        const int y=slide.y>0?targetBox.bottom-height:targetBox.top;
        static_cast<Glass*>(content.get())->slideOffset={slide.x*distance,slide.y*distance};
        content->opacity=0.32f+0.68f*reveal.value;
        RECT now{};
        GetWindowRect(hwnd,&now);
        const int width=targetBox.right-targetBox.left;
        UINT flags=opening?SWP_SHOWWINDOW:SWP_NOACTIVATE|SWP_NOZORDER;
        if (width==now.right-now.left && height==now.bottom-now.top) flags|=SWP_NOSIZE;
        if (x==now.left && y==now.top) flags|=SWP_NOMOVE;
        if (opening || !(flags&SWP_NOSIZE) || !(flags&SWP_NOMOVE))
            SetWindowPos(hwnd,HWND_TOPMOST,x,y,width,height,flags);
    }
    bool Animating() const override {
        return reveal.Moving() || panelHeight.Moving() || page.Moving() || Window::Animating();
    }
    void OnTick(float dt) override {
        if (page.Moving()) {
            page.Step(dt,0.145f);
            list->opacity=heading->opacity=page.value;
        }
        if (reveal.Moving() || panelHeight.Moving()) {
            reveal.Step(dt,closing?0.095f:0.165f,closing?motion::InOut:motion::Decel);
            panelHeight.Step(dt,0.185f,motion::InOut);
            if (closing && !reveal.Moving()) {
                hideNow();
                return;
            }
            placePanel();
        }
    }
    void hideNow() {
        closing=true;
        ShowWindow(hwnd,SW_HIDE);
        reveal.Set(0);
        closing=false;
    }
    void dismiss() {
        if (closing || !IsWindowVisible(hwnd)) return;
        if (!Animations() || !Visible() || reveal.value<=0) return hideNow();
        closing=true;
        reveal.To(0);
        Invalidate();
    }
    void show() {
        bool wasVisible=IsWindowVisible(hwnd);
        closing=false;
        if (!wasVisible) {
            reveal.Set(0);
            page.Set(1);
            list->opacity=heading->opacity=1;
            switcher->select(service,false);
            for (auto m:meters) m->animateFrom(0);
        }
        if (Animations()) reveal.To(1);
        else reveal.Set(1);
        RECT r{};
        if (trayRect(r)) anchor={(r.left+r.right)/2,(r.top+r.bottom)/2};
        else GetCursorPos(&anchor);
        updateSubtitle();
        for (auto m:meters) m->update(clockTime);
        position(true);
        SetForegroundWindow(hwnd);
        Invalidate();
    }
    void agyMenu(Menu& popup) {
        if (demo) return;
        if (viewer.stamp.primary || qb::viewerPaths().primary || viewer.bridge.ready() || !viewerEnabled) {
            popup.Sub(L"Context Viewer",[this](Menu& m){
                m.Check(L"显示本地账号池",viewerEnabled,[this](bool){command(20);});
                m.Check(L"允许手动刷新时主动请求额度",viewer.bridge.ready(),
                        [this](bool){command(21);}).enabled=viewerEnabled;
                m.Separator();
                m.Item(L"仅重新读取本地快照",glyph::kRefresh,L"",[this]{command(22);},viewerEnabled);
            }).shortcut=L"Antigravity";
        }
        if (!selected[1] || selected[1]->profile.viewer()) return;
        popup.Sub(shortName(selected[1]->profile.name(),142),[this](Menu& m){
            auto source=[this,&m](int id,qb::Source option,const wchar_t* title) {
                m.Check(title,selected[1]->profile.source==option,[this,id](bool){command(id);});
            };
            source(10,qb::Source::Auto,L"自动  ·  CLI 优先，失败时用快照");
            source(11,qb::Source::Cli,L"仅查询 CLI");
            source(12,qb::Source::StatusLine,L"仅读取 statusLine 快照");
            m.Separator();
            m.Item(L"启用 statusLine 回调…",{},L"",[this]{command(13);});
            m.Item(L"移除 statusLine 回调…",{},L"",[this]{command(14);});
            m.Separator();
            m.Item(L"打开此账号的 agy",{},L"",[this]{command(15);});
            m.Item(L"登录此账号…",{},L"",[this]{command(16);});
        }).shortcut=L"Antigravity";
    }
    void viewerPermission() {
        if (viewer.worker.joinable()) return warn(L"账号池正在更新，请稍后再试。");
        qb::ViewerBridge chosen;
        if (!viewer.bridge.ready()) {
            chosen=qb::viewerBridge();
            if (!chosen.ready()) return warn(L"未找到 Node.js 或插件的 meter-accounts.js，请检查插件安装。");
            Str message=L"手动刷新时允许已安装的插件查询整个账号池？\n\n将通过以下本地程序调用插件的 refresh_quota。插件可能向 Google 发起请求并更新自己的缓存和登录状态。请确认路径可信，且已允许插件直查。自动轮询仍仅读取缓存。\n\n";
            message+=chosen.node+L"\n"+chosen.module;
            if (MessageBoxW(hwnd,message.c_str(),L"Context Viewer",MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
        }
        auto paths=chosen.node+L"|"+chosen.module;
        if (RegSetKeyValueW(HKEY_CURRENT_USER,qb::reg,L"ViewerBridge",REG_SZ,paths.c_str(),DWORD((paths.size()+1)*2)))
            return warn(L"无法保存插件刷新设置。");
        viewer.bridge=std::move(chosen);
    }
    void agyAction(int id) {
        auto a=selected[1];
        if (demo || !a) return;
        auto& p=a->profile;
        if (id==15 || id==16) {
            if (auto error=qb::openAgy(p,id==16)) warn(error);
            return;
        }
        if (id==13 || id==14) {
            bool enable=id==13;
            Str message=enable?L"添加此程序为 statusLine 回调？\n只保存额度和采集时间。启用后请保留程序路径。":
                               L"移除此程序的 statusLine 回调？已有快照将保留。";
            message+=L"\n\n"+qb::settingsPath(p);
            if (MessageBoxW(hwnd,message.c_str(),p.title().c_str(),MB_OKCANCEL)!=IDOK) return;
            wchar_t exe[32768]{};
            if (!GetModuleFileNameW(nullptr,exe,32768)) return warn(L"无法获取程序路径");
            if (auto error=qb::configureCallback(p,exe,enable)) return warn(error);
            warn(enable?L"回调已启用。重新打开此账号的 agy 后生效，可在设置中选择仅读取快照。":
                        L"回调已移除。请重启 agy 使更改生效。");
            return;
        }
        if (a->worker.joinable()) return warn(L"该账号正在查询，请稍后切换数据源。");
        p.source=id==10?qb::Source::Auto:id==11?qb::Source::Cli:qb::Source::StatusLine;
        a->groups.clear();
        a->captured=0;
        a->fallback=nullptr;
        a->start(false,0);
        save();
    }
    enum class Mode { Tray, Settings, Switch, Add, CurrentAgy, About };
    void accountChoices(Menu& listMenu,bool remove) {
        for (size_t i=0;i<accounts.size();++i) {
            auto a=accounts[i].get();
            if (remove) {
                if (a->profile.viewer()) continue;
                listMenu.Item(shortName(a->profile.name(),156),{},a->profile.google()?L"Antigravity":L"Codex",
                              [this,i]{ command(5,int(i+1)); });
            } else if (int(a->profile.google())==service) {
                auto label=a->profile.name();
                if (a->viewerActive && label.starts_with(L"● ")) label.erase(0,2);
                auto& row=listMenu.Check(shortName(label,168),current()==a,
                                        [this,i](bool){command(int(100+i));});
                if (a->viewerActive) row.shortcut=L"使用中";
                else if (a->usage()) row.shortcut=a->usage()->plan;
            }
        }
    }
    const wchar_t* addLabel() const {
        return service==0?L"添加 Codex 账号…":service==1?L"添加 Antigravity 账号…":L"添加账号…";
    }
    void addChoices(Menu& m) {
        auto add=[this,&m](const wchar_t* label,const wchar_t* provider,int id) {
            m.Item(label,{},service==2?provider:L"",[this,id]{command(4,id);});
        };
        if (service==2) {
            add(L"添加登录目录",L"Codex",1);
            add(L"恢复默认目录",L"Codex",3);
            m.Separator();
        }
        if (service!=0) {
            add(L"使用当前登录",L"Antigravity",4);
            add(L"新建独立账号",L"Antigravity",2);
            add(L"导入已有目录",L"Antigravity",5);
        }
    }
    void settingsChoices(Menu& m,bool trayMenu) {
        if (trayMenu) {
            m.Item(L"显示额度",{},L"",[this]{ command(1); });
            m.Item(L"立即刷新",glyph::kRefresh,L"F5",[this]{ command(2); });
            m.Separator();
        }
        m.Check(L"显示已用额度",used,[this](bool){ command(6); });
        m.Check(L"显示具体重置时间",clockTime,[this](bool){ command(7); });
        m.Check(L"跟随系统深浅色",systemTheme,[this](bool){ command(8); });
        m.Separator();
        m.Check(L"隐藏 Claude 额度",hideClaude,[this](bool){ command(9); }).shortcut=L"Antigravity";
        agyMenu(m);
        const bool removable=!demo && std::any_of(accounts.begin(),accounts.end(),
            [](auto& a){return !a->profile.viewer();});
        if (demo) m.Item(addLabel(),{},L"",nullptr,false);
        else if (service==0) {
            m.Item(addLabel(),{},L"",[this]{command(4,1);});
            if (std::none_of(accounts.begin(),accounts.end(),[](auto& a){
                    return !a->profile.google() && a->profile.home.empty();
                }))
                m.Item(L"恢复 Codex 默认目录",{},L"",[this]{command(4,3);});
        } else m.Sub(addLabel(),[this](Menu& child){addChoices(child);});
        if (removable) m.Sub(L"移除账号",[this](Menu& child){accountChoices(child,true);});
        else m.Item(L"移除账号",{},L"",nullptr,false);
        if (trayMenu) {
            m.Separator();
            m.Item(L"退出 QuotaBar",glyph::kPower,L"",[this]{ command(3); });
        }
    }
    void menu(Mode mode) {
        if (menuOpen) return;
        if (mode==Mode::Add && service==0 && !demo) return command(4,1);
        if (mode==Mode::About || mode==Mode::CurrentAgy || (mode==Mode::Add && demo)) {
            menuOpen=true;
            if (mode==Mode::About) warn(L"QuotaBar 0.3.3  ·  Windows x64\n\n每 5 分钟刷新额度。\n界面参考 CodexBar，服务图标采用其 MIT 许可资源。");
            else if (demo) warn(L"演示模式仅显示模拟账号。正常启动 QuotaBar 即可添加账号。");
            else manage(false,4);
            menuOpen=false;
            if (tray && GetForegroundWindow()!=hwnd) dismiss();
            return;
        }
        const bool fromTray=mode==Mode::Tray;
        auto& fly=fromTray?trayChoices:choices;
        Menu::Anchor at;
        at.rightAligned=true;
        if (fromTray) {
            if (IsWindowVisible(hwnd)) hideNow();
            GetCursorPos(&at.at);
            at.flip=at.at;
        } else {
            Widget* source=mode==Mode::Switch?static_cast<Widget*>(heading):
                           mode==Mode::Add?addButton:settingsButton;
            auto box=ScreenBox(source);
            int gap=MulDiv(3,dpi,96);
            at.at={box.right-gap,box.bottom+gap};
            at.flip={box.left+gap,box.top-gap};
        }
        menuOpen=true;
        fly.onClose=[this] { menuOpen=false; };
        fly.present(*this,at,[this,mode,fromTray](Menu& m){
            if (mode==Mode::Switch) accountChoices(m,false);
            else if (mode==Mode::Add) addChoices(m);
            else settingsChoices(m,fromTray);
        });
        if (!fly.Shown()) { menuOpen=false; return; }
        if (!fromTray) {
            // When opening upwards, keep the clicked row clear.
            RECT outer{};
            GetWindowRect(fly.hwnd,&outer);
            int margin=MulDiv(int(Menu::kMargin),fly.dpi,96);
            if (outer.top+margin<at.at.y-1) {
                MONITORINFO mi{sizeof mi};
                GetMonitorInfoW(MonitorFromPoint(at.at,MONITOR_DEFAULTTONEAREST),&mi);
                fly.Translate(0,std::max(mi.rcWork.top-outer.top,at.flip.y-(outer.bottom-margin)));
            }
            if (mode==Mode::Switch)
                for (int i=0;i<int(fly.rows.size());++i)
                    if (fly.rows[i].checked) { fly.MoveHighlight(i); break; }
        }
    }
    void command(int id,int choice=0) {
        menuOpen=true;
        if (id==1) show();
        if (id==2) refresh();
        if (id==3) { menuOpen=false; quit(); return; }
        if (id==4 || id==5) {
            if (closing || !IsWindowVisible(hwnd)) show();
            manage(id==5,choice);
        }
        if (id>=10 && id<=16) agyAction(id);
        if (id==21) viewerPermission();
        if (id==22) {
            viewer.start(false,true);
            if (!viewer.requesting) {
                viewerMessage=L"仅读取 Context Viewer 本地快照";
                clearMessageAt=GetTickCount64()+5000;
            }
        }
        if (id==6 || id==7 || id==8 || id==9 || id==20) {
            if (id==6) used=!used;
            else if (id==7) clockTime=!clockTime;
            else if (id==9) hideClaude=!hideClaude;
            else if (id==20) {
                if (viewer.worker.joinable()) { warn(L"账号池正在更新，请稍后再试。"); menuOpen=false; return; }
                viewerEnabled=!viewerEnabled;
                viewerMessage.clear();
                if (viewerEnabled) viewer.start(false,true);
                else syncViewer({});
            }
            else {
                systemTheme=!systemTheme;
                Theme(systemTheme?ThemeMode::Auto:ThemeMode::Light);
                ReloadTheme();
            }
            DWORD flags=DWORD(used)|(DWORD(clockTime)<<1)|(DWORD(systemTheme)<<2)|(DWORD(!viewerEnabled)<<3)|(DWORD(hideClaude)<<4);
            if (!demo && RegSetKeyValueW(HKEY_CURRENT_USER,qb::reg,L"Display",REG_DWORD,&flags,sizeof flags))
                warn(L"无法保存显示设置，本次选择仅对当前运行有效");
            updateTray();
        }
        if (id>=100 && service<2 && size_t(id-100)<accounts.size()) {
            selected[service]=accounts[id-100].get();
            select(service);
        }
        menuOpen=false;
    }
    void quit() { quitting=true; Close(); }
    void OnCancel() override { Close(); }
    void OnClosed() override {
        choices.Shut(); trayChoices.Shut();
        Shell_NotifyIconW(NIM_DELETE,&icon);
        if (dynamicIcon) DestroyIcon(dynamicIcon);
    }
    bool OnAppMessage(UINT m,WPARAM w,LPARAM l) override {
        if (m==WM_KEYDOWN && (w==VK_LEFT || w==VK_RIGHT)) {
            select((service+(w==VK_RIGHT?1:2))%3);
            return true;
        }
        if (m==WM_KEYDOWN && w==VK_F5) { refresh(); return true; }
        if (m==WM_CLOSE && !quitting && tray) { dismiss(); return true; }
        if (m==WM_ACTIVATE && LOWORD(w)==WA_INACTIVE && tray && !menuOpen && !closing && IsWindowVisible(hwnd)) {
            // Explorer can take focus on mouse-down, before the tray sends its click.
            POINT pt{};
            RECT r{};
            if (GetCursorPos(&pt) && trayRect(r) && PtInRect(&r,pt))
                ignoreClickUntil=GetTickCount64()+GetDoubleClickTime();
            dismiss();
        }
        if (m==WM_DISPLAYCHANGE && IsWindowVisible(hwnd)) position();
        if (m==taskbar && taskbar && icon.hWnd) { tray=false; updateTray(); return true; }
        if (m==WM_TIMER && w==tick) {
            if (closing && !Visible()) hideNow();
            auto now=GetTickCount64();
            int i=0;
            bool changed=pollViewer(now);
            for (auto& a:accounts) {
                if (a->profile.viewer()) continue;
                if (a->done) { a->apply(); changed=true; }
                if (now>=a->next && !a->worker.joinable()) a->start(demo,i);
                else if (!demo && a->snapshotChanged(now)) a->start(false,i,false,true);

                ++i;
            }
            if (changed) updateTray();
            if (now>=redraw) {
                if (IsWindowVisible(hwnd)) {
                    updateSubtitle();
                    bool resized=false;
                    for (auto m:meters) resized|=m->update(clockTime);
                    if (resized) position();
                }
                redraw=now+15000;
            }
            return true;
        }
        if (m!=trayMessage) return false;
        if (l==WM_LBUTTONUP) {
            choices.Close(); trayChoices.Close();
            if (!closing && IsWindowVisible(hwnd)) dismiss();
            else if (GetTickCount64()>=ignoreClickUntil) show();
            ignoreClickUntil=0;
        }
        if (l==WM_RBUTTONUP) menu(Mode::Tray);
        return true;
    }
};
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR args,int) {
    std::wstring_view command(args);
    if (command.starts_with(L"--antigravity-statusline")) {
        if (!command.starts_with(qb::callbackArg)) return 1;
        return qb::statusLineMain(args+wcslen(qb::callbackArg));
    }
    bool demo=wcscmp(args,L"--demo")==0;
    HANDLE lock=CreateMutexW(nullptr,FALSE,demo?L"Local\\QuotaBar.Demo":L"Local\\QuotaBar.Live");
    if (!lock || GetLastError()==ERROR_ALREADY_EXISTS) return 0;
    HICON image=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1));
    int code=1;
    {
        Panel panel;
        panel.demo=demo;
        panel.build();
        if (panel.Create(panelWidth,200,false,image)) {
            panel.start(image);
            if (demo) panel.show();
            code=panel.Run();
        }
    }
    CloseHandle(lock);
    return code;
}
