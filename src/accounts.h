#pragma once
#include "statusline.h"
namespace qb {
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
    vars.erase(L"CODEX_HOME");
    vars.erase(L"OPENAI_API_KEY");
    if (!home.empty()) {
        for (auto key:{L"GOOGLE_API_KEY",L"GEMINI_API_KEY",L"GOOGLE_APPLICATION_CREDENTIALS",L"ANTIGRAVITY_API_KEY",
                  L"ANTIGRAVITY_HOME",L"GEMINI_HOME",L"AGY_HOME",L"GOOGLE_CLOUD_PROJECT"})
            vars.erase(key);
        vars[L"HOME"]=vars[L"USERPROFILE"]=home;
        vars[L"AGY_CLI_FORCE_FILE_TOKEN_STORAGE"]=L"1";
    }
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

inline Str findAgy() {
    auto path=env(L"ANTIGRAVITY_CLI_PATH");
    if (!path.empty()) return agyExe(path)?path:L"";
    auto root=agyRoot();
    if (!root.empty() && agyExe(root+L"\\bin\\agy.exe")) return root+L"\\bin\\agy.exe";
    path=env(L"LOCALAPPDATA")+L"\\agy\\bin\\agy.exe";
    if (agyExe(path)) return path;
    path=env(L"USERPROFILE")+L"\\.local\\bin\\agy.exe";
    if (agyExe(path)) return path;
    auto dirs=env(L"PATH");
    wchar_t buffer[32768];
    auto len=SearchPathW(dirs.c_str(),L"agy.exe",nullptr,32768,buffer,nullptr);
    return len && len<32768 && agyExe(buffer)?buffer:L"";
}
inline bool supportedVersion(std::string text) {
    text=trimmed(text);
    if (text.size()>26 || text.find_first_not_of("0123456789.")!=text.npos) return false;
    int a,b,c,n=0;
    return std::sscanf(text.c_str(),"%8d.%8d.%8d%n",&a,&b,&c,&n)==3 && n==int(text.size()) &&
        (a>1 || (a==1 && (b>5 || (b==5 && c>=22))));
}
inline const wchar_t* runChild(const Str& exe,Str command,const Str& cwd,std::vector<wchar_t>& envBlock,
                              bool interactive,std::string& out,ULONGLONG deadline,
                              const std::atomic<bool>* cancel,DWORD* exitCode=nullptr) {
    auto fail=L"agy 查询失败，请在设置中打开 CLI 检查登录状态";
    PROCESS_INFORMATION pi{};
    STARTUPINFOEXW info{};
    info.StartupInfo.cb=interactive?sizeof(STARTUPINFOW):sizeof(info);
    DWORD flags=CREATE_UNICODE_ENVIRONMENT|(interactive?CREATE_NEW_CONSOLE:CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT);
    Handle reader,writer,sink;
    std::vector<unsigned char> attributes;
    if (!interactive) {
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
        if (!CreatePipe(&reader.h,&writer.h,&sa,0) || !SetHandleInformation(reader.h,HANDLE_FLAG_INHERIT,0)) return fail;
        sink.h=CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr);
        if (sink.h==INVALID_HANDLE_VALUE) return fail;
        info.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
        info.StartupInfo.hStdOutput=exitCode?sink.h:writer.h;
        info.StartupInfo.hStdInput=info.StartupInfo.hStdError=sink.h;
        SIZE_T size=0;
        InitializeProcThreadAttributeList(nullptr,1,0,&size);
        attributes.resize(size);
        info.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if (!InitializeProcThreadAttributeList(info.lpAttributeList,1,0,&size)) return fail;
    }
    HANDLE allowed[]={writer.h,sink.h};
    bool ready=interactive || UpdateProcThreadAttribute(info.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                                  allowed,sizeof allowed,nullptr,nullptr);
    bool ok=ready && CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,!interactive,flags,
                                   envBlock.empty()?nullptr:envBlock.data(),cwd.c_str(),&info.StartupInfo,&pi);
    if (!interactive) DeleteProcThreadAttributeList(info.lpAttributeList);
    if (!ok) return fail;
    CloseHandle(pi.hThread);
    Handle process;
    process.h=pi.hProcess;
    writer.close();
    if (interactive) return nullptr;
    Handle job;
    job.h=CreateJobObjectW(nullptr,nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job.h && SetInformationJobObject(job.h,JobObjectExtendedLimitInformation,&limits,sizeof limits))
        AssignProcessToJobObject(job.h,process.h);
    for (;;) {
        if ((cancel && *cancel) || GetTickCount64()>deadline || out.size()>1024*1024) {
            TerminateProcess(process.h,1);
            return L"agy 超时或输出过大";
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
    if (!GetExitCodeProcess(process.h,&code)) return fail;
    if (exitCode) *exitCode=code;
    if (code) return fail;
    return nullptr;
}
inline const wchar_t* runAgy(const Profile& p,const Str& args,bool interactive,std::string& out,
                             ULONGLONG deadline=0,const std::atomic<bool>* cancel=nullptr) {
    if (!agyExe(p.exe)) return L"找不到 agy.exe，请重新添加";
    if (!p.home.empty() && (!local(p.home) || (!interactive && !agyLogin(p.home))))
        return L"独立账号尚未登录，请在设置中登录后刷新";
    auto cwd=agyRoot();
    if (cwd.empty() || !makeDir(cwd+=L"\\Work\\"+snapshotKey(p))) return L"无法创建 APPDATA 下的工作目录";
    auto envBlock=environment(p.home);
    if (envBlock.empty()) return L"无法建立 CLI 环境";
    Str command=L"\""+p.exe+L"\" "+args;
    return runChild(p.exe,command,cwd,envBlock,interactive,out,deadline,cancel);
}
inline const wchar_t* openAgy(const Profile& p,bool login) {
    std::string ignored;
    return runAgy(p,login?L"login":L"",true,ignored);
}
inline Groups queryAgy(const Profile& p,const std::atomic<bool>* cancel=nullptr) {
    std::string version,out;
    auto start=GetTickCount64();
    if (auto error=runAgy(p,L"--version",false,version,start+3000,cancel)) return failure(error);
    if (!supportedVersion(version)) return failure(L"请升级官方 agy 至 1.5.22 或更高版本");
    if (auto error=runAgy(p,L"usage --json",false,out,start+90000,cancel)) return failure(error);
    if (!p.home.empty() && !agyLogin(p.home)) return failure(L"独立登录已失效");
    auto groups=decodeAgy(out);
    return groups.empty()?failure(L"agy 未返回可识别的额度"):groups;
}
struct Report {
    Groups groups;
    int64_t captured=0;
    const wchar_t* fallback=nullptr;
};
inline Report fetchAgy(const Profile& p,const std::atomic<bool>* cancel=nullptr) {
    const wchar_t* error=nullptr;
    if (p.source!=Source::StatusLine) {
        auto groups=queryAgy(p,cancel);
        error=groups.front().usage.error;
        if (!error || p.source==Source::Cli) return {std::move(groups)};
    }
    auto snapshot=loadSnapshot(snapshotPath(snapshotKey(p)));
    if (!snapshot.quota.empty()) return {snapshot.groups(),snapshot.captured,error};
    return {failure(error?error:L"等待 statusLine 额度。请在设置中启用回调并重新打开 agy。")};
}
}
