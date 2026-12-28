#pragma once
#include "statusline.h"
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
inline ServiceData apiUsage(const Profile& p,Str& error) {
    auto spec=serviceFor(p.provider);
    if (!spec) { error=L"当前版本不支持该平台"; return {}; }
    Secret auth;
    {
        Token token;
        if (!token.load(p,*spec)) {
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
struct ServiceDialog {
    const ServiceSpec& spec;
    Profile profile;
    std::vector<Str> existing;
    static INT_PTR CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
        auto d=reinterpret_cast<ServiceDialog*>(GetWindowLongPtrW(w,DWLP_USER));
        if (msg==WM_INITDIALOG) {
            d=reinterpret_cast<ServiceDialog*>(lp);
            SetWindowLongPtrW(w,DWLP_USER,lp);
            d->profile.provider=utf16(d->spec.id);
            d->profile.display=utf16(d->spec.name);
            SetWindowTextW(w,(L"添加 "+d->profile.display+L" 账号").c_str());
            SetDlgItemTextW(w,201,(d->existing.empty()?Str(L"默认"):L"账号 "+std::to_wstring(d->existing.size()+1)).c_str());
            SendDlgItemMessageW(w,201,EM_SETLIMITTEXT,36,0);
            SendDlgItemMessageW(w,203,EM_SETLIMITTEXT,CRED_MAX_CREDENTIAL_BLOB_SIZE/sizeof(wchar_t),0);
            auto option=[&](const Str& s){ SendDlgItemMessageW(w,202,CB_ADDSTRING,0,(LPARAM)s.c_str()); };
            option(L"输入密钥或令牌");
            option(L"读取环境变量");
            if (d->profile.provider==L"claude") option(L"使用 Claude Code 本机登录");
            SendDlgItemMessageW(w,202,CB_SETCURSEL,d->profile.provider==L"claude"?2:0,0);
            SetDlgItemTextW(w,205,(L"仅向 https://"+utf16(d->spec.host)+L" 查询额度").c_str());
        } else if (!d || msg!=WM_COMMAND) return FALSE;
        int mode=int(SendDlgItemMessageW(w,202,CB_GETCURSEL,0,0));
        if (msg==WM_INITDIALOG || LOWORD(wp)==202) {
            EnableWindow(GetDlgItem(w,203),mode==0);
            Str hint=mode==1?L"从 "+utf16(d->spec.env)+L" 读取，修改后需重启应用。":
                mode==2?Str(L"只读 Claude Code 登录文件，不刷新或写回令牌。"):
                Str(L"保存在 Windows 凭据管理器。移除此账号时一并删除。");
            SetDlgItemTextW(w,204,hint.c_str());
            return TRUE;
        }
        if (LOWORD(wp)==IDCANCEL) { EndDialog(w,0); return TRUE; }
        if (LOWORD(wp)!=IDOK) return FALSE;
        auto warn=[&](const wchar_t* s){MessageBoxW(w,s,L"QuotaBar",MB_ICONINFORMATION);return TRUE;};
        wchar_t name[40]{};
        GetDlgItemTextW(w,201,name,40);
        auto& p=d->profile;
        p.alias=name;
        if (p.alias.find_first_not_of(L" \t")==Str::npos || p.alias.find_first_of(L"|\r\n")!=Str::npos)
            return warn(L"请输入有效的账号名称");
        for (auto& s:d->existing) if (!_wcsicmp(s.c_str(),name)) return warn(L"此平台已有同名账号，请更换名称");
        if (!mode) {
            Token token;
            token.value.resize(CRED_MAX_CREDENTIAL_BLOB_SIZE/sizeof(wchar_t)+1);
            int size=GetDlgItemTextW(w,203,token.value.data(),int(token.value.size()));
            token.value.resize(size);
            if (!token.valid()) return warn(L"请输入有效的密钥或令牌，不含空格和 Bearer 前缀。");
            if (!storeKey(p,token.value)) return warn(L"无法写入 Windows 凭据管理器。");
        } else p.reference=mode==1?L"env":L"claude";
        EndDialog(w,1);
        return TRUE;
    }
    bool open(HWND owner) {
        auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(200),owner,proc,(LPARAM)this);
        if (result==-1) MessageBoxW(owner,L"无法打开账号设置。",L"QuotaBar",MB_ICONERROR);
        return result==1;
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
