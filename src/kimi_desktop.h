#pragma once
#include "profile.h"
#include <string_view>

namespace qb::kimi_desktop {
inline constexpr wchar_t reference[]=L"kimi-desktop";
inline bool provider(const Str& id) { return id==L"kimi" || id==L"kimi-intl"; }

inline Str home() {
    Str dir=env(L"KIMI_CODE_HOME");
    if (dir.empty()) {
        dir=env(L"USERPROFILE");
        if (dir.empty()) return {};
        dir+=L"\\.kimi-code";
    }
    std::replace(dir.begin(),dir.end(),L'/',L'\\');
    return local(dir)?dir:Str{};
}
inline Str credentials(const Str& dir) {
    return dir.empty()?Str{}:dir+L"\\credentials\\kimi-code.json";
}
inline Str executable() {
    auto app=env(L"LOCALAPPDATA");
    return local(app)?app+L"\\Programs\\Kimi Code\\Kimi Code.exe":Str{};
}
inline bool installed(const Str& dir) {
    return fileExists(executable()) ||
           (!dir.empty() && fileExists(dir+L"\\logs\\kimi-code-desktop.log"));
}

// Both the Desktop backend and standalone tools can use the same home.
// Only accept the managed provider and file mapping written by Desktop.
// Never take a URL or a credential filename from an arbitrary provider.
enum class Region { None, China, Global };
inline Region managedRegion(std::string_view config) {
    using namespace std::literals;
    auto trim=[](std::string_view s) {
        auto i=s.find_first_not_of(" \t\r");
        return i==s.npos?std::string_view{}:s.substr(i,s.find_last_not_of(" \t\r")-i+1);
    };
    if (config.starts_with("\xef\xbb\xbf"sv)) config.remove_prefix(3);
    enum Section { Other, Account, OAuth } section=Other;
    Region region=Region::None;
    bool storage=false,key=false;
    while (!config.empty()) {
        auto end=config.find('\n');
        auto line=trim(config.substr(0,end));
        config.remove_prefix(end==config.npos?config.size():end+1);
        if (line.empty() || line.front()=='#') continue;
        if (line.front()=='[') {
            auto label=trim(line.substr(0,line.find('#')));
            if (label==R"([providers."managed:kimi-code"])" || label=="[providers.'managed:kimi-code']")
                section=Account;
            else if (label==R"([providers."managed:kimi-code".oauth])" || label=="[providers.'managed:kimi-code'.oauth]")
                section=OAuth;
            else section=Other;
            continue;
        }
        if (section==Other) continue;
        auto eq=line.find('=');
        if (eq==line.npos) continue;
        auto name=trim(line.substr(0,eq));
        if (section==Account?name!="base_url":name!="key" && name!="storage") continue;
        auto value=trim(line.substr(eq+1));
        if (value.empty() || (value.front()!='"' && value.front()!='\'')) return Region::None;
        auto close=value.find(value.front(),1);
        if (close==value.npos) return Region::None;
        auto rest=trim(value.substr(close+1));
        if (!rest.empty() && rest.front()!='#') return Region::None;
        value=value.substr(1,close-1);
        if (name=="base_url") {
            if (region!=Region::None) return Region::None;
            if (value.ends_with('/')) value.remove_suffix(1);
            if (value=="https://api.kimi.com/coding/v1") region=Region::China;
            else if (value=="https://api.kimi.ai/coding/v1") region=Region::Global;
            else return Region::None;
        } else if (name=="storage") {
            if (storage || value!="file") return Region::None;
            storage=true;
        } else {
            if (key || value!="oauth/kimi-code") return Region::None;
            key=true;
        }
    }
    return storage && key?region:Region::None;
}

// Secret clears its entire buffer, including unused OAuth fields.
inline size_t readFile(const Str& path,Secret& storage) {
    if (path.empty()) return 0;
    Handle file;
    file.h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,
                       OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (file.h==INVALID_HANDLE_VALUE || GetFileType(file.h)!=FILE_TYPE_DISK) return 0;
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file.h,&info) || info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)
        || info.nFileSizeHigh || !info.nFileSizeLow || info.nFileSizeLow>1048576) return 0;
    storage.file.resize(info.nFileSizeLow+YYJSON_PADDING_SIZE);
    DWORD n=0;
    return ReadFile(file.h,storage.file.data(),info.nFileSizeLow,&n,nullptr) && n==info.nFileSizeLow?n:0;
}
inline const wchar_t* check(const Str& id,const Str& dir) {
    if (!provider(id) || dir.empty() || !installed(dir)) return L"请先打开 Kimi Code Desktop 并登录";
    if (!env(L"KIMI_CODE_BASE_URL").empty() || !env(L"KIMI_CODE_OAUTH_HOST").empty() ||
        !env(L"KIMI_OAUTH_HOST").empty())
        return L"检测到自定义 Kimi 服务地址，请改用对应地区的 API 密钥";
    Secret config;
    auto n=readFile(dir+L"\\config.toml",config);
    auto region=n?managedRegion({config.file.data(),n}):Region::None;
    if (region==Region::None) return L"未找到受支持的 Kimi Code Desktop 登录配置，请打开桌面端登录";
    if ((id==L"kimi")!=(region==Region::China)) return L"地区与 Desktop 不一致，请选择对应的 Kimi Code 入口";
    return nullptr;
}
struct Instance {
    DWORD pid=0;
    unsigned short port=0;
};
inline Instance instance(std::string_view json) {
    auto doc=parse(json);
    auto root=yyjson_doc_get_root(doc.get());
    if (field(root,"product")!="kimi-code-desktop" || field(root,"host")!="127.0.0.1") return {};
    auto pid=yyjson_obj_get(root,"pid"),port=yyjson_obj_get(root,"port");
    if (!yyjson_is_uint(pid) || !yyjson_is_uint(port)) return {};
    auto p=yyjson_get_uint(pid),n=yyjson_get_uint(port);
    if (!p || p>MAXDWORD || !n || n>65535) return {};
    return {DWORD(p),static_cast<unsigned short>(n)};
}
std::string hostUsage(const Str& dir);

inline const wchar_t* load(const Str& id,Str& value) {
    value.clear();
    auto dir=home();
    if (auto error=check(id,dir)) return error;
    Secret storage;
    auto n=readFile(credentials(dir),storage);
    if (!n) return L"未找到 Kimi Code Desktop 登录，请打开桌面端登录后刷新";
    Doc doc(yyjson_read(storage.file.data(),n,YYJSON_READ_INSITU),yyjson_doc_free);
    auto root=yyjson_doc_get_root(doc.get());
    auto token=yyjson_obj_get(root,"access_token");
    auto expires=yyjson_obj_get(root,"expires_at");
    if (!yyjson_is_str(token) || !yyjson_is_int(expires) ||
        lower(field(root,"token_type"))!="bearer")
        return L"无法识别 Kimi Code Desktop 登录，请在桌面端重新登录";
    auto until=yyjson_get_sint(expires);
    if (until>=1000000000000LL) until/=1000;
    if (until<=std::time(nullptr) || until>32503680000LL)
        return L"访问令牌已过期，请启动 Kimi Code Desktop 或在桌面端查看用量后刷新";
    std::string_view access(yyjson_get_str(token),yyjson_get_len(token));
    if (!headerSafe(access)) return L"Kimi Code Desktop 登录无效，请重新登录";
    value.assign(access.begin(),access.end());
    return nullptr;
}
}
