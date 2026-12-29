#pragma once
#include "accounts.h"
#include <thread>

namespace qb::tokens {
// Resolve an absolute path without probing the working directory or starting a CLI.
inline Str find() {
    auto home=env(L"USERPROFILE");
    auto dirs=env(L"PATH")+L";"+home+L"\\.bun\\bin;"+home+L"\\.local\\bin;"+home+L"\\.cargo\\bin;"+
              env(L"APPDATA")+L"\\npm;"+env(L"LOCALAPPDATA")+L"\\pnpm;";
    size_t end;
    for (size_t start=0;start<dirs.size();start=end+1) {
        end=dirs.find(L';',start);
        auto dir=dirs.substr(start,end-start);
        if (dir.size()>=2 && dir.front()==L'"' && dir.back()==L'"') dir=dir.substr(1,dir.size()-2);
        std::replace(dir.begin(),dir.end(),L'/',L'\\');
        if (dir.empty() || dir.find_first_of(L"\"\r\n")!=dir.npos) continue;
        if (dir.back()!=L'\\') dir+=L'\\';
        auto base=dir+L"tokens";
        if (!local(base)) continue;
        if (fileExists(base+L".exe")) return base+L".exe";
        // npm and pnpm create batch shims. Avoid cmd.exe variable expansion in the path.
        if (base.find(L'%')==base.npos && fileExists(base+L".cmd")) return base+L".cmd";
    }
    return {};
}

inline bool submit(const Str& path,const std::atomic<bool>& cancel) {
    if (path.empty() || !fileExists(path)) return false;
    Str exe=path,command=L"\""+path+L"\" submit";
    if (path.ends_with(L".cmd")) {
        wchar_t system[MAX_PATH];
        auto n=GetSystemDirectoryW(system,MAX_PATH);
        if (!n || n>=MAX_PATH) return false;
        exe=Str(system)+L"\\cmd.exe";
        command=L"\""+exe+L"\" /d /v:off /s /c \""+command+L"\"";
    }
    std::vector<wchar_t> inherit;
    std::string ignored;
    DWORD code=1;
    runChild(exe,command,path.substr(0,path.rfind(L'\\')),inherit,false,ignored,GetTickCount64()+300000,&cancel,&code);
    return code==0;
}

struct Submission {
    std::thread worker;
    std::atomic<bool> done=false,cancel=false;
    bool success=false;
    ~Submission() { cancel=true; if (busy()) worker.join(); }
    bool busy() const { return worker.joinable(); }
    void start(const Str& path) {
        if (busy()) return;
        worker=std::thread([this,path] {
            success=submit(path,cancel);
            done=true;
        });
    }
    std::optional<bool> poll() {
        if (!done) return {};
        worker.join();
        done=false;
        return success;
    }
};
}
