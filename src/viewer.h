#pragma once
#include "accounts.h"
#include <thread>

namespace qb {
inline Str viewerDir() {
    auto path=env(L"AG_METER_STATE_DIR");
    if (path.empty()) {
        path=env(L"LOCALAPPDATA");
        if (path.empty()) return {};
        path+=L"\\AntigravityContextMeter";
    }
    return local(path)?path:L"";
}
struct ViewerPaths {
    Str state,side;
    ULONGLONG primary=0,secondary=0;
    bool operator==(const ViewerPaths&) const=default;
};
inline ViewerPaths viewerPaths() {
    auto base=viewerDir();
    if (base.empty()) return {};
    ViewerPaths paths;
    paths.state=base+L"\\accounts_state_v1.json";
    if (!fileExists(paths.state)) paths.state=base+L"\\accounts_v1.json";
    else paths.side=base+L"\\quota_intervals_v1.json";
    paths.primary=writeTime(paths.state);
    if (!paths.side.empty()) paths.secondary=writeTime(paths.side);
    if (!paths.primary) return {};
    return paths;
}
// The older monolithic file can also contain credentials. Parse in place, retain
// only the display fields, and wipe the backing storage before releasing it.
struct ViewerFile {
    std::vector<char> data;
    Doc doc{nullptr,yyjson_doc_free};
    ~ViewerFile() {
        doc.reset();
        if (!data.empty()) SecureZeroMemory(data.data(),data.size());
    }
    yyjson_val* read(const Str& path) {
        Handle file;
        file.h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        LARGE_INTEGER size{};
        if (file.h==INVALID_HANDLE_VALUE || GetFileType(file.h)!=FILE_TYPE_DISK ||
            !GetFileSizeEx(file.h,&size) || size.QuadPart<2 || size.QuadPart>32*1024*1024) return nullptr;
        data.resize(size.LowPart+YYJSON_PADDING_SIZE);
        DWORD n=0;
        if (!ReadFile(file.h,data.data(),size.LowPart,&n,nullptr) || n!=size.LowPart) return nullptr;
        doc.reset(yyjson_read(data.data(),n,YYJSON_READ_INSITU|YYJSON_READ_ALLOW_BOM));
        return yyjson_doc_get_root(doc.get());
    }
};
struct ViewerAccount {
    std::string label;
    uint64_t id=0;
    bool active=false;
    int64_t captured=0,staleAt=0;
    Groups groups;
};
inline int64_t unixMs(yyjson_val* obj,const char* key) {
    auto ms=number(yyjson_obj_get(obj,key));
    return ms>0 && ms<32503680000000.0?int64_t(ms/1000):0;
}
inline Groups viewerGroups(yyjson_val* snapshot) {
    Groups groups;
    size_t i,n;
    yyjson_val* pool;
    auto tier=lower(field(snapshot,"planTierKey"));
    yyjson_arr_foreach(yyjson_obj_get(snapshot,"pools"),i,n,pool) {
        if (groups.size()==64) break;
        if (yyjson_is_true(yyjson_obj_get(pool,"noPermission")) || field(pool,"status")=="no_permission") continue;
        auto name=field(pool,"title");
        if (name.empty()) name=field(pool,"poolKey");
        if (name.empty() || name.size()>160) name="Quota";
        Group g{family(name,field(pool,"description")),{}};
        bool blocked=false;
        auto add=[&](yyjson_val* b) {
            auto id=field(b,"bucketId");
            auto window=field(b,"windowKey");
            if (id.empty() && window.empty()) return;
            auto period=cadence(window.empty()?id:window);
            auto f=fraction(b);
            if (yyjson_is_true(yyjson_obj_get(b,"disabled"))) {
                if (period==Cadence::Five && f>=0) blocked=true;
                return;
            }
            auto reset=unixMs(b,"resetAtMs");
            if (!reset) reset=isoTime(field(b,"resetTimeIso"));
            if (!reset) reset=resetAt(b);
            addQuota(g,period,(window.empty()?id:window).substr(0,100),f,-1,reset);
        };
        auto buckets=yyjson_obj_get(pool,"buckets");
        size_t j,m;
        yyjson_val* b;
        yyjson_arr_foreach(buckets,j,m,b) add(b);
        if (!yyjson_arr_size(buckets)) {
            auto primary=yyjson_obj_get(pool,"primaryBucket");
            add(yyjson_is_obj(primary)?primary:pool);
        }
        g.weeklyBlocked=blocked && g.usage.week.remaining==0 && g.usage.five.remaining<0;
        if (g.usage.five.remaining<0 && g.usage.week.remaining<0 && g.details.empty()) continue;
        if (tier=="pro") g.usage.plan=L"Pro";
        if (tier=="ultra") g.usage.plan=L"Ultra";
        if (tier=="free") g.usage.plan=L"Free";
        groups.push_back(std::move(g));
    }
    orderGroups(groups);
    return groups;
}
using Pool=std::vector<ViewerAccount>;
inline std::optional<Pool> loadViewer(const ViewerPaths& paths) {
    if (!paths.primary) return Pool{};
    ViewerFile main,side;
    auto root=main.read(paths.state);
    auto accounts=yyjson_obj_get(root,"accounts");
    if (!yyjson_is_obj(accounts)) return {};
    auto extra=paths.secondary?side.read(paths.side):nullptr;
    if (paths.secondary && !extra) return {};
    auto snapshots=yyjson_obj_get(extra,"quotaSnapshotsByEmail");
    auto deleted=yyjson_obj_get(root,"deletedAccounts");
    auto active=lower(field(root,"activeAccountEmail"));
    Pool result;
    size_t i,n;
    yyjson_val *key,*account;
    yyjson_obj_foreach(accounts,i,n,key,account) {
        if (result.size()>=128) break;
        auto mail=lower(trimmed(field(account,"email")));
        if (mail.empty()) mail=lower(yyjson_get_str(key));
        auto at=mail.find('@');
        if (!at || at==mail.npos || mail.size()>320 || yyjson_obj_get(deleted,mail.c_str())) continue;
        ViewerAccount entry;
        entry.active=active==mail;
        entry.id=14695981039346656037ULL;
        for (unsigned char c:mail) entry.id=(entry.id^c)*1099511628211ULL;
        entry.label=mail.substr(0,std::min<size_t>(3,at))+"***"+(at>4?mail.substr(at-2,2):"")+mail.substr(at,36);
        std::replace(entry.label.begin(),entry.label.end(),'&','_');
        auto snap=yyjson_obj_get(snapshots,mail.c_str());
        if (!yyjson_is_obj(snap)) snap=yyjson_obj_get(account,"quotaSnapshot");
        entry.captured=unixMs(snap,"fetchedAtMs");
        if (!entry.captured) entry.captured=unixMs(account,"lastQuotaUpdatedAtMs");
        auto ttl=unixMs(snap,"staleThresholdMs");
        entry.staleAt=entry.captured+(ttl?ttl:300);
        if (yyjson_is_true(yyjson_obj_get(account,"suspended"))) entry.groups=failure(L"Context Viewer 已暂停该账号");
        else entry.groups=viewerGroups(snap);
        if (entry.groups.empty()) entry.groups=failure(L"暂无额度快照，请在 Context Viewer 中刷新");
        result.push_back(std::move(entry));
    }
    std::stable_partition(result.begin(),result.end(),[](auto& a){return a.active;});
    return result;
}
struct ViewerBridge {
    Str node,module;
    bool operator==(const ViewerBridge&) const=default;
    bool ready() const { return !node.empty() && !module.empty(); }
};
inline ViewerBridge viewerBridge() {
    auto base=viewerDir();
    if (base.empty()) return {};
    std::string raw;
    if (!readSmallFile(base+L"\\installation.json",raw)) return {};
    auto doc=parse(raw);
    auto cli=field(yyjson_doc_get_root(doc.get()),"cliPath");
    if (cli.empty() || cli.size()>32767 || cli.find('\0')!=cli.npos) return {};
    Str path(cli.size(),0);
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,cli.data(),int(cli.size()),path.data(),int(path.size()));
    path.resize(n);
    if (!local(path) || !path.ends_with(L"\\cli.js") || path.find_first_of(L"\"\r\n")!=path.npos) return {};
    path.resize(path.size()-6);
    path+=L"lib\\meter-accounts.js";
    auto dirs=env(L"PATH");
    wchar_t node[32768];
    auto len=SearchPathW(dirs.c_str(),L"node.exe",nullptr,32768,node,nullptr);
    if (!fileExists(path)) return {};
    if (len && len<32768 && local(node)) return {node,path};
    auto fallback=env(L"APPDATA")+L"\\fnm\\aliases\\default\\node.exe";
    return local(fallback) && fileExists(fallback)?ViewerBridge{fallback,path}:ViewerBridge{};
}
// Only invoke the installed plugin's manual action. It owns its login state,
// direct-query permission, rate limits, and writes to its own cache.
inline const wchar_t* refreshViewer(const ViewerBridge& bridge,const std::atomic<bool>& cancel) {
    if (!bridge.ready() || bridge!=viewerBridge()) return L"插件或 Node 路径已变化，请重新启用主动刷新。";
    auto block=environment(L"");
    if (block.empty()) return L"无法启动 Context Viewer";
    constexpr auto script=LR"JS((async()=>{
const api=require(process.argv[1]);
const mgr=api.createAccountsManager();
const r=await api.dispatchAccountsAction(mgr,{action:'refresh_quota',manual:true,concurrency:1});
const rows=Array.isArray(r.results)?r.results:[];
const blocked=rows.some(x=>x.blockedByPolicy||x.reason==='direct_query_disabled');
process.exit(blocked?11:r.partialOk?12:r.ok&&r.successCount>0?0:13);
})().catch(()=>process.exit(14)))JS";
    Str command=L"\""+bridge.node+L"\" -e \""+script+L"\" \""+bridge.module+L"\"";
    std::string ignored;
    DWORD code=1;
    runChild(bridge.node,command,viewerDir(),block,false,ignored,GetTickCount64()+120000,&cancel,&code);
    switch (code) {
        case 0: return L"Context Viewer 已完成额度核对";
        case 11: return L"插件未允许直查，请检查 Context Viewer 的备用账号直查设置。";
        case 12: return L"部分账号刷新失败，保留上次快照。请在插件中查看详情。";
        case 13: return L"插件未能更新额度，请检查登录和直查设置。";
        default: return L"插件调用失败或超时。请检查 Node 与 Context Viewer 版本。";
    }
}
struct ViewerReader {
    ViewerPaths stamp;
    ViewerBridge bridge;
    ULONGLONG next=0,allowedAt=0;
    std::thread worker;
    std::atomic<bool> done{false},cancel{false};
    std::optional<Pool> pending;
    bool requesting=false;
    const wchar_t* result=nullptr;
    ~ViewerReader() { cancel=true; if (worker.joinable()) worker.join(); }
    void start(bool manual=false,bool force=false) {
        if (worker.joinable()) return;
        auto now=GetTickCount64();
        if (!force && !manual && now<next) return;
        next=now+5000;
        auto paths=viewerPaths();
        if (stamp==paths && (!paths.primary || (!force && !manual))) return;
        requesting=manual && bridge.ready() && paths.primary && now>=allowedAt;
        if (requesting) allowedAt=now+60000;
        worker=std::thread([this,paths] {
            try {
                result=requesting?refreshViewer(bridge,cancel):nullptr;
                pending=loadViewer(paths);
            } catch (...) { pending.reset(); }
            done=true;
        });
        stamp=paths;
    }
};
}
