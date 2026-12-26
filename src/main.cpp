#include <micula/micula.h>
#include "accounts.h"
#include <shlwapi.h>
#include <thread>
#include <cwchar>

using namespace micula;
namespace {
constexpr UINT trayMessage=WM_APP+417;
constexpr UINT_PTR tick=0x5142;


std::wstring percent(double n) {
    if (n<0) return L"—";
    wchar_t s[24];
    swprintf(s,24,n==int(n)?L"%.0f%%":L"%.1f%%",n);
    return s;
}
std::wstring countdown(int64_t reset) {
    if (reset<=0 || reset>32503680000LL) return L"暂无重置时间";
    auto mins=(reset-std::time(nullptr)+59)/60;
    if (mins<=0) return L"待刷新确认";
    std::time_t t=reset;
    tm local{};
    if (localtime_s(&local,&t)) return L"暂无重置时间";
    wchar_t when[32];
    wcsftime(when,32,L"%m/%d %H:%M",&local);
    std::wstring left;
    if (mins>=1440) left=std::to_wstring(mins/1440)+L"天 ";
    if (mins>=60) left+=std::to_wstring(mins/60%24)+L"时 ";
    left+=std::to_wstring(mins%60)+L"分";
    return left+L"后重置  ·  "+when;
}
struct Meter {
    Card* card;
    Label* number;
    ProgressBar* bar;
    void build(View& win,const wchar_t* title) {
        card=win.Add(new Card(title,L"等待数据"));
        number=card->Set(new Label(L"—",TextRole::Subtitle));
        bar=win.Add(new ProgressBar());
    }
    void update(qb::WindowData w) {
        number->SetText(percent(w.remaining));
        card->SetDetail(w.remaining<0?L"暂无数据":countdown(w.reset));
        bar->value=float(std::max(0.0,w.remaining)/100);
        bar->Invalidate();
    }
};
using qb::Str;
Str wide(const std::string& s) {
    wchar_t text[180]{};
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.c_str(),-1,text,180);
    return text;
}
struct Account {
    qb::Profile profile;
    qb::Groups groups,pending;
    std::thread worker;
    std::atomic<bool> done{false};
    View* container=nullptr;
    Label* state=nullptr;
    std::vector<std::pair<Meter,Meter>> meters;
    ULONGLONG next=0;
    ~Account() { if (worker.joinable()) worker.join(); }
    void drawTimes() {
        for (size_t i=0;i<meters.size();++i) {
            meters[i].first.update(groups[i].usage.five);
            meters[i].second.update(groups[i].usage.week);
        }
    }
    bool compact=false;
    void render() {
        while (!container->children.empty()) container->Remove(container->children.back().get());
        meters.clear();
        for (auto& g:groups) {
            if (g.usage.error) {
                container->Add(new Label(g.usage.error))->secondary=true;
                continue;
            }
            if (compact) {
                Str text=wide(g.name);
                if (!text.empty()) text+=L"   ·   ";
                text+=L"5h  "+percent(g.usage.five.remaining)+L"      7d  "+percent(g.usage.week.remaining);
                container->Add(new Label(text,TextRole::Strong))->wrap=true;
                continue;
            }
            if (!g.name.empty()) container->Add(new Label(wide(g.name),TextRole::Strong));
            auto& pair=meters.emplace_back();
            pair.first.build(*container,L"5 小时");
            pair.second.build(*container,L"每周");
            pair.first.update(g.usage.five);
            pair.second.update(g.usage.week);
        }
        container->InvalidateLayout();
    }
    void start(bool demo,int index,bool login=false) {
        if (worker.joinable()) return;
        state->SetText(L"查询中…");
        done=false;
        worker=std::thread([this,demo,index,login] {
            try {
                if (demo) {
                    auto t=std::time(nullptr);
                    pending={{profile.google()?"Gemini Models":"",{{72.0-index*17,t+7260},{48.0+index*8,t+298800}}}};
                    if (profile.google()) pending.push_back({"Claude & GPT",{{25.0+index*10,t+600},{80,t+240000}}});
                } else if (profile.google()) pending=qb::queryAgy(profile,login);
                else pending={{"",qb::fetch(profile.home)}};
            } catch (...) { pending=qb::failure(L"查询失败，请稍后重试"); }
            done=true;
        });
    }
    void apply() {
        worker.join();
        done=false;
        groups=std::move(pending);
        next=GetTickCount64()+300000;
        SYSTEMTIME now;
        GetLocalTime(&now);
        wchar_t buf[48];
        swprintf(buf,48,L"%02d:%02d  ·  %ls",now.wHour,now.wMinute,
                 groups.front().usage.error?L"未获取额度":L"已更新");
        state->SetText(buf);
        render();
    }
};
struct Panel final : Window {
    bool compact=false;
    Button* density=nullptr;
    bool demo=false, quitting=false, tray=false;
    UINT taskbar=RegisterWindowMessageW(L"TaskbarCreated");
    NOTIFYICONDATAW icon{};
    ScrollView* list=nullptr;
    Label* status=nullptr;
    std::vector<std::unique_ptr<Account>> accounts;
    ULONGLONG redraw=0;
    const wchar_t* ClassName() const override { return L"QuotaBar.Panel"; }
    const wchar_t* Title() const override { return L"QuotaBar"; }
    void MinSize(int* w,int* h) const override { *w=580; *h=370; }
    void append(qb::Profile profile) {
        auto& a=accounts.emplace_back(std::make_unique<Account>());
        a->profile=std::move(profile);
        a->compact=compact;
        list->Add(new Heading(a->profile.title()));
        a->state=list->Add(new Label(L"等待查询",TextRole::Caption));
        a->state->secondary=true;
        a->container=list->Add(new View());
        auto layout=new StackLayout();
        layout->padX=0;
        a->container->SetLayout(layout);
    }
    void build() {
        auto stack=new StackLayout();
        stack->padX=16;
        stack->padY=10;
        SetLayout(stack);
        auto row=Add(new View());
        row->SetLayout(new RowLayout());
        row->Add(new Button(L"全部刷新",ButtonStyle::Accent,[this]{ refresh(); }));
        row->Add(new Button(L"添加账号",ButtonStyle::Standard,[this]{ manage(false); }))->enabled=!demo;
        row->Add(new Button(L"移除",ButtonStyle::Subtle,[this]{ manage(true); }))->enabled=!demo;
        density=row->Add(new Button(L"紧凑",ButtonStyle::Standard,[this]{
            compact=!compact;
            density->SetLabel(compact?L"详情":L"紧凑");
            for (auto& a:accounts) { a->compact=compact; a->render(); }
            list->ScrollTo(0,false);
        }));
        row->Add(new Button(L"退出",ButtonStyle::Subtle,[this]{ quit(); }));
        status=Add(new Label(L"剩余额度",TextRole::Caption));
        status->secondary=true;
        list=Add(new ScrollView());
        auto layout=new StackLayout();
        layout->padX=2;
        list->content->SetLayout(layout);
        if (demo) {
            append({L"Personal",L""}); append({L"Work",L""});
            append({L"Personal",L"demo"}); append({L"Work",L"demo"});
        } else for (auto& p:qb::loadProfiles()) append(p);
    }
    void save() {
        std::vector<qb::Profile> profiles;
        for (auto& a:accounts) profiles.push_back(a->profile);
        if (!qb::saveProfiles(profiles)) warn(L"未能保存账号路径，重启后将恢复原配置");
        updateTray();
    }
    void warn(const wchar_t* msg) { MessageBoxW(hwnd,msg,L"QuotaBar",MB_ICONINFORMATION); }
    void manage(bool remove) {
        if (demo) return;
        if (remove && accounts.empty()) return;
        HMENU menu=CreatePopupMenu();
        if (remove) {
            for (size_t i=0;i<accounts.size();++i)
                AppendMenuW(menu,MF_STRING,i+1,accounts[i]->profile.title().c_str());
        } else {
            AppendMenuW(menu,MF_STRING,1,L"Codex  ·  添加登录目录");
            AppendMenuW(menu,MF_STRING,2,L"Antigravity  ·  添加独立账号");
            AppendMenuW(menu,MF_STRING,3,L"Codex  ·  恢复默认目录");
        }
        POINT pos{};
        GetCursorPos(&pos);
        int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pos.x,pos.y,0,hwnd,nullptr);
        DestroyMenu(menu);
        if (!choice) return;
        if (remove) {
            auto it=accounts.begin()+choice-1;
            auto question=L"从列表移除 "+(*it)->profile.title()+L"？\n"+(*it)->profile.home+L"\n登录文件将保留。";
            if (MessageBoxW(hwnd,question.c_str(),L"QuotaBar",MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
            if ((*it)->worker.joinable()) return warn(L"该账号正在查询，请稍后移除");
            accounts.erase(it);
            auto base=size_t(choice-1)*3;
            for (int i=0;i<3;i++) list->content->Remove(list->content->children[base].get());
            list->InvalidateLayout();
            save();
            return;
        }
        qb::Profile p;
        if (choice!=3) {
            p.home=qb::pick(hwnd,true,choice==1?L"选择包含 auth.json 的 Codex 目录":L"选择独立 HOME（含 .gemini）或全新空目录");
            if (p.home.empty()) return;
            if (!qb::local(p.home)) return warn(L"请选择本机固定磁盘上的目录");
        }
        if (choice==1 && !qb::fileExists(p.home+L"\\auth.json")) return warn(L"该目录没有 auth.json");
        bool login=false;
        if (choice==2) {
            login=!qb::agyLogin(p.home);
            if (login && !PathIsDirectoryEmptyW(p.home.c_str())) return warn(L"没有找到独立登录，请为新账号选择一个空目录");
            for (auto& a:accounts) if (qb::agyExe(a->profile.exe)) { p.exe=a->profile.exe; break; }
            if (p.exe.empty()) p.exe=qb::pick(hwnd,false,L"选择你信任的官方 agy.exe");
            if (p.exe.empty()) return;
            if (!qb::agyExe(p.exe)) return warn(L"请选择本机的 agy.exe");
        }
        for (auto& a:accounts) {
            auto& other=a->profile;
            if (other.google()!=p.google()) continue;
            auto resolve=[](Str s) {
                if (s.empty()) s=qb::env(L"CODEX_HOME");
                if (s.empty()) s=qb::env(L"USERPROFILE")+L"\\.codex";
                return s;
            };
            if (!_wcsicmp(resolve(p.home).c_str(),resolve(other.home).c_str()))
                return warn(L"这个目录已经添加");
            if (!_wcsicmp(p.title().c_str(),other.title().c_str())) return warn(L"存在同名账号，请使用不同的目录名");
        }
        if (p.google()) {
            auto note=(login?Str(L"将启动 agy login，登录信息由官方 CLI 存储在独立目录。"):
                             Str(L"将调用 agy usage --json 查询此独立账号。"))+
                      L"\n请确认程序来源可信。\n"+p.exe+L"\n"+p.home;
            if (MessageBoxW(hwnd,note.c_str(),L"Antigravity",MB_OKCANCEL)!=IDOK) return;
        }
        append(p);
        list->InvalidateLayout();
        accounts.back()->start(false,int(accounts.size()-1),login);
        save();
    }
    void updateTray() {
        Str tip=L"QuotaBar";
        size_t ok=0;
        for (auto& a:accounts) {
            if (a->groups.empty() || a->groups.front().usage.error) continue;
            ++ok;
            auto& g=a->groups.front();
            tip+=L"\n"+a->profile.title()+L" "+wide(g.name)+L"  5h "+percent(g.usage.five.remaining)
                +L"  7d "+percent(g.usage.week.remaining);
        }
        status->SetText((demo?Str(L"离线演示"):Str(L"剩余额度"))+L"   ·   "+std::to_wstring(ok)+L"/"+
            std::to_wstring(accounts.size())+L" 个账号有数据   ·   每 5 分钟刷新");
        wcsncpy_s(icon.szTip,tip.c_str(),_TRUNCATE);
        tray=Shell_NotifyIconW(tray?NIM_MODIFY:NIM_ADD,&icon)!=FALSE;
        if (!tray) ShowWindow(hwnd,SW_RESTORE);
    }
    void refresh() {
        int i=0;
        for (auto& a:accounts) a->start(demo,i++);
    }
    void start(HICON image) {
        icon.cbSize=sizeof icon;
        icon.hWnd=hwnd;
        icon.uID=1;
        icon.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
        icon.hIcon=image;
        icon.uCallbackMessage=trayMessage;
        updateTray();
        SetTimer(hwnd,tick,300,nullptr);
        refresh();
    }
    void show() {
        ShowWindow(hwnd,SW_RESTORE);
        SetForegroundWindow(hwnd);
    }
    void quit() { quitting=true; Close(); }
    void OnCancel() override { Close(); }
    void OnClosed() override { Shell_NotifyIconW(NIM_DELETE,&icon); }
    bool OnAppMessage(UINT m,WPARAM w,LPARAM l) override {
        if (m==WM_CLOSE && !quitting && tray) { ShowWindow(hwnd,SW_HIDE); return true; }
        if (m==taskbar && taskbar && icon.hWnd) { tray=false; updateTray(); return true; }
        if (m==WM_TIMER && w==tick) {
            auto now=GetTickCount64();
            int i=0;
            for (auto& a:accounts) {
                if (a->done) { a->apply(); updateTray(); }
                if (now>=a->next && !a->worker.joinable()) a->start(demo,i);
                if (now>=redraw && IsWindowVisible(hwnd)) a->drawTimes();
                ++i;
            }
            if (now>=redraw) redraw=now+15000;
            return true;
        }
        if (m!=trayMessage) return false;
        if (l==WM_LBUTTONUP) {
            if (IsWindowVisible(hwnd) && !IsIconic(hwnd)) ShowWindow(hwnd,SW_HIDE);
            else show();
        }
        if (l==WM_RBUTTONUP) {
            POINT p{};
            GetCursorPos(&p);
            HMENU menu=CreatePopupMenu();
            AppendMenuW(menu,MF_STRING,1,L"显示额度");
            AppendMenuW(menu,MF_STRING,2,L"立即刷新");
            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            AppendMenuW(menu,MF_STRING,3,L"退出");
            SetForegroundWindow(hwnd);
            int id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,hwnd,nullptr);
            DestroyMenu(menu);
            PostMessageW(hwnd,WM_NULL,0,0);
            if (id==1) show();
            if (id==2) refresh();
            if (id==3) quit();
        }
        return true;
    }
};
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR args,int) {
    bool demo=wcscmp(args,L"--demo")==0;
    HANDLE lock=CreateMutexW(nullptr,FALSE,demo?L"Local\\QuotaBar.Demo":L"Local\\QuotaBar.Live");
    if (!lock || GetLastError()==ERROR_ALREADY_EXISTS) return 0;
    HICON image=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1));
    int code=1;
    {
        Panel panel;
        panel.demo=demo;
        panel.build();
        if (panel.Create(590,630,true,image)) {
            panel.start(image);
            code=panel.Run();
        }
    }
    CloseHandle(lock);
    return code;
}
