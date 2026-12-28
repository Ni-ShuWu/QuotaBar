#pragma once
#include "statusline.h"
#include "kimi_desktop.h"
#include "services.h"
#include "codexbar.h"
#include <wincred.h>
#include <thread>

namespace qb {
inline Str utf16(std::string_view value) {
    if (value.empty() || value.size()>65535) return {};
    Str s(value.size(),0);
    s.resize(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),s.data(),int(s.size())));
    return s;
}
inline const ServiceSpec* serviceFor(const Str& id) {
    for (auto& s:services) if (utf16(s.id)==id) return &s;
    return nullptr;
}
inline Str credentialName(const Profile& p) {
    return L"QuotaBar/"+p.provider+L"/"+p.reference;
}
inline void forgetKey(const Profile& p) {
    if (p.reference.starts_with(L"vault:"))
        CredDeleteW(credentialName(p).c_str(),CRED_TYPE_GENERIC,0);
}
inline bool storeKey(Profile& p,const Str& key) {
    GUID id{};
    wchar_t name[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,name,40)) return false;
    p.reference=Str(L"vault:")+name;
    auto target=credentialName(p);
    CREDENTIALW entry{};
    entry.Type=CRED_TYPE_GENERIC;
    entry.TargetName=target.data();
    entry.UserName=p.alias.data();
    entry.Persist=CRED_PERSIST_LOCAL_MACHINE;
    entry.CredentialBlobSize=DWORD(key.size()*sizeof(wchar_t));
    entry.CredentialBlob=(BYTE*)key.data();
    return CredWriteW(&entry,0)!=FALSE;
}
struct Token {
    Str value;
    ~Token() { if (!value.empty()) SecureZeroMemory(value.data(),value.size()*sizeof(wchar_t)); }
    bool valid() const {
        return !value.empty() && value.size()<=16384 &&
            std::all_of(value.begin(),value.end(),[](wchar_t c){return c>=33 && c<=126;});
    }
    bool load(const Profile& p,const ServiceSpec& spec) {
        if (p.reference==L"env") value=env(utf16(spec.env).c_str());
        else if (p.reference==L"claude" && p.provider==L"claude") {
            auto dir=env(L"CLAUDE_CONFIG_DIR");
            if (dir.empty()) dir=env(L"USERPROFILE")+L"\\.claude";
            if (!local(dir)) return false;
            Secret file;
            file.file.resize(1048577+YYJSON_PADDING_SIZE);
            Handle handle;
            handle.h=CreateFileW((dir+L"\\.credentials.json").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,
                                 nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
            DWORD n=0;
            if (handle.h==INVALID_HANDLE_VALUE || !ReadFile(handle.h,file.file.data(),1048577,&n,nullptr) || n>1048576) return false;
            Doc doc(yyjson_read(file.file.data(),n,YYJSON_READ_INSITU),yyjson_doc_free);
            auto oauth=yyjson_obj_get(yyjson_doc_get_root(doc.get()),"claudeAiOauth");
            auto token=yyjson_obj_get(oauth,"accessToken");
            if (!yyjson_is_str(token)) return false;
            value=utf16({yyjson_get_str(token),yyjson_get_len(token)});
        } else if (p.reference.starts_with(L"vault:")) {
            PCREDENTIALW entry=nullptr;
            if (!CredReadW(credentialName(p).c_str(),CRED_TYPE_GENERIC,0,&entry)) return false;
            if (entry->CredentialBlobSize) {
                value.assign((const wchar_t*)entry->CredentialBlob,entry->CredentialBlobSize/sizeof(wchar_t));
                SecureZeroMemory(entry->CredentialBlob,entry->CredentialBlobSize);
            }
            CredFree(entry);
        }
        return valid();
    }
};
inline ServiceData apiUsage(const Profile& p,Str& error,
                            decltype(&kimi_desktop::hostUsage) desktopQuery=kimi_desktop::hostUsage) {
    error.clear();
    auto spec=serviceFor(p.provider);
    if (!spec) { error=L"当前版本不支持该平台"; return {}; }
    Secret auth;
    {
        Token token;
        if (p.reference==kimi_desktop::reference) {
            const auto dir=kimi_desktop::home();
            if (auto reason=kimi_desktop::check(p.provider,dir)) {
                error=reason;
                return {};
            }
            // Ask Desktop first, even if its short-lived disk token has expired.
            // Fall back to the read-only file path for older or closed clients.
            auto reply=desktopQuery(dir);
            if (!reply.empty()) {
                auto data=decodeKimiDesktop(reply);
                if (!data.metrics.empty()) return data;
            }
            if (auto reason=kimi_desktop::load(p.provider,token.value)) {
                error=reply.empty()?reason:L"Kimi Code Desktop 未返回额度，请在桌面端检查登录和网络后刷新";
                return {};
            }
        } else if (!token.load(p,*spec)) {
            if (p.reference==L"env") error=L"请设置 "+utf16(spec->env)+L" 后重新启动 QuotaBar";
            else if (p.reference==L"claude") error=L"未找到有效的 Claude Code 登录，请登录后刷新";
            else error=L"无法读取 Windows 凭据，请重新添加该账号";
            return {};
        }
        auth.headers.reserve(token.value.size()+1024);
        auth.headers=utf16(spec->authPrefix);
        auth.headers+=token.value;
        auth.headers+=L"\r\nAccept: application/json\r\n";
        auth.headers+=utf16(spec->extraHeaders);
    }
    std::string body;
    if (auto reason=request(utf16(spec->host).c_str(),utf16(spec->path).c_str(),auth.headers,body)) {
        error=reason;
        return {};
    }
    return decodeService(spec->id,body);
}
enum class AuthMethod { Local, Key, Environment };
struct ServiceSetup {
    const ServiceSpec* spec=nullptr;
    Str provider;
    std::vector<Str> existing;
    bool local=false;
    AuthMethod method=AuthMethod::Key;
    bool kimi() const { return kimi_desktop::provider(provider); }
    bool taken(const Str& name) const {
        return std::any_of(existing.begin(),existing.end(),[&](const Str& x){return !_wcsicmp(x.c_str(),name.c_str());});
    }
    Str suggestion() const {
        if (method==AuthMethod::Local && kimi() && !taken(L"Desktop")) return L"Desktop";
        if (existing.empty()) return L"默认";
        size_t i=existing.size()+1;
        while (taken(L"账号 "+std::to_wstring(i))) ++i;
        return L"账号 "+std::to_wstring(i);
    }
    void init(const ServiceSpec& service,bool hasDesktop) {
        spec=&service;
        provider=utf16(service.id);
        local=provider==L"claude" || (kimi() && !hasDesktop);
        bool preferLocal=provider==L"claude";
        if (local && kimi()) {
            auto dir=kimi_desktop::home();
            preferLocal=!kimi_desktop::check(provider,dir) && fileExists(kimi_desktop::credentials(dir));
        }
        method=preferLocal?AuthMethod::Local:AuthMethod::Key;
    }
    const wchar_t* prepare(Profile& p,const Str& name,const Token& key) const {
        if (name.size()>36 || name.find_first_not_of(L" \t")==Str::npos || name.find_first_of(L"|\r\n")!=Str::npos)
            return L"请输入有效的账号名称";
        if (taken(name)) return L"此平台已有同名账号，请更换名称";
        p.provider=provider;
        p.display=utf16(spec->name);
        p.alias=name;
        if (method==AuthMethod::Key) {
            if (!key.valid() || key.value.size()>CRED_MAX_CREDENTIAL_BLOB_SIZE/sizeof(wchar_t))
                return L"请输入密钥或令牌，不含空格和 Bearer 前缀";
            if (!storeKey(p,key.value)) return L"无法写入 Windows 凭据管理器";
        } else if (method==AuthMethod::Environment) p.reference=L"env";
        else if (!local) return L"请选择可用的授权方式";
        else if (kimi()) {
            if (auto error=kimi_desktop::check(provider,kimi_desktop::home())) return error;
            p.reference=kimi_desktop::reference;
        } else p.reference=L"claude";
        return nullptr;
    }
};
struct ImportReader {
    Str path;
    ULONGLONG stamp=0,next=0;
    std::thread worker;
    std::atomic<bool> done{false};
    std::vector<ImportedService> pending;
    ~ImportReader() { if (worker.joinable()) worker.join(); }
    void start(bool force=false) {
        if (path.empty() || worker.joinable() || (!force && GetTickCount64()<next)) return;
        next=GetTickCount64()+5000;
        auto current=writeTime(path);
        if (!force && current==stamp) return;
        stamp=current;
        worker=std::thread([this] {
            pending.clear();
            try {
                Handle file;
                file.h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
                                   FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
                LARGE_INTEGER size{};
                if (file.h!=INVALID_HANDLE_VALUE && GetFileType(file.h)==FILE_TYPE_DISK && GetFileSizeEx(file.h,&size) &&
                    size.QuadPart>0 && size.QuadPart<=16*1024*1024) {
                    std::string raw(size.LowPart,0);
                    DWORD n=0;
                    if (ReadFile(file.h,raw.data(),size.LowPart,&n,nullptr) && n==size.LowPart) pending=decodeCodexBar(raw);
                }
            } catch (...) { pending.clear(); }
            done=true;
        });
    }
};
}
