#pragma once
#include "fetch.h"
#include "snapshot.h"
#include <atomic>
#include <shobjidl.h>
#include <map>
#include <cwchar>
namespace qb {
using Str=std::wstring;
enum class Source { Auto, Cli, StatusLine };
struct Profile {
    Str home, exe;
    Source source=Source::Auto;
    Str viewerLabel;
    Str provider,alias,reference,display;
    bool imported=false;
    bool extra() const { return !provider.empty(); }
    int tab() const { return extra()?3:int(google()); }
    Str platform() const { return extra()?(display.empty()?provider:display):google()?L"Antigravity":L"Codex"; }
    bool viewer() const { return !viewerLabel.empty(); }
    bool google() const { return viewer() || !exe.empty(); }
    Str name() const { return extra()?alias:viewer()?viewerLabel:home.empty()?(google()?L"当前登录":L"默认"):home.substr(home.find_last_of(L"\\/")+1); }
    Str title() const { return platform()+L"   /   "+name(); }
};
inline bool local(const Str& path) {
    return path.size()>3 && path[1]==L':' && path[2]==L'\\' &&
        GetDriveTypeW(path.substr(0,3).c_str())==DRIVE_FIXED;
}
inline bool fileExists(const Str& path) {
    auto attr=GetFileAttributesW(path.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr&FILE_ATTRIBUTE_DIRECTORY);
}
inline bool agyLogin(const Str& home) {
    auto base=home+L"\\.gemini\\antigravity-cli\\antigravity-oauth-token";
    return fileExists(base) || fileExists(base+L"-unified");
}
inline bool agyExe(const Str& path) {
    return local(path) && !_wcsicmp(path.c_str()+path.find_last_of(L'\\')+1,L"agy.exe") && fileExists(path);
}
inline Str pick(HWND hwnd,bool folder,const wchar_t* title,bool report=false) {
    IFileOpenDialog* dlg=nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg)))) return {};
    DWORD flags=0;
    dlg->GetOptions(&flags);
    dlg->SetOptions(flags|FOS_FORCEFILESYSTEM|FOS_DONTADDTORECENT|FOS_NOCHANGEDIR|
                    (folder?FOS_PICKFOLDERS:FOS_FILEMUSTEXIST));
    dlg->SetTitle(title);
    COMDLG_FILTERSPEC filter{L"Antigravity CLI",L"agy.exe"};
    if (report) filter={L"CodexBar JSON",L"*.json"};
    if (!folder) dlg->SetFileTypes(1,&filter);
    Str path;
    IShellItem* item=nullptr;
    if (SUCCEEDED(dlg->Show(hwnd)) && SUCCEEDED(dlg->GetResult(&item))) {
        PWSTR name=nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&name))) {
            path=name;
            CoTaskMemFree(name);
        }
        item->Release();
    }
    dlg->Release();
    return path;
}
// Existing home|exe records default to Auto. Empty HOME uses the native CLI session.
inline constexpr auto reg=L"Software\\QuotaBar";
inline std::vector<Profile> loadProfiles() {
    std::vector<Profile> profiles;
    std::vector<wchar_t> buf(65537);
    DWORD bytes=DWORD((buf.size()-1)*sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER,reg,L"Profiles",RRF_RT_REG_MULTI_SZ,nullptr,buf.data(),&bytes))
        return {Profile{}};
    for (size_t i=0;i<buf.size() && buf[i];) {
        Str line(buf.data()+i);
        i+=line.size()+1;
        auto pos=line.find(L'|');
        if (pos==Str::npos) continue;
        if (line.starts_with(L"@")) {
            auto second=line.find(L'|',pos+1);
            if (pos<2 || second==Str::npos || second==pos+1) continue;
            Profile p;
            p.provider=line.substr(1,pos-1);
            p.alias=line.substr(pos+1,second-pos-1);
            p.reference=line.substr(second+1);
            // A demo entry has no authorization source and cannot be queried.
            if (!p.reference.empty() && p.reference.find(L'|')==Str::npos) profiles.push_back(std::move(p));
            continue;
        }
        Profile p{line.substr(0,pos),line.substr(pos+1)};
        auto option=p.exe.find(L'|');
        if (option!=Str::npos) {
            auto mode=p.exe.substr(option+1);
            p.source=mode==L"cli"?Source::Cli:mode==L"statusLine"?Source::StatusLine:Source::Auto;
            p.exe.resize(option);
        }
        if (p.home.empty() || local(p.home))
            profiles.push_back(p);
    }
    return profiles;
}
inline bool saveProfiles(const std::vector<Profile>& profiles) {
    Str data;
    for (auto& p:profiles) {
        if (p.viewer() || p.imported) continue;
        if ((p.extra() && p.reference.empty()) || (!p.home.empty() && !local(p.home))) return false;
        if (p.extra()) {
            data+=L"@"+p.provider+L"|"+p.alias+L"|"+p.reference;
            data.push_back(0);
            continue;
        }
        data+=p.home+L"|"+p.exe;
        if (p.google() && p.source!=Source::Auto) data+=p.source==Source::Cli?L"|cli":L"|statusLine";
        data.push_back(0);
    }
    if (data.empty()) data.push_back(0);
    if (data.size()>=65535) return false;
    return !RegSetKeyValueW(HKEY_CURRENT_USER,reg,L"Profiles",REG_MULTI_SZ,data.c_str(),DWORD((data.size()+1)*2));
}
struct Handle {
    HANDLE h=nullptr;
    Handle()=default;
    Handle(const Handle&)=delete;
    ~Handle() { close(); }
    void close() { if (h && h!=INVALID_HANDLE_VALUE) CloseHandle(h); h=nullptr; }
};
}
