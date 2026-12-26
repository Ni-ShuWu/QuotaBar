#pragma once
#include "fetch.h"
#include "agy.h"
#include <shobjidl.h>
#include <map>
#include <cwchar>
namespace qb {
using Str=std::wstring;
struct Profile {
    Str home, exe;
    bool google() const { return !exe.empty(); }
    Str title() const {
        Str name=home.empty()?L"默认":home.substr(home.find_last_of(L"\\/")+1);
        return (google()?L"Antigravity   /   ":L"Codex   /   ")+name;
    }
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
inline Str pick(HWND hwnd,bool folder,const wchar_t* title) {
    IFileOpenDialog* dlg=nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg)))) return {};
    DWORD flags=0;
    dlg->GetOptions(&flags);
    dlg->SetOptions(flags|FOS_FORCEFILESYSTEM|FOS_DONTADDTORECENT|FOS_NOCHANGEDIR|
                    (folder?FOS_PICKFOLDERS:FOS_FILEMUSTEXIST));
    dlg->SetTitle(title);
    COMDLG_FILTERSPEC filter{L"Antigravity CLI",L"agy.exe"};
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
// Only folder names and the explicitly chosen CLI path are persisted.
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
        Profile p{line.substr(0,pos),line.substr(pos+1)};
        if ((!p.home.empty() && local(p.home)) || (!p.google() && p.home.empty()))
            profiles.push_back(p);
    }
    return profiles;
}
inline bool saveProfiles(const std::vector<Profile>& profiles) {
    Str data;
    for (auto& p:profiles) {
        data+=p.home+L"|"+p.exe;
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
struct CaseLess {
    bool operator()(const Str& a,const Str& b) const { return _wcsicmp(a.c_str(),b.c_str())<0; }
};
// Build an environment for this child only. The process-wide environment is never changed.
inline std::vector<wchar_t> environment(const Str& home) {
    std::map<Str,Str,CaseLess> vars;
    auto block=GetEnvironmentStringsW();
    if (!block) return {};
    for (auto p=block;*p;p+=wcslen(p)+1) {
        auto eq=wcschr(p,L'=');
        if (eq && eq!=p) vars[Str(p,size_t(eq-p))]=eq+1;
    }
    FreeEnvironmentStringsW(block);
    for (auto key:{L"GOOGLE_API_KEY",L"GEMINI_API_KEY",L"GOOGLE_APPLICATION_CREDENTIALS",L"ANTIGRAVITY_API_KEY",
                  L"ANTIGRAVITY_HOME",L"GEMINI_HOME",L"AGY_HOME",L"GOOGLE_CLOUD_PROJECT",L"CODEX_HOME",L"OPENAI_API_KEY"})
        vars.erase(key);
    vars[L"HOME"]=vars[L"USERPROFILE"]=home;
    vars[L"AGY_CLI_FORCE_FILE_TOKEN_STORAGE"]=L"1";
    vars[L"AGY_CLI_DISABLE_AUTO_UPDATE"]=L"true";
    std::vector<wchar_t> out;
    for (auto& [k,v]:vars) {
        auto entry=k+L"="+v;
        out.insert(out.end(),entry.c_str(),entry.c_str()+entry.size()+1);
    }
    out.push_back(0);
    return out;
}
inline Groups failure(const wchar_t* reason) { return {{"",{{},{},reason}}}; }
inline Groups queryAgy(const Profile& p,bool login=false) {
    if (!agyExe(p.exe)) return failure(L"找不到 agy.exe，请重新添加");
    if (!local(p.home) || (!login && !agyLogin(p.home)))
        return failure(L"独立登录不可用，不回退到默认账号");
    auto envBlock=environment(p.home);
    if (envBlock.empty()) return failure(L"无法建立独立环境");
    auto fail=failure(L"agy 查询失败，请检查版本和登录状态");
    Str command=L"\""+p.exe+(login?L"\" login":L"\" usage --json");
    PROCESS_INFORMATION pi{};
    STARTUPINFOEXW info{};
    info.StartupInfo.cb=login?sizeof(STARTUPINFOW):sizeof(info);
    DWORD flags=CREATE_UNICODE_ENVIRONMENT|(login?CREATE_NEW_CONSOLE:CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT);
    Handle reader,writer,sink;
    std::vector<unsigned char> attributes;
    if (!login) {
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
        if (!CreatePipe(&reader.h,&writer.h,&sa,0) || !SetHandleInformation(reader.h,HANDLE_FLAG_INHERIT,0)) return fail;
        sink.h=CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr);
        if (sink.h==INVALID_HANDLE_VALUE) return fail;
        info.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
        info.StartupInfo.hStdOutput=writer.h;
        info.StartupInfo.hStdInput=info.StartupInfo.hStdError=sink.h;
        SIZE_T size=0;
        InitializeProcThreadAttributeList(nullptr,1,0,&size);
        attributes.resize(size);
        info.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if (!InitializeProcThreadAttributeList(info.lpAttributeList,1,0,&size)) return fail;
    }
    HANDLE allowed[]={writer.h,sink.h};
    bool ready=login || UpdateProcThreadAttribute(info.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                                  allowed,sizeof allowed,nullptr,nullptr);
    bool ok=ready && CreateProcessW(p.exe.c_str(),command.data(),nullptr,nullptr,!login,flags,
                                   envBlock.data(),p.home.c_str(),&info.StartupInfo,&pi);
    if (!login) DeleteProcThreadAttributeList(info.lpAttributeList);
    if (!ok) return fail;
    CloseHandle(pi.hThread);
    Handle process;
    process.h=pi.hProcess;
    writer.close();
    if (login) return failure(L"请在官方 CLI 完成登录，然后刷新");
    std::string out;
    auto deadline=GetTickCount64()+25000;
    for (;;) {
        if (GetTickCount64()>deadline || out.size()>1024*1024) {
            TerminateProcess(process.h,1);
            return failure(L"agy 超时或输出过大");
        }
        DWORD bytes=0;
        if (PeekNamedPipe(reader.h,nullptr,0,nullptr,&bytes,nullptr) && bytes) {
            char buf[8192];
            DWORD n=0;
            if (!ReadFile(reader.h,buf,std::min<DWORD>(bytes,sizeof buf),&n,nullptr)) return fail;
            out.append(buf,n);
            continue;
        }
        if (WaitForSingleObject(process.h,25)==WAIT_OBJECT_0) {
            if (PeekNamedPipe(reader.h,nullptr,0,nullptr,&bytes,nullptr) && bytes) continue;
            break;
        }
    }
    DWORD code=1;
    if (!GetExitCodeProcess(process.h,&code) || code || !agyLogin(p.home)) return fail;
    auto groups=decodeAgy(out);
    return groups.empty()?failure(L"未识别到 5 小时或周额度"):groups;
}
}
