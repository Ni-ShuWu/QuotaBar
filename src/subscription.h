#pragma once
#include <yyjson.h>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

namespace qb {
inline int64_t isoTime(const std::string& s) {
    using namespace std::chrono;
    int y,m,d,h,min,sec,pos=0;
    if (std::sscanf(s.c_str(),"%4d-%2d-%2dT%2d:%2d:%2d%n",&y,&m,&d,&h,&min,&sec,&pos)!=6 ||
        pos!=19 || h<0 || h>=24 || min<0 || min>=60 || sec<0 || sec>=60) return 0;
    year_month_day date{year{y},month{unsigned(m)},day{unsigned(d)}};
    if (!date.ok()) return 0;
    size_t p=pos;
    if (s[p]=='.') { ++p; while(p<s.size() && s[p]>='0' && s[p]<='9') ++p; }
    int offset=0;
    if (s.substr(p)!="Z") {
        int oh,om;
        if (s.size()!=p+6 || (s[p]!='+' && s[p]!='-') ||
            std::sscanf(s.c_str()+p+1,"%2d:%2d",&oh,&om)!=2 ||
            oh<0 || oh>23 || om<0 || om>59) return 0;
        offset=(s[p]=='+'?1:-1)*(oh*60+om);
    }
    auto result=(sys_days{date}+hours{h}+minutes{min-offset}+seconds{sec}).time_since_epoch().count();
    return result>0?result:0;
}

struct Subscription {
    int64_t expiresAt=0, renewsAt=0, activeUntil=0;
    bool dateOnly=false; // A calendar date must retain its UTC day in every time zone.
    explicit operator bool() const { return expiresAt || renewsAt || activeUntil; }
};

inline std::string canonicalAccountId(std::string_view id) {
    if (id.size()!=36) return {};
    std::string canonical(id);
    for (size_t i=0;i<id.size();++i) {
        char c=id[i];
        if (i==8 || i==13 || i==18 || i==23) {
            if (c!='-') return {};
        } else if (c>='A' && c<='F') canonical[i]+=32;
        else if (!(c>='a' && c<='f') && !(c>='0' && c<='9')) return {};
    }
    return canonical=="00000000-0000-0000-0000-000000000000"?"":canonical;
}

inline std::string subscriptionPath(std::string_view accountId) {
    auto id=canonicalAccountId(accountId);
    return id.empty()?"":"/backend-api/subscriptions?account_id="+id;
}

namespace sub_detail {
inline std::string_view str(yyjson_val* v) {
    return yyjson_is_str(v)?std::string_view(yyjson_get_str(v),yyjson_get_len(v)):std::string_view{};
}
inline bool matches(yyjson_val* obj,std::string_view id) {
    for (auto key:{"account_id","accountId","accountID","chatgpt_account_id"}) {
        auto v=yyjson_obj_get(obj,key);
        if (v && canonicalAccountId(str(v))!=id) return false;
    }
    auto nested=yyjson_obj_get(yyjson_obj_get(obj,"account"),"id");
    return !nested || canonicalAccountId(str(nested))==id;
}
inline int64_t date(yyjson_val* value,bool& dateOnly) {
    auto text=str(value);
    if (text.size()<10 || text.size()>48) return 0;
    std::string s(text);
    if (s.size()==10) s+="T00:00:00Z";
    auto timestamp=isoTime(s);
    if (timestamp && text.size()==10) dateOnly=true;
    return timestamp;
}
inline Subscription active(yyjson_val* obj) {
    auto until=yyjson_obj_get(obj,"active_until");
    if (!until) until=yyjson_obj_get(obj,"activeUntil");
    auto renew=yyjson_obj_get(obj,"will_renew");
    if (!renew) renew=yyjson_obj_get(obj,"willRenew");
    if (!yyjson_is_bool(renew)) return {};
    Subscription result;
    auto end=date(until,result.dateOnly);
    if (yyjson_get_bool(renew)) result.renewsAt=end;
    else result.expiresAt=end;
    return result;
}
} // namespace sub_detail

inline Subscription decodeSubscription(std::string_view raw,std::string_view accountId) {
    auto id=canonicalAccountId(accountId);
    if (id.empty() || raw.empty() || raw.size()>1024*1024) return {};
    std::unique_ptr<yyjson_doc,decltype(&yyjson_doc_free)> doc(
        yyjson_read(raw.data(),raw.size(),0),yyjson_doc_free);
    auto root=yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root) || !sub_detail::matches(root,id)) return {};
    auto error=yyjson_obj_get(root,"error");
    if (error && !yyjson_is_null(error)) return {};
    return sub_detail::active(root);
}

// Display-only metadata from an already configured Codex login. Never use
// unverified JWT claims for authorization, choosing a workspace or building a URL.
inline Subscription codexTokenSubscription(yyjson_val* tokens) {
    using sub_detail::str;
    auto id=canonicalAccountId(str(yyjson_obj_get(tokens,"account_id")));
    auto jwt=str(yyjson_obj_get(tokens,"id_token"));
    if (id.empty() || jwt.size()>65536) return {};
    auto first=jwt.find('.'), last=jwt.rfind('.');
    if (!first || first==last || last==jwt.size()-1) return {};
    auto payload=jwt.substr(first+1,last-first-1);
    if (payload.empty() || payload.size()%4==1) return {};
    constexpr std::string_view alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string json;
    json.reserve(payload.size()+YYJSON_PADDING_SIZE);
    unsigned bits=0, used=0;
    for (char c:payload) {
        auto digit=alphabet.find(c);
        if (digit==alphabet.npos) return {};
        bits=(bits<<6)|unsigned(digit);
        used+=6;
        if (used>=8) {
            used-=8;
            json.push_back(char((bits>>used)&255));
        }
    }
    if ((bits&((1u<<used)-1))!=0) return {};
    auto size=json.size();
    json.resize(size+YYJSON_PADDING_SIZE);
    std::unique_ptr<yyjson_doc,decltype(&yyjson_doc_free)> doc(
        yyjson_read(json.data(),size,YYJSON_READ_INSITU),yyjson_doc_free);
    auto claims=yyjson_obj_get(yyjson_doc_get_root(doc.get()),"https://api.openai.com/auth");
    if (canonicalAccountId(str(yyjson_obj_get(claims,"chatgpt_account_id")))!=id) return {};
    Subscription result;
    result.activeUntil=sub_detail::date(yyjson_obj_get(claims,"chatgpt_subscription_active_until"),result.dateOnly);
    return result;
}

inline Subscription reportSubscription(yyjson_val* usage) {
    Subscription s;
    s.expiresAt=sub_detail::date(yyjson_obj_get(usage,"subscriptionExpiresAt"),s.dateOnly);
    s.renewsAt=sub_detail::date(yyjson_obj_get(usage,"subscriptionRenewsAt"),s.dateOnly);
    if (s.expiresAt && s.renewsAt) return {}; // Ambiguous billing state.
    if (yyjson_is_true(yyjson_obj_get(usage,s.renewsAt?"subscriptionRenewsAtIsDateOnly":"subscriptionExpiresAtIsDateOnly")))
        s.dateOnly=true;
    return s;
}
} // namespace qb
