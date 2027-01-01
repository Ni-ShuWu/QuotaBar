#include <micula/window.h>
#include <micula/tip.h>
#include "viewer.h"
#include "tokens_cli.h"
#include "windows_services.h"
#include "popup_menu.h"
#include "account_form.h"
#include "tray_meter.h"
#include "windows_material.h"
#include "tray_position.h"
#include "dashboard.h"
#include "demo_cost.h"
#include "provider_tabs.h"
#include <commctrl.h>
#include <map>
#include <thread>
#include <cwchar>

using namespace micula;
using namespace menu_ui;
namespace {
constexpr UINT trayMessage=WM_APP+417;
constexpr UINT openAccountMessage=WM_APP+418, retryMessage=WM_APP+419, expandMessage=WM_APP+420;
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
    uint64_t id=0;
    Str nickname,lastGood,failure;
    bool stale() const { return !lastGood.empty() && !failure.empty(); }
    bool busy() const { return worker.joinable(); }
    qb::Groups groups;
    qb::ServiceData data,pendingData;
    Str apiError,pendingError;
    bool visibleMetric(const qb::Metric& metric,bool hideClaude) const {
        return !hideClaude || profile.provider!=L"antigravity" ||
            qb::lower(metric.label).find("claude")==std::string::npos;
    }
    Str metricSummary(bool used,bool hideClaude,bool privacy) const {
        if (!apiError.empty() || !data.error.empty()) return L"查询失败";
        Str text;
        for (auto& m:data.metrics) {
            if (!visibleMetric(m,hideClaude)) continue;
            if (!text.empty()) text+=L"  ";
            text+=wide(m.label)+L" "+(m.remaining>=0?percent(used?100-m.remaining:m.remaining):
                privacy && qb::privateAmount(m.text)?L"•••":wide(m.text));
            if (text.size()>32) break;
        }
        return text.empty() && !data.metrics.empty()?L"Claude 额度已隐藏":text;
    }
    qb::Usage bars(bool hideClaude) const {
        qb::Usage bars;
        for (auto& m:data.metrics) if (m.blocked) {
            bars.five.remaining=0;
            return bars;
        }
        for (auto& m:data.metrics) if (visibleMetric(m,hideClaude) && m.remaining>=0 && m.remaining<=100) {
            if (bars.five.remaining<0) bars.five.remaining=m.remaining;
            else { bars.week.remaining=m.remaining; break; }
        }
        return bars;
    }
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
        if (busy()) return state;
        if (stale()) return L"刷新失败 · 点击重试";
        if (profile.imported && !captured) return L"CodexBar 快照  ·  采集时间未知";
        if (profile.viewer() && !captured) return L"Context Viewer  ·  未知时间";
        if (!updated || worker.joinable() || (profile.extra()?(!apiError.empty() || !data.error.empty()):(!usage() || usage()->error))) return state;
        if (captured) {
            std::time_t observed=captured;
            tm local{};
            wchar_t stamp[32]{};
            if (!localtime_s(&local,&observed)) wcsftime(stamp,32,L"%m/%d %H:%M",&local);
            if (profile.imported) return Str(L"CodexBar  ·  ")+stamp;
            if (profile.viewer()) return Str(std::time(nullptr)>staleAt?L"已过期  ·  ":L"插件快照  ·  ")+stamp;
            return Str(L"快照  ·  ")+stamp;
        }
        auto minutes=(GetTickCount64()-updated)/60000;
        return minutes?std::to_wstring(minutes)+L" 分钟前更新":Str(L"刚刚更新");
    }
    qb::PaceHistory history;
    Str historyKey;
    std::string pendingId;
    qb::CostScanner scanner;
    qb::CostSummary costs,pendingCosts;
    std::thread scanning;
    std::atomic<bool> scanned=false;
    void recordPace() {
        auto u=usage();
        if (!u || u->error || profile.tab()!=0) return;
        Str key=pendingId.empty()?Str():L"Pace-"+std::to_wstring(qb::cost::fingerprint(pendingId));
        if (key!=historyKey) {
            historyKey=key;
            history={};
            if (!key.empty()) {
                std::string raw(150000,0);
                DWORD bytes=DWORD(raw.size());
                if (!RegGetValueW(HKEY_CURRENT_USER,qb::reg,key.c_str(),RRF_RT_REG_BINARY,nullptr,raw.data(),&bytes))
                    history.decode({raw.data(),bytes});
            }
        }
        if (key.empty() || !history.observe(u->week,std::time(nullptr))) return;
        auto data=history.encode();
        RegSetKeyValueW(HKEY_CURRENT_USER,qb::reg,key.c_str(),REG_BINARY,data.data(),DWORD(data.size()));
    }
    void readCosts(bool demo) {
        if (profile.tab()!=0 || scanning.joinable()) return;
        if (demo) { costs=qb::demoCosts(true); return; }
        Str home=profile.home;
        if (home.empty()) home=qb::env(L"CODEX_HOME");
        if (home.empty()) home=qb::env(L"USERPROFILE")+L"\\.codex";
        if (!qb::local(home)) return;
        const auto reset=usage()?usage()->week.reset:0;
        scanned=false;
        scanning=std::thread([this,home,reset]{
            try { pendingCosts=scanner.scan(home,std::time(nullptr),reset); }
            catch (...) { pendingCosts={}; pendingCosts.partial=true; }
            scanned=true;
        });
    }
    bool applyCosts(bool enabled) {
        if (!scanned) return false;
        scanning.join();
        scanned=false;
        if (enabled) costs=std::move(pendingCosts);
        else { pendingCosts={}; scanner={}; }
        return true;
    }
    ~Account() { cancel=true; if (worker.joinable()) worker.join(); if (scanning.joinable()) scanning.join(); }
    const qb::Usage* usage() const { return groups.empty()?nullptr:&groups.front().usage; }
    bool snapshotChanged(ULONGLONG now) {
        if (profile.reference==qb::kimi_desktop::reference && !worker.joinable() && now>=checkAfter) {
            checkAfter=now+5000;
            return observedWrite!=qb::writeTime(qb::kimi_desktop::credentials(qb::kimi_desktop::home()));
        }
        if (!profile.google() || profile.source==qb::Source::Cli || now<checkAfter || worker.joinable()) return false;
        if (profile.source==qb::Source::Auto && usage() && !usage()->error && !captured) return false;
        checkAfter=now+2000;
        return observedWrite!=qb::writeTime(qb::snapshotPath(qb::snapshotKey(profile)));
    }
    void start(bool demo,int index,bool login=false,bool passive=false) {
        if (worker.joinable() || profile.imported) return;
        pendingData={};
        pendingError.clear();
        state=L"正在刷新…";
        done=false;
        pending={};
        if (!demo && profile.reference==qb::kimi_desktop::reference)
            observedWrite=qb::writeTime(qb::kimi_desktop::credentials(qb::kimi_desktop::home()));
        if (!demo && profile.google() && profile.source!=qb::Source::Cli)
            observedWrite=qb::writeTime(qb::snapshotPath(qb::snapshotKey(profile)));
        worker=std::thread([this,demo,index,login,passive] {
            try {
                if (profile.extra()) {
                    if (!demo) pendingData=qb::apiUsage(profile,pendingError);
                    else {
                        auto t=std::time(nullptr);
                        if (profile.provider==L"claude")
                            pendingData={{{"5 小时",79.9,t+4560,"",300},{"每周",32.5,t+350000,"",10080}},"Max"};
                        else pendingData.metrics={{"账户余额",-1,0,"¥ 325"}};
                    }
                } else if (demo) {
                    auto t=std::time(nullptr);
                    pending.groups={{profile.google()?"Gemini Models":"",{{32.5,t+7260},{79.9,t+298800}}}};
                    if (index==0) {
                        auto& u=pending.groups.front().usage;
                        u={{},{32.5,t+604800-27249},nullptr,L"Pro"};
                        u.subscription.expiresAt=1799884800;
                        u.subscription.dateOnly=true;
                    }
                    if (index==1) pending.groups.front().usage.plan=L"Plus";
                    if (profile.google()) pending.groups.push_back({"Claude & GPT",{{79.9,t+600},{32.5,t+240000}}});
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
                else pending.groups={{"",qb::fetch(profile.home,&pendingId)}};
            } catch (...) {
                if (profile.extra()) pendingError=L"查询失败，请稍后重试";
                else pending.groups=qb::failure(L"查询失败，请稍后重试");
            }
            done=true;
        });
    }
    void apply() {
        worker.join();
        done=false;
        failure=pendingError;
        if (profile.extra()) {
            if (failure.empty()) failure=wide(pendingData.error);
        } else if (pending.groups.empty()) failure=L"未获取额度";
        else if (auto error=pending.groups.front().usage.error) failure=error;
        if (stale()) {
            // Retain the last successful result in memory only. Don't let an
            // expired reset time or a failed request update pace history.
            next=GetTickCount64()+300000;
            state=L"刷新失败";
            return;
        }
        if (profile.extra()) {
            data=std::move(pendingData);
            apiError=std::move(pendingError);
            // Online queries use the last refresh time. Only imports are snapshots.
            captured=0;
        } else {
            groups=std::move(pending.groups);
            captured=pending.captured;
            fallback=pending.fallback;
        }
        received();
    }
    void received() {
        updated=GetTickCount64();
        if (!captured || !next || updated>=next) next=updated+300000;
        SYSTEMTIME now;
        GetLocalTime(&now);
        wchar_t buf[48];
        swprintf(buf,48,L"%02d/%02d %02d:%02d",now.wMonth,now.wDay,now.wHour,now.wMinute);
        if (failure.empty() && (profile.extra()?data.error.empty():usage() && !usage()->error)) lastGood=buf;
        state=Str(buf+6)+(failure.empty()?L"  ·  已更新":L"  ·  未获取额度");
    }
};
struct Panel final : Window {
    int service=0; // 0 Codex, 1 Antigravity, 2 overview, 3 other providers
    static constexpr int order[]={0,1,3,2};
    Account* selected[4]{};
    qb::ProviderTabs<Str> pins{{L"codex",L"antigravity",L""}};
    int activeSlot=0,editSlot=-1;
    std::map<Str,Str> preferredAlias;
    qb::ImportReader imports;
    Str reportError;
    std::map<int,ServiceIcon> providerIcons;
    Account* renderedAccount=nullptr;
    Switcher* switcher=nullptr;
    Tile* tabs[4]{};
    HeadingRow* heading=nullptr;
    FlyMenu choices,trayChoices{true};
    Button *settingsButton=nullptr,*addButton=nullptr;
    Button* quickAgy=nullptr;
    Button* dashboard=nullptr;
    Footer* footer=nullptr;
    micula::Tips tips{*this};
    bool privacy=false,compact=false,expanded=false,stayOpen=false,temporary=false,capturing=false;
    uint64_t trayAccount=0,renameId=0;
    float overviewScroll=0;
    DWORD shortcut=0;
    int hotkeyId=1;
    std::vector<menu_ui::Meter*> meters;
    bool used=false,clockTime=false,systemTheme=true,manualDark=false;
    HICON original=nullptr,dynamicIcon=nullptr;
    bool demo=false, quitting=false, tray=false, menuOpen=false;
    ULONGLONG ignoreClickUntil=0;
    RECT anchor{},overflow{};
    RECT targetBox{};
    PointF slide{};
    motion::Track reveal, panelHeight, page{1};
    bool closing=false;
    UINT taskbar=RegisterWindowMessageW(L"TaskbarCreated");
    NOTIFYICONDATAW icon{};
    QuotaCard* list=nullptr;
    View* summaryPage=nullptr;
    ScrollView* editor=nullptr;
    AccountForm* form=nullptr;
    bool localCosts=true;
    int workdays=0;
    AccountColumn* column=nullptr;
    std::vector<std::unique_ptr<Account>> accounts;
    std::vector<std::unique_ptr<Account>> retiring;
    qb::ViewerReader viewer;
    qb::tokens::Submission tokens;
    Str tokensMessage;
    ULONGLONG clearTokensAt=0;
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
        if (m==WM_SIZE && w!=SIZE_MINIMIZED) qb::clipPanel(h,LOWORD(l),HIWORD(l));
        if (m==WM_NCDESTROY) RemoveWindowSubclass(h,popupProc,id);
        return DefSubclassProc(h,m,w,l);
    }
    Account* current() const {
        if (service!=2) return selected[service];
        return selected[0]?selected[0]:selected[1]?selected[1]:selected[3];
    }
#include "panel_actions.inl"
#include "winui_panel.inl"
    static Str providerKey(const qb::Profile& p) {
        if (p.imported) return L"report:"+p.provider;
        if (p.extra()) return p.provider;
        return p.google()?L"antigravity":L"codex";
    }
    Account* preferredAccount(const Str& key) const {
        if (key==L"codex") return selected[0];
        if (key==L"antigravity") return selected[1];
        if (key.empty()) return nullptr;
        auto preferred=preferredAlias.find(key);
        Account* first=nullptr;
        for (auto& a:accounts) if (a->profile.extra() && providerKey(a->profile)==key) {
            if (preferred!=preferredAlias.end() && a->profile.name()==preferred->second) return a.get();
            if (!first) first=a.get();
        }
        return first;
    }
    Account* pinned(int slot) const {
        return slot<0 || slot>=3?nullptr:preferredAccount(pins.keys[slot]);
    }
    void savePins() {
        if (demo) return;
        Str value=pins.keys[0]+L"|"+pins.keys[1]+L"|"+pins.keys[2];
        if (RegSetKeyValueW(HKEY_CURRENT_USER,qb::reg,L"ProviderTabs",REG_SZ,value.c_str(),DWORD((value.size()+1)*2)))
            warn(L"未能保存标签排列。");
    }
    void restorePins() {
        wchar_t buf[1024]{};
        DWORD bytes=sizeof buf;
        if (!demo && !RegGetValueW(HKEY_CURRENT_USER,qb::reg,L"ProviderTabs",RRF_RT_REG_SZ,nullptr,buf,&bytes)) {
            Str s=buf;
            auto a=s.find(L'|'),b=s.rfind(L'|');
            if (a!=b && pins.restore({s.substr(0,a),s.substr(a+1,b-a-1),s.substr(b+1)})) {
                for (int i=0;i<3;++i) {
                    auto& key=pins.keys[i];
                    if (key!=L"codex" && key!=L"antigravity" && !pinned(i) &&
                        !(key.starts_with(L"report:") && !imports.path.empty())) key.clear();
                }
            }
        }
        fillVacancies();
        for (int i=0;i<3;++i) if (auto a=pinned(i)) {
            activeSlot=i;
            service=a->profile.tab();
            selected[service]=a;
            return;
        }
        service=2;
        activeSlot=3;
    }
    void fillVacancies() {
        for (auto& item:accounts) {
            int free=pins.find({});
            if (free<0) break;
            auto key=providerKey(item->profile);
            if (pins.find(key)<0) pins.assign(free,key);
        }
    }
    void showAccount(Account* a,int slot) {
        auto key=providerKey(a->profile);
        if (slot<0) return select(2);
        if (pins.assign(slot,key)) savePins();
        if (a->profile.extra()) preferredAlias[key]=a->profile.name();
        selected[a->profile.tab()]=a;
        select(a->profile.tab());
    }
    void activateTab(int slot) {
        if (slot==3) return select(2);
        if (auto a=pinned(slot)) return showAccount(a,slot);
        if (pins.keys[slot]==L"codex") select(0);
        else if (pins.keys[slot]==L"antigravity") select(1);
        else menu(Mode::Providers,{tabs[order[slot]],false});
    }
    void append(qb::Profile profile) {
        auto& a=accounts.emplace_back(std::make_unique<Account>());
        a->profile=std::move(profile);
        if (a->profile.extra() && a->profile.display.empty())
            if (auto spec=qb::serviceFor(a->profile.provider)) a->profile.display=qb::utf16(spec->name);
        auto& pick=selected[a->profile.tab()];
        if (!pick) pick=a.get();
        if (!a->profile.viewer()) identify(*a);
    }
    void select(int index,bool preview=false) {
        bool returning=index==2 && temporary;
        if (preview && service==2) overviewScroll=list->scroll;
        temporary=preview;
        if (index==2 || preview) activeSlot=3;
        else {
            auto a=selected[index];
            Str key=a?providerKey(a->profile):index==0?L"codex":L"antigravity";
            activeSlot=pins.destination(key);
            if (pins.assign(activeSlot,key)) savePins();
        }
        if (Animations() && IsWindowVisible(hwnd) && (index!=service || current()!=renderedAccount)) {
            page.Set(0.25f);
            page.To(1);
            list->opacity=heading->opacity=page.value;
        }
        service=index;
        expanded=false;
        list->resetOverrides.clear();
        list->ScrollTo(0,false);
        updateTray();
        if (returning && overviewScroll>0) list->scroll=overviewScroll;
    }
    void openLink(const wchar_t* url) {
        if (demo) return warn(L"离线演示不会打开网站。正常启动 QuotaBar 即可使用此功能。");
        if (tray && !stayOpen) hideNow();
        if (INT_PTR(ShellExecuteW(hwnd,L"open",url,nullptr,nullptr,SW_SHOWNORMAL))<=32)
            warn(L"无法打开默认浏览器");
    }
    void build() {
        showCommand=SW_HIDE;
        onInput=[this](UINT m,WPARAM w,LPARAM l) {
            if (captureKey(m,w)) return true;
            // Micula consumes WM_SETTINGCHANGE before OnAppMessage. The shell
            // may change colour even while our panel uses a fixed theme.
            if (m==WM_SETTINGCHANGE && icon.hWnd) {
                ReloadTheme();
                if (tray) updateTray();
            }
            if (m==WM_SETTINGCHANGE && w==SPI_SETWORKAREA && IsWindowVisible(hwnd) && !closing) position();
            if (editor && editor->visible && m==WM_KEYDOWN && w==VK_RETURN &&
                (focused==form->name || focused==form->key)) {
                if (!(l & (1LL<<30))) saveService();
                return true;
            }
            if (!choices.Shown()) return false;
            if (m==WM_DPICHANGED || m==WM_DISPLAYCHANGE || m==WM_CLOSE) choices.Close();
            if (choices.TakeInput(m,w,l)) return true;
            return m==WM_KEYDOWN && (w==VK_LEFT || w==VK_RIGHT || w==VK_F5);
        };
        backdrop=kDwmBackdropMainWindow;
        SetCaptionButtons({});
        content=std::make_unique<Glass>();
        content->host=this;
        auto stack=new StackLayout();
        stack->padX=menu_ui::edge;
        stack->padY=8;
        stack->gaps=false;
        auto pages=new StackLayout();
        pages->padX=0;
        pages->gaps=false;
        SetLayout(pages);
        summaryPage=Add(new View());
        summaryPage->SetLayout(stack);
        switcher=summaryPage->Add(new Switcher());
        switcher->reorder=[this](int from,int to){swapTabs(from,to);};
        switcher->cycle=[this](int step){cycleTabs(step);};
        auto layout=new RowLayout();
        layout->spec.rowGap=1;
        switcher->SetLayout(layout);
        const wchar_t* names[]={L"Codex",L"Antigravity",L"总览",L"更多平台"};
        for (int i:order) {
            tabs[i]=switcher->Add(new Tile(*switcher,i,names[i],[this,i](MenuSource source){
                int slot=order[i];
                if (i!=2 && (source.context || pins.keys[slot].empty()))
                    menu(Mode::Providers,source);
                else if (slot!=activeSlot || temporary) activateTab(slot);
            }));
            tabs[i]->slot=order[i];
            if (i!=2) tabs[i]->SetTips(L"右键更换供应商 · 拖动交换位置 · 滚轮切换");
        }
        summaryPage->Add(new menu_ui::Divider());
        heading=summaryPage->Add(new HeadingRow([this](MenuSource source){ menu(Mode::Switch,source); },[this]{ refresh(true,service==2?nullptr:current()); }));
        heading->back=[this]{select(2);};
        summaryPage->Add(new menu_ui::Divider(false));
        list=summaryPage->Add(new QuotaCard());
        column=new AccountColumn();
        column->padX=0;
        column->padY=10;
        column->gaps=false;
        list->content->SetLayout(column);
        summaryPage->Add(new menu_ui::Divider(false));
        quickAgy=summaryPage->Add(new menu_ui::Item(L"使用当前 Antigravity 登录…",Symbol::Key,[this]{ menu(Mode::CurrentAgy); }));
        addButton=summaryPage->Add(new PopupItem(L"添加账号…",Symbol::Key,[this](MenuSource source){ menu(Mode::Add,source); }));
        dashboard=summaryPage->Add(new menu_ui::Item(L"用量仪表盘",Symbol::Chart,[this]{
            if (service==3 && selected[3]) {
                if (auto spec=qb::serviceFor(selected[3]->profile.provider)) openLink(qb::utf16(spec->dashboard).c_str());
                return;
            }
            openLink(L"https://chatgpt.com/settings/usage?tab=overview");
        }));
        summaryPage->Add(new menu_ui::Divider());
        footer=summaryPage->Add(new Footer([this](MenuSource s){menu(Mode::Settings,s);},
            [this]{stayOpen=!stayOpen; footer->setPinned(stayOpen);},
            [this](MenuSource s){menu(Mode::More,s);}));
        settingsButton=footer->settings;
        editor=Add(new ScrollView());
        editor->visible=false;
        auto fields=new StackLayout();
        fields->padX=16;
        fields->padY=4;
        editor->content->SetLayout(fields);
        form=editor->Add(new AccountForm());
        form->resize=[this] { position(); Invalidate(); };
        form->back=[this] { closeEditor(); };
        form->save=[this] { saveService(); };
        if (demo) {
            append({L"Personal",L""}); append({L"Work",L""});
            append({L"Personal",L"demo"}); append({L"Work",L"demo"});
            for (auto id:{L"claude",L"deepseek"}) {
                qb::Profile p; p.provider=id; p.alias=L"示例"; append(p);
            }
        } else {
            for (auto& p:qb::loadProfiles()) append(p);
            DWORD flags=0,bytes=sizeof flags;
            RegGetValueW(HKEY_CURRENT_USER,qb::reg,L"Display",RRF_RT_REG_DWORD,nullptr,&flags,&bytes);
            wchar_t file[4096]{};
            bytes=sizeof file;
            if (!RegGetValueW(HKEY_CURRENT_USER,qb::reg,L"UsageReport",RRF_RT_REG_SZ,nullptr,file,&bytes) &&
                qb::local(file)) imports.path=file;
            used=flags&1;
            clockTime=flags&2;
            systemTheme=!(flags&2048);
            manualDark=flags&4096;
            compact=flags&8192;
            privacy=flags&16384;
            bytes=sizeof trayAccount;
            RegGetValueW(HKEY_CURRENT_USER,qb::reg,L"TrayAccount",RRF_RT_REG_QWORD,nullptr,&trayAccount,&bytes);
            viewerEnabled=!(flags&8);
            hideClaude=flags&16;
            // v0.5.0 stored an opt-out in bit 5. Blue hover is now opt-in.
            list->highlight=flags&128;
            localCosts=!(flags&64);
            workdays=(flags>>8)&7;
            if (workdays<4) workdays=0;
            wchar_t saved[4096]{};
            bytes=sizeof saved;
            if (!RegGetValueW(HKEY_CURRENT_USER,qb::reg,L"ViewerBridge",RRF_RT_REG_SZ,nullptr,saved,&bytes)) {
                auto found=qb::viewerBridge();
                if (found.ready() && found.node+L"|"+found.module==saved) viewer.bridge=std::move(found);
            }
        }
        Theme(systemTheme?ThemeMode::Auto:manualDark?ThemeMode::Dark:ThemeMode::Light);
        configureFonts();
        restorePins();
    }
    void updateSubtitle() {
        auto a=current();
        Str text=service==2?std::to_wstring(accounts.size())+L" 个账号  ·  点击刷新":
            a?a->subtitle():Str(L"尚未添加账号");
        if (demo) text+=L"  ·  离线演示";
        heading->subtitle=capturing?L"请按快捷键 · Esc 取消":std::move(text);
        refreshState();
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
            pad->padX=service==2?inset:14;
            pad->padY=4;
            slot->SetLayout(pad);
            auto label=slot->Add(new CardLabel(*list,text,role));
            label->wrap=true;
            label->secondary=role==TextRole::Caption;
        };
        switcher->select(activeSlot,animate);
        auto extra=selected[3];
        for (int pos=0;pos<3;++pos) {
            auto tab=tabs[order[pos]];
            auto account=pinned(pos);
            auto& key=pins.keys[pos];
            int logo=logoId(account && account->profile.imported?account->profile.provider:key);
            if (tab->logo.service!=logo) tab->logo=ServiceIcon{logo};
            tab->SetLabel(account?shortName(account->profile.platform(),82):
                key==L"codex"?L"Codex":key==L"antigravity"?L"Antigravity":L"更多平台");
            tab->value=-1;
            if (account && !account->profile.extra() && account->usage()) {
                auto u=qb::visibleUsage(account->groups,account->profile.google() && hideClaude).value_or(qb::Usage{});
                auto n=u.five.remaining>=0?u.five.remaining:u.week.remaining;
                if (n>=0) tab->value=used?100-n:n;
            }
            if (account && account->profile.extra()) {
                auto n=account->bars(hideClaude).five.remaining;
                if (n>=0) tab->value=used?100-n:n;
            }
            tab->low=tab->value>=0 && (used?100-tab->value:tab->value)<=10;
            tab->Invalidate();
        }
        bool overview=service==2;
        list->overview=overview;
        list->compact=compact;
        heading->canBack=temporary;
        addButton->SetLabel(addLabel());
        quickAgy->visible=service==1 && !selected[1] && !demo;
        auto spec=service==3 && extra && !extra->profile.imported?qb::serviceFor(extra->profile.provider):nullptr;
        dashboard->visible=service==0 || (spec && *spec->dashboard);
        auto a=current();
        heading->choose=!overview && a;
        heading->SetLabel(overview?Str(L"账号总览"):a?a->profile.platform():tabs[order[activeSlot]]->GetLabel());
        heading->account=(!overview && a)?shortName(displayName(a),113):L"";
        heading->plan=overview?(used?L"已用额度":L"剩余额度"):a && a->usage()?a->usage()->plan:L"";
        if (service==3 && extra) {
            auto title=shortName(extra->profile.platform(),138);
            heading->SetLabel(title);
            heading->account=shortName(displayName(extra),std::max(40.f,(temporary?216.f:244.f)-fonts.Measure(fonts.subtitle,title)));
            heading->plan=shortName(wide(extra->data.plan),62);
        }
        updateSubtitle();
        heading->SetTips(!heading->choose?L"点击刷新全部  ·  F5":
            a->profile.viewer()?L"点击时间刷新 Context Viewer 账号池 · F5 刷新全部":
            a->profile.imported?L"点击时间重新读取整份报告 · F5 刷新全部":
            L"点击账号名管理账号，点击时间仅刷新此账号 · F5 刷新全部");
        if (capturing) line(L"按 Ctrl、Alt 或 Win 加字母、数字或 F1–F12，可搭配 Shift。退格键清除。",TextRole::Caption);
        if (!a) line(service==1?L"通过官方 CLI 读取本机登录，或添加独立账号。":L"点击下方「添加账号」开始监控额度。",TextRole::Caption);
        if (!reportError.empty() && (overview || service==3)) line(reportError,TextRole::Caption);
        if (!viewerMessage.empty()) line(viewerMessage,TextRole::Caption);
        if (!tokensMessage.empty()) line(tokensMessage,TextRole::Caption);
        bool first=true;
        for (auto& account:accounts) {
            if (!overview && account.get()!=a) continue;
            if (overview) {
                if (!first) list->Add(new menu_ui::Divider());
                auto& profile=account->profile;
                auto id=profile.extra()?logoId(profile.provider):int(profile.google());
                auto& symbol=providerIcons.try_emplace(id,ServiceIcon{id}).first->second;
                auto item=account.get();
                list->Add(new OverviewTitle(symbol,profile.extra()?displayTitle(item):displayName(item),
                    displayTitle(item),item->viewerActive,[this,item](MenuSource src){ rowAction(item,src); }));
                first=false;
            }
            if (!account->failure.empty()) {
                if (account->stale()) line(L"数据已过期 · 上次成功 "+account->lastGood,TextRole::Caption);
                line(account->failure,TextRole::Caption);
                if (!overview) {
                    list->Add(new menu_ui::Item(L"重新查询",Symbol::Pulse,[this]{PostMessageW(hwnd,retryMessage,0,0);}));
                    if (account->profile.reference==qb::kimi_desktop::reference && qb::fileExists(qb::kimi_desktop::executable()))
                        list->Add(new menu_ui::Item(L"打开 Kimi Code Desktop",Symbol::None,[this]{openLink(qb::kimi_desktop::executable().c_str());}));
                }
                if (!account->stale()) continue;
            }
            // Dim cached figures only, leaving the failure and retry action legible.
            struct CachedFigures {
                View* body;
                size_t first;
                ~CachedFigures() {
                    if (body) for (size_t i=first;i<body->children.size();++i)
                        body->children[i]->opacity=.64f;
                }
            } cached{account->stale()?body:nullptr,body->children.size()};
            if (account->profile.extra()) {
                if (overview && account->profile.imported) line(account->subtitle(),TextRole::Caption);
                const auto& data=account->data;
                if (!account->apiError.empty()) line(account->apiError,TextRole::Caption);
                else if (!data.error.empty()) line(wide(data.error),TextRole::Caption);
                else if (data.metrics.empty()) line(account->state,TextRole::Caption);
                int idx=0;
                bool any=false;
                for (const auto& metric:data.metrics) {
                    if (!account->visibleMetric(metric,hideClaude)) continue;
                    any=true;
                    auto title=wide(metric.label);
                    if (metric.remaining>=0 && metric.remaining<=100) {
                        if (overview) line(title+L"   ·   "+percent(used?100-metric.remaining:metric.remaining));
                        else {
                            auto meter=list->Add(new menu_ui::Meter(*list,shortName(title,191),{metric.remaining,metric.reset},
                                metric.paceMinutes(),used,clockTime,workdays));
                            meter->bind({metric.label+std::to_string(idx++),metric.minutes==10080},clockTime);
                            auto old=previous.find(meter->key);
                            if (old!=previous.end()) {meter->fill=old->second;meter->fill.To(float(meter->value));}
                            else if (animate) meter->animateFrom(0);
                            meters.push_back(meter);
                        }
                    }
                    if (!metric.text.empty() && (!compact || metric.remaining<0)) line((metric.remaining<0?title+L"   ·   ":L"")+(privacy && qb::privateAmount(metric.text)?L"•••":wide(metric.text)),
                                                    metric.remaining<0?TextRole::Body:TextRole::Caption);
                }
                if (!compact && !overview && data.subscription) line(subscriptionText(data.subscription),TextRole::Caption);
                if (!any && !data.metrics.empty()) line(L"Claude 额度已隐藏",TextRole::Caption);
                continue;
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
                    if (privacy && d.amount) continue;
                    wchar_t amount[64];
                    swprintf(amount,64,L"%.10g",d.value);
                    auto value=d.amount?Str(L"剩余 ")+amount:percent(used?100-d.value:d.value);
                    line(wide(d.label)+L"   ·   "+value+L"  "+resetText(d.reset,clockTime));
                }
                if (overview) continue;
                g.usage.eachWindow([&](qb::Period period,qb::WindowData w) {
                    auto m=list->Add(new menu_ui::Meter(*list,period.label,w,period.weekly?10080:300,
                        used,clockTime,workdays,service==0?&account->history:nullptr));
                    m->bind({g.name,period.weekly},clockTime);
                    auto old=previous.find(m->key);
                    if (old!=previous.end()) {
                        m->fill=old->second;
                        m->fill.To(float(m->value));
                    } else if (animate) m->animateFrom(0);
                    meters.push_back(m);
                });
            }
            if (!overview && service==0) {
                if (auto u=account->usage(); !compact && u && u->subscription) line(subscriptionText(u->subscription),TextRole::Caption);
                if (localCosts && !privacy && !account->costs.latest.date.empty()) {
                    if (compact) list->Add(new menu_ui::Item(expanded?L"收起用量统计":L"展开用量统计",Symbol::Chart,
                        [this]{PostMessageW(hwnd,expandMessage,0,0);}));
                    if (!compact || expanded) list->Add(new Dashboard(*list,account->costs));
                }
                else if (!privacy && localCosts && account->scanning.joinable()) line(L"正在统计本地用量…",TextRole::Caption);
            }
            if (account->groups.empty()) line(account->state,TextRole::Caption);
            else if (!shown) line(L"Claude 额度已隐藏，可在设置中恢复。",TextRole::Caption);
        }
        list->InvalidateLayout();
    }
    bool persist(const qb::Profile* added=nullptr,const Account* removed=nullptr) {
        if (demo) return false;
        std::vector<qb::Profile> profiles;
        for (auto& a:accounts) if (a.get()!=removed) profiles.push_back(a->profile);
        if (added) profiles.push_back(*added);
        if (qb::saveProfiles(profiles)) return true;
        warn(L"未能保存账号配置。");
        return false;
    }
    void save() { persist(); updateTray(); }
    void addService(const qb::ServiceSpec& spec,int slot=-1) {
        editSlot=slot;
        qb::ServiceSetup setup;
        bool hasDesktop=false;
        for (auto& a:accounts) if (a->profile.provider==qb::utf16(spec.id)) {
            setup.existing.push_back(a->profile.alias);
            if (a->profile.reference==qb::kimi_desktop::reference) hasDesktop=true;
        }
        setup.init(spec,hasDesktop);
        SetFocusTo(nullptr);
        form->begin(std::move(setup));
        openEditor();
    }
    void openEditor() {
        summaryPage->visible=false;
        editor->visible=true;
        editor->ScrollTo(0,false);
        if (Animations()) { page.Set(.25f); page.To(1); }
        editor->opacity=page.value;
        editor->InvalidateLayout();
        position();
        Invalidate();
    }
    void closeEditor() {
        renameId=0;
        SetFocusTo(nullptr);
        form->key->reset();
        editor->visible=false;
        summaryPage->visible=true;
        editor->InvalidateLayout();
        if (Animations()) { page.Set(.25f); page.To(1); }
        position();
        Invalidate();
    }
    void saveService() {
        if (!editor->visible) return;
        if (renameId) return saveName();
        if (demo) return;
        qb::Profile profile;
        if (auto error=form->setup.prepare(profile,form->name->text,form->key->key))
            return form->message(error);
        if (!persist(&profile)) return qb::forgetKey(profile);
        closeEditor();
        append(std::move(profile));
        auto a=accounts.back().get();
        a->start(false,int(accounts.size()-1));
        showAccount(a,editSlot>=0?editSlot:pins.destination(providerKey(a->profile),-1));
    }
    void syncImports() {
        if (!imports.path.empty() && imports.pending.empty()) {
            reportError=L"无法读取 CodexBar 报告，请检查文件或重新连接。";
            for (auto& a:accounts) if (a->profile.imported) a->failure=L"报告读取失败";
            return;
        }
        Str active;
        if (selected[3] && selected[3]->profile.imported) {
            active=selected[3]->profile.title();
            selected[3]=nullptr;
        }
        if (renderedAccount && renderedAccount->profile.imported) renderedAccount=nullptr;
        std::erase_if(accounts,[](auto& a){return a->profile.imported;});
        reportError.clear();
        std::map<Str,int> copies;
        for (auto& entry:imports.pending) {
            qb::Profile p;
            p.provider=qb::utf16(entry.id);
            p.display=qb::utf16(entry.name);
            p.alias=entry.account.empty()?L"快照":qb::utf16(entry.account);
            int n=++copies[p.title()];
            if (n>1) p.alias+=L" #"+std::to_wstring(n);
            p.imported=true;
            append(std::move(p));
            auto a=accounts.back().get();
            if (active==a->profile.title()) selected[3]=a;
            a->data=std::move(entry.data);
            a->captured=a->data.captured;
            a->received();
        }
        imports.pending.clear();
        if (!selected[3]) for (auto& a:accounts) if (a->profile.extra()) {selected[3]=a.get();break;}
        for (int i=0;i<3;++i) if (pins.keys[i].starts_with(L"report:") && !pinned(i)) pins.keys[i].clear();
        fillVacancies();
        if (service==3 && temporary) {
            if (!active.empty() && (!selected[3] || selected[3]->profile.title()!=active)) { temporary=false; service=2; }
        } else if (service==3) {
            if (auto a=pinned(activeSlot)) {
                service=a->profile.tab();
                selected[service]=a;
            } else { service=2; activeSlot=3; }
        }
    }
    void manageReport(bool disconnect) {
        if (imports.worker.joinable()) return warn(L"正在读取报告，请稍后再试。");
        Str file;
        if (!disconnect) {
            file=qb::pick(hwnd,false,L"选择 CodexBar usage JSON 报告",true);
            if (file.empty()) return;
            if (!qb::local(file) || file.size()>=4096) return warn(L"请选择本机固定磁盘上的报告。");
        }
        if (RegSetKeyValueW(HKEY_CURRENT_USER,qb::reg,L"UsageReport",REG_SZ,file.c_str(),DWORD((file.size()+1)*sizeof(wchar_t))))
            return warn(L"无法保存报告路径。");
        imports.path=file;
        syncImports();
        if (!disconnect) {
            reportError=L"正在读取 CodexBar 报告…";
            imports.start(true);
            select(2);
        } else { savePins(); updateTray(); }
    }
    bool pollImports() {
        if (demo || menuOpen || imports.path.empty()) return false;
        if (!imports.done) { imports.start(); return false; }
        imports.worker.join();
        imports.done=false;
        syncImports();
        return true;
    }
    void warn(const wchar_t* msg) { MessageBoxW(hwnd,msg,L"QuotaBar",MB_ICONINFORMATION); }
    void removeAccount(Account* account) {
        auto it=std::find_if(accounts.begin(),accounts.end(),[&](auto& a){return a.get()==account;});
        if (it==accounts.end() || account->profile.imported || account->profile.viewer() ||
            !persist(nullptr,account)) return;
        const auto key=providerKey(account->profile);
        const int type=account->profile.tab();
        bool active=service!=2 && current()==account;
        if (type==3) qb::forgetKey(account->profile);
        if (!demo) RegDeleteKeyValueW(HKEY_CURRENT_USER,qb::reg,(L"Label-"+std::to_wstring(account->id)).c_str());
        if (trayAccount==account->id) {
            trayAccount=0;
            if (!demo) RegDeleteKeyValueW(HKEY_CURRENT_USER,qb::reg,L"TrayAccount");
        }
        if (renderedAccount==account) renderedAccount=nullptr;
        if (selected[type]==account) selected[type]=nullptr;
        // Jobs write to their own Account. Keep it alive off-list and discard
        // the result instead of blocking the window or resurrecting the row.
        account->cancel=true;
        retiring.push_back(std::move(*it));
        accounts.erase(it);
        Account* replacement=nullptr;
        for (auto& item:accounts) {
            if (!selected[type] && item->profile.tab()==type) selected[type]=item.get();
            if (!replacement && providerKey(item->profile)==key) replacement=item.get();
        }
        if (!replacement) {
            preferredAlias.erase(key);
            int slot=pins.find(key);
            if (slot>=0) {
                pins.keys[slot].clear();
                fillVacancies();
                savePins();
            }
        }
        if (active) {
            if (temporary) return select(2);
            if (replacement) return showAccount(replacement,activeSlot);
            if (pinned(activeSlot)) return activateTab(activeSlot);
            for (int i=0;i<3;++i) if (pinned(i)) return activateTab(i);
            return select(2);
        }
        updateTray();
    }
    void manage(bool remove,int choice) {
        if (demo || !choice || (remove && size_t(choice)>accounts.size())) return;
        if (remove) {
            auto it=accounts.begin()+choice-1;
            if ((*it)->profile.imported) return;
            if ((*it)->profile.viewer()) return warn(L"插件账号由 Context Viewer 管理，可在设置中隐藏整个账号池。");
            auto question=L"从列表移除 "+displayTitle(it->get())+L"？\n"+(privacy?Str{}:(*it)->profile.home)+L"\n登录文件将保留。";
            if ((*it)->profile.extra()) {
                question=L"从列表移除 "+displayTitle(it->get())+L"？";
                if ((*it)->profile.reference.starts_with(L"vault:")) question+=L"\n同时删除 QuotaBar 为此账号保存的 Windows 凭据。";
            }
            if ((*it)->profile.google()) question+=L"\n如已启用 statusLine，请先在设置中移除回调。";
            if (MessageBoxW(hwnd,question.c_str(),L"QuotaBar",MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
            removeAccount(it->get());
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
            if (other.extra() || other.viewer() || other.google()!=google || login) continue;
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
        auto added=accounts.back().get();
        accounts.back()->start(false,int(accounts.size()-1),login);
        persist();
        showAccount(added,pins.destination(providerKey(added->profile),-1));
    }
    void updateTray() {
        render();
        Str tip=demo?L"QuotaBar · 离线演示":used?L"QuotaBar · 已用":L"QuotaBar · 剩余";
        auto active=byId(trayAccount);
        if (!active) active=current();
        else tip+=L" · 固定";
        qb::Usage activeUsage;
        auto describe=[&](Account* a) {
            if (a && a->profile.extra()) {
                if (a==active) activeUsage=a->bars(hideClaude);
                tip+=L"\n"+displayTitle(a)+(a->stale()?L" 已过期":L"")+(a->profile.imported?L"  快照 ":L"  ")+a->metricSummary(used,hideClaude,privacy);
                return;
            }
            if (!a || !a->usage()) return;
            tip+=L"\n"+displayTitle(a)+(a->stale()?L" 已过期":L"")+L"  ";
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
        RECT location{};
        auto dpi=trayRect(location)?dpiapi::ForPoint(qb::iconCenter(location)):GetDpiForWindow(hwnd);
        dynamicIcon=qb::trayMeter(activeUsage,used,dpi);
        icon.hIcon=dynamicIcon?dynamicIcon:original;
        wcsncpy_s(icon.szTip,tip.c_str(),_TRUNCATE);
        tray=(tray && Shell_NotifyIconW(NIM_MODIFY,&icon)) || Shell_NotifyIconW(NIM_ADD,&icon);
        if (previous) DestroyIcon(previous);
        if (winui) publish();
        if (!winui && !tray && !IsWindowVisible(hwnd)) show();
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
            identify(*a);
            a->viewerActive=entry.active;
            a->captured=entry.captured;
            a->staleAt=entry.staleAt;
            a->groups=std::move(entry.groups);
            a->received();
            if (renderedId && renderedId==entry.id) renderedAccount=a;
            if (keep && keep==entry.id) selected[1]=a;
        }
        if (!selected[1]) for (auto& a:accounts) if (a->profile.google()) { selected[1]=a.get(); break; }
        if (service==1 && temporary && !selected[1]) { temporary=false; service=2; }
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
                for (auto& a:accounts) if (a->profile.viewer()) a->failure=L"账号池读取失败";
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
    void refresh(bool manual=true,Account* only=nullptr) {
        if (!demo && (!only || only->profile.imported)) imports.start(true);
        if (!demo && viewerEnabled && (!only || only->profile.viewer())) {
            if (manual && viewer.bridge.ready() && viewer.stamp.primary && GetTickCount64()<viewer.allowedAt) {
                viewerMessage=L"主动刷新间隔为 60 秒，本次仅读取缓存。";
                clearMessageAt=GetTickCount64()+5000;
            }
            viewer.start(manual,true);
            if (viewer.requesting) viewerMessage=L"正在通过 Context Viewer 刷新账号池…";
        }
        int i=0;
        for (auto& a:accounts) {
            if ((!only || only==a.get()) && !a->profile.viewer()) a->start(demo,i);
            ++i;
        }
        render();
        if (winui) publish();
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
        const DWORD noBorder=0xFFFFFFFE; // DWMWA_COLOR_NONE
        DwmSetWindowAttribute(hwnd,34,&noBorder,sizeof noBorder);
        applyMaterial();
        icon.cbSize=sizeof icon;
        icon.hWnd=hwnd;
        icon.uID=1;
        icon.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
        original=image;
        if (!demo) {
            DWORD key=0,size=sizeof key;
            if (!RegGetValueW(HKEY_CURRENT_USER,qb::reg,L"Shortcut",RRF_RT_REG_DWORD,nullptr,&key,&size) && !bindKey(key))
                warn(L"全局快捷键被占用，请在设置中重新指定。");
        }
        icon.uCallbackMessage=trayMessage;
        updateTray();
        SetTimer(hwnd,tick,300,nullptr);
        refresh(false);
    }
    bool trayRect(RECT& r) const {
        NOTIFYICONIDENTIFIER id{sizeof id,hwnd,icon.uID};
        return SUCCEEDED(Shell_NotifyIconGetRect(&id,&r)) && !IsRectEmpty(&r);
    }
    void captureAnchor(bool click) {
        RECT r{};
        bool found=trayRect(r);
        POINT pt{};
        if ((click || !found) && GetCursorPos(&pt)) {
            int radius=MulDiv(12,dpiapi::ForPoint(pt),96);
            r=qb::clickedIcon(found?r:RECT{},pt,radius);
        }
        anchor=r;
        overflow=qb::overflowAt(qb::iconCenter(anchor));
    }
    void position(bool reveal=false) {
        auto center=qb::iconCenter(anchor);
        MONITORINFO mi{sizeof mi};
        if (!GetMonitorInfoW(MonitorFromPoint(center,MONITOR_DEFAULTTONEAREST),&mi)) return;
        const auto& work=mi.rcWork;
        const UINT scale=dpiapi::ForPoint(center);
        auto px=[scale](int dip){ return MulDiv(dip,scale,96); };
        const int gap=px(10);
        const int width=std::min<int>(px(panelWidth),work.right-work.left-2*gap);
        // Measure the complete column once, then let it scroll within the cap.
        Room room{&fonts,&content->layout->spec,width*96.f/scale,0};
        column->gutter=0;
        list->shrink=editor->shrink=true;
        float requested=content->Measure(room).h.size;
        list->shrink=editor->shrink=false;
        const int natural=int(std::ceil(requested*scale/96.f));
        auto placement=qb::placeTrayPanel(work,anchor,width,std::min(px(710),natural),scale,mi.rcMonitor,overflow);
        targetBox=placement.box;
        slide={placement.dx*10.f,placement.dy*10.f};
        const int height=targetBox.bottom-targetBox.top;
        if (height<natural) column->gutter=ScrollBar::kSize+2;
        if (Animations() && !reveal && IsWindowVisible(hwnd) && !closing)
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
            if (editor->visible) editor->opacity=page.value;
            else list->opacity=heading->opacity=page.value;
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
        if (capturing) { capturing=false; render(); }
        stayOpen=false;
        footer->setPinned(false);
        closing=true;
        if (editor->visible) form->key->reset();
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
    void applyMaterial() {
        if (!micaActive) micaActive=qb::legacyMaterial(hwnd,CurrentPalette().dark);
    }
    void ReloadTheme() override {
        Window::ReloadTheme();
        applyMaterial();
        for (auto menu:{&choices,&trayChoices}) {
            if (menu->Shown()) menu->Invalidate();
            if (menu->SubShown()) menu->sub->Invalidate();
        }
    }
    void show() {
        if (systemTheme && CurrentPalette().dark!=SystemUsesDarkTheme()) ReloadTheme();
        bool wasVisible=IsWindowVisible(hwnd);
        closing=false;
        if (!wasVisible) {
            reveal.Set(0);
            page.Set(1);
            editor->opacity=1;
            list->opacity=heading->opacity=1;
            switcher->select(activeSlot,false);
            for (auto m:meters) m->animateFrom(0);
        }
        if (Animations()) reveal.To(1);
        else reveal.Set(1);
        if (IsRectEmpty(&anchor) || !tray) captureAnchor(false);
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
        popup.Sub(shortName(displayName(selected[1]),142),[this](Menu& m){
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
        a->lastGood.clear();
        a->failure.clear();
        a->captured=0;
        a->fallback=nullptr;
        a->start(false,0);
        save();
    }
    enum class Mode { Tray, Settings, Switch, Add, Providers, CurrentAgy, About, Account, More };
    void catalog(Menu& m,int slot=-1) {
        m.Item(L"连接 CodexBar 报告…",{},L"JSON",[this]{command(30);});
        if (!imports.path.empty()) m.Item(L"断开报告连接",{},L"",[this]{command(31);});
        m.Separator();
        int index=0;
        for (const auto& spec:qb::services) {
            auto method=qb::kimi_desktop::provider(qb::utf16(spec.id))?L"Desktop / API":L"API";
            m.Item(qb::utf16(spec.name),{},method,[this,index,slot]{command(32,index,slot);});
            ++index;
        }
    }
    void accountChoices(Menu& listMenu,bool remove) {
        auto active=remove?nullptr:current();
        int removeIndex=0;
        for (size_t i=0;i<accounts.size();++i) {
            auto a=accounts[i].get();
            if (remove) {
                if (a->profile.viewer() || a->profile.imported) continue;
                listMenu.Item(shortName(displayName(a),156),{},a->profile.platform(),
                              [this,i]{ command(5,int(i+1)); });
            } else if (active && providerKey(a->profile)==providerKey(active->profile)) {
                auto name=displayName(a);
                if (a->viewerActive && name.starts_with(L"● ")) name.erase(0,2);
                listMenu.Check(shortName(name,132),active==a,
                    [this,a](bool){if (temporary) inspect(a); else showAccount(a,activeSlot);});
                double lowest=-1;
                Str detail=name;
                if (a->stale()) detail+=L" · 数据已过期";
                auto consider=[&](double value){if (value>=0 && (lowest<0 || value<lowest)) lowest=value;};
                if (a->profile.extra()) {
                    for (auto& m:a->data.metrics) if (a->visibleMetric(m,hideClaude)) consider(m.blocked?0:m.remaining);
                    detail+=L"\n"+a->metricSummary(false,hideClaude,privacy);
                } else for (auto& g:a->groups) if (qb::visibleGroup(g,hideClaude && a->profile.google())) {
                    detail+=L"\n"+wide(g.name)+L"  "+summary(g.usage,false);
                    g.usage.eachWindow([&](qb::Period,qb::WindowData w){consider(w.remaining);});
                }
                accountMeter(listMenu,lowest,detail,a->viewerActive);
                if (a==active && !a->profile.viewer() && !a->profile.imported) removeIndex=int(i+1);
            }
        }
        if (remove || demo || !active) return;
        listMenu.Separator();
        if (service==0) listMenu.Item(L"添加账号…",{},L"",[this]{command(4,1);});
        else if (service==1) listMenu.Sub(L"添加账号…",[this](Menu& m){addChoices(m);});
        else if (!active->profile.imported) {
            int index=0;
            for (auto& spec:qb::services) {
                if (active->profile.provider==qb::utf16(spec.id))
                    listMenu.Item(L"添加账号…",{},L"",[this,index]{command(32,index);});
                ++index;
            }
        }
        listMenu.Item(L"重命名…",{},L"",[this,active]{renameAccount(active);},!privacy);
        if (removeIndex) listMenu.Item(L"移除当前账号…",{},L"",[this,removeIndex]{command(5,removeIndex);});
        if (active->profile.imported)
            listMenu.Item(L"断开报告连接",{},L"",[this]{command(31);});
    }
    void providerChoices(Menu& listMenu,int slot) {
        for (auto& item:accounts) {
            auto a=item.get();
            auto key=providerKey(a->profile);
            if (preferredAccount(key)!=a) continue;
            int other=pins.find(key);
            auto& row=listMenu.Check(shortName(a->profile.platform(),180),other==slot,
                [this,slot,a](bool){showAccount(a,slot);});
            if (other>=0 && other!=slot) row.shortcut=L"与标签 "+std::to_wstring(other+1)+L" 交换";
        }
        for (int native:{0,1}) if (!selected[native]) {
            listMenu.Check(native?L"Antigravity":L"Codex",pins.keys[slot]==(native?L"antigravity":L"codex"),
                [this,native,slot](bool){
                    if (pins.assign(slot,native?L"antigravity":L"codex")) savePins();
                    select(native);
                }).shortcut=L"未添加";
        }
        if (!demo) {
            listMenu.Separator();
            listMenu.Sub(L"添加平台…",[this,slot](Menu& child){catalog(child,slot);});
        }
    }
    const wchar_t* addLabel() const {
        return service==0?L"添加 Codex 账号…":service==1?L"添加 Antigravity 账号…":service==3?L"添加平台…":L"添加账号…";
    }
    void addChoices(Menu& m) {
        if (service==3) return catalog(m);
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
        if (service==2) { m.Separator(); m.Sub(L"更多平台",[this](Menu& child){catalog(child);}); }
    }
    void settingsChoices(Menu& m,bool trayMenu) {
        if (trayMenu) {
            m.Item(L"显示额度",{},L"",[this]{ command(1); });
            m.Item(L"立即刷新",glyph::kRefresh,L"F5",[this]{ command(2); });
            tokensAction(m);
            m.Separator();
        }
        m.Check(L"隐私模式",privacy,[this](bool){command(43);});
        m.Check(L"紧凑模式",compact,[this](bool){command(44);});
        m.Item(L"全局快捷键…",{},keyName(),[this]{command(45);},!demo);
        m.Sub(L"托盘显示账号",[this](Menu& child){
            child.Check(L"跟随面板",!trayAccount,[this](bool){pinTray(0);});
            if (!accounts.empty()) child.Separator();
            for (auto& item:accounts) {
                auto id=item->id;
                child.Check(shortName(displayName(item.get()),136),id==trayAccount,
                    [this,id](bool){pinTray(id);}).shortcut=shortName(item->profile.platform(),120);
            }
        });
        m.Check(L"显示已用额度",used,[this](bool){ command(6); });
        m.Check(L"显示具体重置时间",clockTime,[this](bool){ command(7); });
        m.Sub(L"外观",[this](Menu& child){
            child.Check(L"跟随系统",systemTheme,[this](bool){command(8,0);});
            child.Check(L"浅色",!systemTheme && !manualDark,[this](bool){command(8,1);});
            child.Check(L"深色",!systemTheme && manualDark,[this](bool){command(8,2);});
        }).shortcut=systemTheme?L"跟随系统":manualDark?L"深色":L"浅色";
        m.Separator();
        m.Check(L"悬停时高亮额度卡片",list->highlight,[this](bool){command(40);});
        m.Check(L"统计本地费用和 Token",localCosts,[this](bool){command(41);}).shortcut=L"Codex";
        m.Sub(L"每周工作天数",[this](Menu& child){
            for (int d:{0,4,5,6,7})
                child.Check(d?std::to_wstring(d)+L" 天":Str(L"自动 · 优先使用历史用量"),workdays==d,
                            [this,d](bool){command(42,d);});
        });
        m.Separator();
        m.Check(L"隐藏 Claude 额度",hideClaude,[this](bool){ command(9); }).shortcut=L"Antigravity";
        agyMenu(m);
        const bool removable=!demo && std::any_of(accounts.begin(),accounts.end(),
            [](auto& a){return !a->profile.viewer() && !a->profile.imported;});
        if (demo) m.Item(addLabel(),{},L"",nullptr,false);
        else if (service==0) {
            m.Item(addLabel(),{},L"",[this]{command(4,1);});
            if (std::none_of(accounts.begin(),accounts.end(),[](auto& a){
                    return a->profile.tab()==0 && a->profile.home.empty();
                }))
                m.Item(L"恢复 Codex 默认目录",{},L"",[this]{command(4,3);});
        } else m.Sub(addLabel(),[this](Menu& child){addChoices(child);});
        if (service<2 && !demo) m.Sub(L"更多平台",[this](Menu& child){catalog(child);});
        if (removable) m.Sub(L"移除账号",[this](Menu& child){accountChoices(child,true);});
        else m.Item(L"移除账号",{},L"",nullptr,false);
        if (trayMenu) {
            m.Separator();
            m.Item(L"退出 QuotaBar",glyph::kPower,L"",[this]{ command(3); });
        }
    }
    void menu(Mode mode,MenuSource source={}) {
        if (menuOpen) return;
        if (mode==Mode::Add && service==0 && !demo) return command(4,1);
        if (mode==Mode::About || mode==Mode::CurrentAgy || (mode==Mode::Add && demo)) {
            menuOpen=true;
            if (mode==Mode::About) warn(L"QuotaBar 0.5.14  ·  Windows x64\n\n每 5 分钟刷新额度。\n界面参考 CodexBar，部分服务图标采用其 MIT 许可资源。");
            else if (demo) warn(L"演示模式仅显示模拟账号。正常启动 QuotaBar 即可添加账号。");
            else manage(false,4);
            menuOpen=false;
            if (tray && !stayOpen && GetForegroundWindow()!=hwnd) dismiss();
            return;
        }
        const bool fromTray=mode==Mode::Tray;
        auto& fly=fromTray?trayChoices:choices;
        Menu::Anchor at;
        at.rightAligned=true;
        if (fromTray) {
            if (IsRectEmpty(&anchor)) captureAnchor(true);
            if (IsWindowVisible(hwnd)) hideNow();
            fly.trayIcon=anchor;
            at.at=at.flip=qb::iconCenter(anchor);
        } else {
            fly.sourceRow=ScreenBox(source.widget);
            auto point=qb::iconCenter(fly.sourceRow);
            // Use the release event, even if the cursor has moved while the
            // menu is being built. Touch and pen report client DIPs too.
            if (source.pointer) {
                POINT click{std::lround(lastClickPoint.x*scale()),std::lround(lastClickPoint.y*scale())};
                if (ClientToScreen(hwnd,&click) && PtInRect(&fly.sourceRow,click)) point=click;
            }
            at.at=at.flip=point;
        }
        fly.overflow=overflow;
        menuOpen=true;
        fly.onClose=[this] { menuOpen=false; };
        int slot=activeSlot;
        for (int i=0;i<3;++i) if (source.widget==tabs[order[i]]) slot=i;
        fly.present(*this,at,[this,mode,fromTray,slot](Menu& m){
            if (mode==Mode::Switch) accountChoices(m,false);
            else if (mode==Mode::Providers) providerChoices(m,slot);
            else if (mode==Mode::Add) addChoices(m);
            else if (mode==Mode::Account) rowMenu(m);
            else if (mode==Mode::More) moreMenu(m);
            else settingsChoices(m,fromTray);
        });
        if (!fly.Shown()) { menuOpen=false; return; }
        if (mode==Mode::Switch || mode==Mode::Providers)
            for (int i=0;i<int(fly.rows.size());++i)
                if (fly.rows[i].checked) { fly.MoveHighlight(i); break; }
    }
    void command(int id,int choice=0,int slot=-1) {
        menuOpen=true;
        if (id==1) {
            if (winui) sendHost("show");
            else show();
        }
        if (id==2) refresh();
        if (id==3) { menuOpen=false; quit(); return; }
        if (id==4 || id==5) {
            if (closing || !IsWindowVisible(hwnd)) show();
            manage(id==5,choice);
        }
        if (id>=10 && id<=16) agyAction(id);
        if (!demo && id>=30 && id<=32) {
            if (closing || !IsWindowVisible(hwnd)) show();
            if (id==32) addService(qb::services[choice],slot);
            else manageReport(id==31);
        }
        if (id==21) viewerPermission();
        if (id==22) {
            viewer.start(false,true);
            if (!viewer.requesting) {
                viewerMessage=L"仅读取 Context Viewer 本地快照";
                clearMessageAt=GetTickCount64()+5000;
            }
        }
        if (id==45) {
            if (closing || !IsWindowVisible(hwnd)) show();
            capturing=true;
            updateTray();
        }
        if (id==6 || id==7 || id==8 || id==9 || id==20 || (id>=40 && id<=44)) {
            if (id==6) used=!used;
            else if (id==7) {clockTime=!clockTime;list->resetOverrides.clear();}
            else if (id==43) privacy=!privacy;
            else if (id==44) { compact=!compact; expanded=false; }
            else if (id==9) hideClaude=!hideClaude;
            else if (id==40) list->highlight=!list->highlight;
            else if (id==42) workdays=choice;
            else if (id==41) {
                localCosts=!localCosts;
                for (auto& a:accounts) if (a->profile.tab()==0) {
                    if (localCosts) a->readCosts(demo);
                    else { a->costs={}; if (!a->scanning.joinable()) a->scanner={}; }
                }
            }
            else if (id==20) {
                if (viewer.worker.joinable()) { warn(L"账号池正在更新，请稍后再试。"); menuOpen=false; return; }
                viewerEnabled=!viewerEnabled;
                viewerMessage.clear();
                if (viewerEnabled) viewer.start(false,true);
                else syncViewer({});
            }
            else {
                systemTheme=choice==0;
                manualDark=choice==2;
                Theme(systemTheme?ThemeMode::Auto:manualDark?ThemeMode::Dark:ThemeMode::Light);
                ReloadTheme();
            }
            DWORD flags=DWORD(used)|(DWORD(clockTime)<<1)|(DWORD(systemTheme)<<2)|(DWORD(!viewerEnabled)<<3)|(DWORD(hideClaude)<<4)|
                        (DWORD(!localCosts)<<6)|(DWORD(list->highlight)<<7)|(DWORD(workdays)<<8)|
                        (DWORD(!systemTheme)<<11)|(DWORD(manualDark)<<12)|(DWORD(compact)<<13)|(DWORD(privacy)<<14);
            if (!demo && RegSetKeyValueW(HKEY_CURRENT_USER,qb::reg,L"Display",REG_DWORD,&flags,sizeof flags))
                warn(L"无法保存显示设置，本次选择仅对当前运行有效");
            updateTray();
        }
        menuOpen=false;
    }
    void quit() { quitting=true; Close(); }
    void OnCancel() override { if (editor->visible) closeEditor(); else if (temporary) select(2); else Close(); }
    void OnDefaultAction() override { if (editor->visible) saveService(); }
    void OnClosed() override {
        if (shortcut) UnregisterHotKey(hwnd,hotkeyId);
        choices.Shut(); trayChoices.Shut();
        Shell_NotifyIconW(NIM_DELETE,&icon);
        if (dynamicIcon) DestroyIcon(dynamicIcon);
    }
    bool OnAppMessage(UINT m,WPARAM w,LPARAM l) override {
        if (m==WM_SHOWWINDOW && !w && onHoverMoved) onHoverMoved(hovered,nullptr);
        if (m==openAccountMessage) {inspect(byId(w));return true;}
        if (m==expandMessage) {expanded=!expanded;updateTray();return true;}
        if (m==retryMessage) {if (service!=2 && current()) refresh(true,current());return true;}
        if (m==WM_HOTKEY && w==WPARAM(hotkeyId) && !capturing) {
            choices.Close(); trayChoices.Close();
            if (winui) { sendHost("toggle"); return true; }
            if (!closing && IsWindowVisible(hwnd)) dismiss();
            else { captureAnchor(false); show(); }
            return true;
        }
        if (m==WM_THEMECHANGED || m==WM_SYSCOLORCHANGE || m==WM_DISPLAYCHANGE) {
            ReloadTheme();
            if (tray) updateTray();
        }
        if (!editor->visible && m==WM_KEYDOWN && (w==VK_LEFT || w==VK_RIGHT)) {
            activateTab((activeSlot+(w==VK_RIGHT?1:3))%4);
            return true;
        }
        if (m==WM_KEYDOWN && w==VK_F5) { refresh(); return true; }
        if (m==WM_CLOSE && !quitting && tray) { dismiss(); return true; }
        if (m==WM_ACTIVATE && LOWORD(w)==WA_INACTIVE && tray && !stayOpen && !menuOpen && !closing && IsWindowVisible(hwnd)) {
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
            if (winui) {
                readHost();
                if (quitting) return true;
            }
            if (closing && !Visible()) hideNow();
            auto now=GetTickCount64();
            std::erase_if(retiring,[](auto& a){
                return (!a->worker.joinable() || a->done) && (!a->scanning.joinable() || a->scanned);
            });
            int i=0;
            bool changed=pollViewer(now);
            changed|=pollTokens(now);
            changed|=pollImports();
            for (auto& a:accounts) {
                if (a->profile.viewer() || a->profile.imported) continue;
                if (a->done) {
                    a->apply();
                    if (!demo && a->failure.empty()) a->recordPace();
                    if (localCosts) a->readCosts(demo);
                    changed=true;
                }
                changed|=a->applyCosts(localCosts);
                if (now>=a->next && !a->worker.joinable()) a->start(demo,i);
                else if (!demo && a->snapshotChanged(now)) a->start(false,i,false,true);

                ++i;
            }
            if (changed) updateTray();
            else refreshState();
            if (now>=redraw) {
                if (winui && !changed) publish();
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
        // Capture before closing a menu or changing focus hides the flyout.
        if (l==WM_LBUTTONUP || l==WM_RBUTTONUP) captureAnchor(true);
        if (l==WM_LBUTTONUP) {
            choices.Close(); trayChoices.Close();
            if (winui) { sendHost("toggle"); return true; }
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
    bool host=command==L"--winui" || command==L"--winui --demo";
    bool demo=command==L"--demo" || command==L"--winui --demo";
    if (host && (GetFileType(GetStdHandle(STD_INPUT_HANDLE))!=FILE_TYPE_PIPE ||
                 GetFileType(GetStdHandle(STD_OUTPUT_HANDLE))!=FILE_TYPE_PIPE)) return 1;
    HANDLE lock=CreateMutexW(nullptr,FALSE,demo?L"Local\\QuotaBar.Demo":L"Local\\QuotaBar.Live");
    if (!lock || GetLastError()==ERROR_ALREADY_EXISTS) return 0;
    HICON image=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1));
    int code=1;
    {
        Panel panel;
        panel.winui=host;
        panel.demo=demo;
        panel.build();
        if (panel.Create(panelWidth,200,false,image)) {
            panel.start(image);
            if (demo && !host) panel.show();
            code=panel.Run();
        }
    }
    CloseHandle(lock);
    return code;
}
