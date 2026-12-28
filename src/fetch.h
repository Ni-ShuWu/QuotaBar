#pragma once
#include "quota.h"
#include <windows.h>
#include <winhttp.h>
#include <ctime>
#include <vector>
namespace qb {
inline std::wstring env(const wchar_t* name) {
    DWORD n = GetEnvironmentVariableW(name,nullptr,0);
    if (!n) return {};
    std::wstring s(n,0);
    DWORD copied = GetEnvironmentVariableW(name,s.data(),n);
    if (copied >= n) return {};
    s.resize(copied);
    return s;
}
struct Secret {
    std::wstring headers;
    std::vector<char> file;
    std::string accountId;
    Subscription subscription{};
    ~Secret() {
        if (!file.empty()) SecureZeroMemory(file.data(),file.size());
        if (!headers.empty()) SecureZeroMemory(headers.data(),headers.size()*sizeof(wchar_t));
    }
    bool load(std::wstring home) {
        if (home.empty()) home = env(L"CODEX_HOME");
        if (home.empty()) {
            home = env(L"USERPROFILE");
            if (home.empty()) return false;
            home += L"\\.codex";
        }
        file.resize(1024*1024 + 1 + YYJSON_PADDING_SIZE);
        HANDLE h = CreateFileW((home+L"\\auth.json").c_str(), GENERIC_READ,
            FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        DWORD n=0;
        bool ok=ReadFile(h,file.data(),1024*1024+1,&n,nullptr);
        CloseHandle(h);
        if (!ok || !n || n > 1024*1024) return false;
        Doc doc(yyjson_read_opts(file.data(),n,YYJSON_READ_INSITU,nullptr,nullptr),yyjson_doc_free);
        auto tokens=yyjson_obj_get(yyjson_doc_get_root(doc.get()),"tokens");
        auto get=[&](const char* key) {
            auto v=yyjson_obj_get(tokens,key);
            return yyjson_is_str(v) ? std::string_view(yyjson_get_str(v),yyjson_get_len(v)) : std::string_view{};
        };
        auto token=get("access_token"), id=get("account_id");
        if (!headerSafe(token) || (!id.empty() && !headerSafe(id))) return false;
        accountId=canonicalAccountId(id);
        subscription=codexTokenSubscription(tokens);
        headers.reserve(token.size()+id.size()+100);
        headers=L"Authorization: Bearer ";
        headers.append(token.begin(),token.end());
        if (!id.empty()) {
            headers+=L"\r\nChatGPT-Account-Id: ";
            headers.append(id.begin(),id.end());
        }
        headers+=L"\r\nAccept: application/json\r\n";
        return true;
    }
};
// All endpoints are fixed by compiled provider descriptors. Never forward auth on redirects.
inline const wchar_t* request(const wchar_t* server,const wchar_t* path,const std::wstring& headers,
                              std::string& body,bool brief=false) {
    using Http = std::unique_ptr<void,decltype(&WinHttpCloseHandle)>;
    auto fail=L"连接失败，请检查网络后重试";
    Http session(WinHttpOpen(headers.find(L"User-Agent:")==std::wstring::npos?L"QuotaBar/0.5":nullptr,WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        nullptr,nullptr,0),WinHttpCloseHandle);
    if (!session || !WinHttpSetTimeouts(session.get(),brief?1500:5000,brief?1500:5000,
                                        brief?1500:8000,brief?3000:10000)) return fail;
    Http host(WinHttpConnect(session.get(),server,443,0),WinHttpCloseHandle);
    if (!host) return fail;
    Http req(WinHttpOpenRequest(host.get(),L"GET",path,
        nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE),WinHttpCloseHandle);
    DWORD flags=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES;
    if (!req || !WinHttpSetOption(req.get(),WINHTTP_OPTION_DISABLE_FEATURE,&flags,sizeof flags)) return fail;
    if (!WinHttpSendRequest(req.get(),headers.c_str(),DWORD(headers.size()),nullptr,0,0,0)) return fail;
    if (!WinHttpReceiveResponse(req.get(),nullptr)) return fail;
    DWORD code=0, size=sizeof code;
    if (!WinHttpQueryHeaders(req.get(),WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
                            nullptr,&code,&size,nullptr)) return fail;
    if (code==401) return L"授权无效或已过期，请检查登录或密钥";
    if (code==403) return L"访问受限 (403)，请检查账号或网络";
    if (code==429) return L"请求过于频繁，请稍后再试";
    if (code!=200) return L"暂时无法获取额度，请稍后重试";
    char buf[8192];
    for (;;) {
        DWORD n=0;
        if (!WinHttpReadData(req.get(),buf,sizeof buf,&n)) return fail;
        if (!n) return nullptr;
        if (body.size()+n>1024*1024) return fail;
        body.append(buf,n);
    }
}
inline Usage fetch(const std::wstring& home,std::string* accountId=nullptr) {
    if (accountId) accountId->clear();
    Secret auth;
    if (!auth.load(home)) return {{},{},L"未找到有效登录，请运行 codex login"};
    std::string body;
    if (auto error=request(L"chatgpt.com",L"/backend-api/wham/usage",auth.headers,body)) return {{},{},error};
    auto now=std::time(nullptr);
    auto usage=decode(body,now,auth.accountId);
    if (usage.error) return usage;
    if (accountId) *accountId=auth.accountId;
    if (usage.subscription || std::wstring_view(usage.plan)==L"Free") return usage;
    auto path=subscriptionPath(auth.accountId);
    if (path.empty()) return usage;

    // A Codex OAuth login may not have billing access. A denied or missing
    // subscription response should never invalidate the quota result.
    body.clear();
    std::wstring target(path.begin(),path.end());
    if (!request(L"chatgpt.com",target.c_str(),auth.headers,body,true))
        usage.subscription=decodeSubscription(body,auth.accountId);
    if (!usage.subscription && auth.subscription.activeUntil>now) usage.subscription=auth.subscription;
    return usage;
}
}
