#include <micula/micula.h>
#include "fetch.h"
#include <thread>
#include <cwchar>

using namespace micula;
namespace {
constexpr UINT trayMessage=WM_APP+417, fetched=WM_APP+418;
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
    void build(Window& win,const wchar_t* title) {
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
struct Panel final : Window {
    bool demo=false, quitting=false, tray=false;
    UINT taskbar=RegisterWindowMessageW(L"TaskbarCreated");
    NOTIFYICONDATAW icon{};
    Meter five{}, week{};
    Label* status=nullptr;
    Button* reload=nullptr;
    std::thread worker;
    qb::Usage data{}, pending{};
    ULONGLONG next=0, redraw=0;
    const wchar_t* ClassName() const override { return L"QuotaBar.Panel"; }
    const wchar_t* Title() const override { return L"QuotaBar"; }
    ~Panel() { if (worker.joinable()) worker.join(); }
    void build() {
        auto stack=new StackLayout();
        stack->padX=18;
        stack->padY=12;
        SetLayout(stack);
        Add(new Label(demo?L"Codex   /   演示数据":L"Codex   /   剩余额度",TextRole::Subtitle));
        five.build(*this,L"5 小时");
        week.build(*this,L"每周");
        status=Add(new Label(L"正在获取额度…",TextRole::Caption));
        status->secondary=true;
        auto actions=Add(new View());
        actions->SetLayout(new RowLayout());
        reload=actions->Add(new Button(L"刷新",ButtonStyle::Accent,[this]{ refresh(); }));
        actions->Add(new Button(L"退出",ButtonStyle::Subtle,[this]{ quit(); }));
    }
    void updateTray() {
        auto tip=L"QuotaBar"+std::wstring(demo?L" (演示)":L"")+L"   5h "+percent(data.five.remaining)
            +L"   7d "+percent(data.week.remaining);
        wcsncpy_s(icon.szTip,tip.c_str(),_TRUNCATE);
        tray=Shell_NotifyIconW(tray?NIM_MODIFY:NIM_ADD,&icon)!=FALSE;
        if (!tray) ShowWindow(hwnd,SW_RESTORE);
    }
    void start(HICON image) {
        icon.cbSize=sizeof icon;
        icon.hWnd=hwnd;
        icon.uID=1;
        icon.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
        icon.hIcon=image;
        icon.uCallbackMessage=trayMessage;
        updateTray();
        SetTimer(hwnd,tick,1000,nullptr);
        refresh();
    }
    void refresh() {
        if (worker.joinable()) return;
        reload->enabled=false;
        reload->Invalidate();
        status->SetText(L"正在获取额度…");
        if (demo) {
            auto now=std::time(nullptr);
            pending={{72,now+7260},{48,now+298800},nullptr};
            apply();
            return;
        }
        HWND target=hwnd;
        worker=std::thread([this,target] {
            try { pending=qb::fetch(); }
            catch (...) { pending={{},{},L"读取失败，请稍后重试"}; }
            PostMessageW(target,fetched,0,0);
        });
    }
    void apply() {
        if (worker.joinable()) worker.join();
        data=pending;
        next=GetTickCount64()+300000;
        reload->enabled=true;
        reload->Invalidate();
        five.update(data.five);
        week.update(data.week);
        updateTray();
        SYSTEMTIME now;
        GetLocalTime(&now);
        wchar_t stamp[64];
        swprintf(stamp,64,L"%02d:%02d 更新   ·   每 5 分钟自动刷新",now.wHour,now.wMinute);
        status->SetText(data.error?data.error:(demo?L"离线演示   ·   不读取账号":stamp));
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
        if (m==fetched) { if (worker.joinable()) apply(); return true; }
        if (m==WM_TIMER && w==tick) {
            auto now=GetTickCount64();
            if (now>=next && !worker.joinable()) refresh();
            if (now>=redraw && IsWindowVisible(hwnd)) {
                five.update(data.five); week.update(data.week);
                redraw=now+15000;
            }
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
        if (panel.Create(396,342,false,image)) {
            panel.start(image);
            code=panel.Run();
        }
    }
    CloseHandle(lock);
    return code;
}
