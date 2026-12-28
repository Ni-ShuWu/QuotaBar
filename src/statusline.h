#pragma once
#include "profile.h"
#include <shlobj.h>

namespace qb {
inline Str agyRoot() {
    auto dir=env(L"APPDATA");
    if (dir.empty()) return {};
    return dir+L"\\QuotaBar\\Antigravity";
}
inline bool makeDir(const Str& dir) {
    if (dir.empty()) return false;
    auto rc=SHCreateDirectoryExW(nullptr,dir.c_str(),nullptr);
    return rc==ERROR_SUCCESS || rc==ERROR_ALREADY_EXISTS;
}
inline Str newHome() {
    auto dir=agyRoot();
    if (dir.empty() || !makeDir(dir+=L"\\Profiles")) return {};
    for (int i=1;i<=9999;i++) {
        auto home=dir+L"\\Account-"+(i<10?L"0":L"")+std::to_wstring(i);
        if (CreateDirectoryW(home.c_str(),nullptr)) return home;
        if (GetLastError()!=ERROR_ALREADY_EXISTS) break;
    }
    return {};
}
// Stable filename for a local profile, including previously imported HOME paths.
inline Str snapshotKey(const Profile& p) {
    if (p.home.empty()) return L"current";
    Str path=p.home;
    CharLowerBuffW(path.data(),DWORD(path.size()));
    unsigned long long key=14695981039346656037ULL;
    for (auto c:path) key=(key^c)*1099511628211ULL;
    wchar_t buf[17];
    swprintf(buf,17,L"%016llx",key);
    return buf;
}
inline Str snapshotPath(const Str& id) {
    auto root=agyRoot();
    if (root.empty() || (id!=L"current" && (id.size()!=16 || id.find_first_not_of(L"0123456789abcdef")!=Str::npos))) return {};
    return root+L"\\Snapshots\\"+id+L".json";
}
inline ULONGLONG writeTime(const Str& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&data)) return 0;
    return (ULONGLONG(data.ftLastWriteTime.dwHighDateTime)<<32)|data.ftLastWriteTime.dwLowDateTime;
}
inline bool readBounded(HANDLE h,std::string& data) {
    if (!h || h==INVALID_HANDLE_VALUE || GetFileType(h)==FILE_TYPE_CHAR) return false;
    char buf[8192];
    for (;;) {
        DWORD n=0;
        if (!ReadFile(h,buf,sizeof buf,&n,nullptr)) return GetLastError()==ERROR_BROKEN_PIPE;
        if (!n) return true;
        if (data.size()+n>1048576) return false;
        data.append(buf,n);
    }
}
inline bool readSmallFile(const Str& path,std::string& data) {
    Handle file;
    file.h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
                       FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    return file.h!=INVALID_HANDLE_VALUE && GetFileType(file.h)==FILE_TYPE_DISK && readBounded(file.h,data);
}
inline bool replaceFile(const Str& path,const std::string& data,bool existing) {
    if (data.empty() || data.size()>1048576 || !makeDir(path.substr(0,path.rfind(L'\\')))) return false;
    Str tmp=path+L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())+L".tmp";
    Handle f;
    f.h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (f.h==INVALID_HANDLE_VALUE) return false;
    DWORD n=0;
    bool ok=WriteFile(f.h,data.data(),DWORD(data.size()),&n,nullptr) && n==data.size();
    f.close();
    if (ok && (existing?ReplaceFileW(path.c_str(),tmp.c_str(),nullptr,0,nullptr,nullptr)
                       :MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH))) return true;
    DeleteFileW(tmp.c_str());
    return false;
}
inline Snapshot loadSnapshot(const Str& path) {
    std::string raw;
    if (path.empty() || !readSmallFile(path,raw)) return {};
    auto doc=parse(raw);
    return readQuota(yyjson_doc_get_root(doc.get()));
}
inline bool capture(const Str& id,std::string_view event,int64_t now) {
    auto path=snapshotPath(id);
    if (path.empty() || event.size()>1048576) return false;
    auto doc=parse(event);
    auto root=yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return false;
    auto next=readQuota(root,now);
    if (next.quota.empty()) return true;
    Handle lock;
    lock.h=CreateMutexW(nullptr,FALSE,(L"Local\\QuotaBar.Capture."+id).c_str());
    auto wait=WaitForSingleObject(lock.h,1500);
    if (wait!=WAIT_OBJECT_0 && wait!=WAIT_ABANDONED) return false;
    auto old=loadSnapshot(path);
    bool skip=old.captured>now || (old.quota==next.quota && now-old.captured<60);
    bool ok=skip || replaceFile(path,encodeSnapshot(next),fileExists(path));
    ReleaseMutex(lock.h);
    return ok;
}
inline constexpr auto callbackArg=L"--antigravity-statusline ";
inline int statusLineMain(const Str& id) {
    try {
        auto now=std::time(nullptr);
        std::string raw;
        return readBounded(GetStdHandle(STD_INPUT_HANDLE),raw) && capture(id,raw,now)?0:1;
    } catch (...) { return 1; }
}
inline Str settingsPath(const Profile& p) {
    auto home=p.home.empty()?env(L"USERPROFILE"):p.home;
    return home.empty()?L"":home+L"\\.gemini\\antigravity-cli\\settings.json";
}
inline std::string callbackCommand(const Profile& p,const Str& exe) {
    // cmd /c strips leading quotes in some command forms. @ keeps the executable quoted.
    if (exe.empty() || exe.find_first_of(L"\"%!\r\n")!=Str::npos) return {};
    auto cmd=L"@\""+exe+L"\" "+callbackArg+snapshotKey(p);
    auto n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,cmd.c_str(),-1,nullptr,0,nullptr,nullptr);
    if (!n) return {};
    std::string result(n,0);
    WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,cmd.c_str(),-1,result.data(),n,nullptr,nullptr);
    result.pop_back();
    return result;
}
inline const wchar_t* configureCallback(const Profile& p,const Str& exe,bool enable) {
    auto path=settingsPath(p);
    auto command=callbackCommand(p,exe);
    if (path.empty() || command.empty() || agyRoot().empty()) return L"无法使用此程序路径或用户目录，请检查 APPDATA 和程序路径。";
    auto stamp=writeTime(path);
    bool existing=fileExists(path);
    std::string raw;
    if (existing && !readSmallFile(path,raw)) return L"无法读取 CLI 设置，已保留原文件。";
    if (!existing) raw="{}";
    Doc source(yyjson_read(raw.data(),raw.size(),YYJSON_READ_NUMBER_AS_RAW|YYJSON_READ_ALLOW_BOM),yyjson_doc_free);
    auto root=yyjson_doc_get_root(source.get());
    if (!yyjson_is_obj(root)) return L"CLI 设置不是标准 JSON 对象，已保留原文件。";
    auto line=yyjson_obj_get(root,"statusLine");
    if (line && field(line,"command")!=command)
        return L"已有其他 statusLine 或路径已变更，未覆盖。请先在 CLI 设置中检查原回调。";
    if (!enable && !line) return L"此账号没有配置 statusLine。";
    Mutable doc(yyjson_doc_mut_copy(source.get(),nullptr),yyjson_mut_doc_free);
    auto d=doc.get();
    auto obj=yyjson_mut_doc_get_root(d);
    yyjson_mut_obj_remove_key(obj,"statusLine");
    if (enable) {
        auto hook=yyjson_mut_obj_add_obj(d,obj,"statusLine");
        yyjson_mut_obj_add_str(d,hook,"type","command");
        yyjson_mut_obj_add_str(d,hook,"command",command.c_str());
        yyjson_mut_obj_add_bool(d,hook,"enabled",true);
        yyjson_mut_obj_add_bool(d,hook,"stack_with_default",true);
    }
    auto result=serialize(d,YYJSON_WRITE_PRETTY_TWO_SPACES);
    if (stamp!=writeTime(path) || !replaceFile(path,result,existing)) return L"无法保存 CLI 设置，文件可能正在使用或已更改。";
    return nullptr;
}
}
