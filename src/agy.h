#pragma once
#include "quota.h"
#include <chrono>
#include <cstdio>
#include <vector>
#include <algorithm>
namespace qb {
struct Detail {
    std::string label;
    double value;
    bool amount;
    int64_t reset;
};
struct Group {
    std::string name;
    Usage usage;
    std::vector<Detail> details;
    bool weeklyBlocked=false;
};
using Groups=std::vector<Group>;
inline std::string field(yyjson_val* v,const char* k) {
    auto a=yyjson_obj_get(v,k);
    return yyjson_is_str(a)?std::string(yyjson_get_str(a),yyjson_get_len(a)):"";
}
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

inline std::string trimmed(std::string s) {
    auto p=s.find_first_not_of(" \r\n\t");
    return p==s.npos?"":s.substr(p,s.find_last_not_of(" \r\n\t")-p+1);
}
inline std::string lower(std::string s) {
    for (auto& ch:s) if (ch>='A' && ch<='Z') ch+=32;
    return s;
}
inline yyjson_val* prop(yyjson_val* v,const char* snake,const char* camel) {
    auto x=yyjson_obj_get(v,snake);
    return x?x:yyjson_obj_get(v,camel);
}
inline std::string label(yyjson_val* v,const char* snake,const char* camel,const char* fallback) {
    auto x=prop(v,snake,camel);
    auto s=trimmed(yyjson_is_str(x)?yyjson_get_str(x):field(v,fallback));
    return s.size()>160?"":s;
}
inline std::string thirdParty(std::string_view s) {
    bool claude=s.find("claude")!=s.npos;
    bool gpt=s.find("gpt")!=s.npos || s.find("openai")!=s.npos;
    return claude?(gpt?"Claude/GPT":"Claude"):(gpt?"GPT":"");
}
inline std::string family(std::string title,std::string description) {
    auto name=lower(title);
    if (name.find("gemini")!=name.npos && name.find_first_of("0123456789")==name.npos) return "Gemini";
    constexpr std::string_view prefix="models within this group:";
    auto text=lower(trimmed(description));
    if (text.starts_with(prefix)) {
        std::string_view roster=std::string_view(text).substr(prefix.size()), rest=roster;
        for (;;) {
            auto comma=rest.find(',');
            if (thirdParty(rest.substr(0,comma)).empty()) break;
            if (comma==rest.npos) return thirdParty(roster);
            rest.remove_prefix(comma+1);
        }
    }
    auto type=thirdParty(name);
    return type.empty()?title:type;
}
enum class Cadence { Other, Five, Week };
inline Cadence cadence(std::string key,std::string* base=nullptr) {
    key=lower(trimmed(key));
    std::replace(key.begin(),key.end(),'_','-');
    if (key.ends_with(" limit")) key.resize(key.size()-6);
    if (base) *base=key;
    for (std::string_view suffix:{"weekly","7d","604800s","session","5h","5hr","5-hour","five-hour",
                                  "five hour","five-hourly","18000s"}) {
        if (key==suffix || (key.size()>suffix.size() && key.ends_with(suffix) && key[key.size()-suffix.size()-1]=='-')) {
            if (base && key!=suffix) base->resize(key.size()-suffix.size()-1);
            return suffix=="weekly" || suffix=="7d" || suffix=="604800s"?Cadence::Week:Cadence::Five;
        }
    }
    return Cadence::Other;
}
inline double number(yyjson_val* val) {
    auto n=yyjson_get_num(val);
    return yyjson_is_num(val) && std::isfinite(n) && n>=0?n:-1;
}
inline double fraction(yyjson_val* b) {
    auto val=prop(b,"remaining_fraction","remainingFraction");
    if (!val) {
        auto r=yyjson_obj_get(b,"remaining");
        val=prop(r,"remaining_fraction","remainingFraction");
        if (!val && field(r,"case")=="remainingFraction") val=yyjson_obj_get(r,"value");
    }
    double n=number(val);
    return n<=1?n:-1;
}
inline int64_t resetAt(yyjson_val* b,int64_t observed=0) {
    auto t=prop(b,"reset_time","resetTime");
    auto absolute=yyjson_is_str(t)?isoTime(yyjson_get_str(t)):0;
    auto delay=number(prop(b,"reset_in_seconds","resetInSeconds"));
    return absolute?absolute:(observed>0 && delay>0 && delay<315360000?observed+int64_t(delay):0);
}
inline void constrain(WindowData& target,WindowData value) {
    if (value.remaining>=0 && (target.remaining<0 || value.remaining<target.remaining)) target=value;
}
// A combined Claude/GPT bucket has a single shared balance. A GPT-only
// bucket remains independent of the Claude display preference.
inline bool visibleGroup(const Group& group,bool hideClaude) {
    return !hideClaude || group.usage.error || lower(group.name).find("claude")==std::string::npos;
}
inline std::optional<Usage> visibleUsage(const Groups& groups,bool hideClaude) {
    std::optional<Usage> result;
    for (auto& g:groups) {
        if (!visibleGroup(g,hideClaude)) continue;
        if (!result) result=g.usage;
        else {
            constrain(result->five,g.usage.five);
            constrain(result->week,g.usage.week);
        }
    }
    return result;
}
inline void addQuota(Group& g,Cadence period,const std::string& title,double f,double amount,int64_t reset) {
    if (f<0 && amount<0) return;
    if (f<0 || period==Cadence::Other) {
        if (g.details.size()<64) g.details.push_back({title,f<0?amount:f*100,f<0,reset});
        return;
    }
    auto& w=period==Cadence::Five?g.usage.five:g.usage.week;
    // Keep distinct buckets visible even when they have the same cadence.
    if (w.remaining>=0 && g.details.size()<64)
        g.details.push_back({title,f*100,false,reset});
    else w={f*100,reset};
}
inline void orderGroups(Groups& groups) {
    auto rank=[](const Group& g) {
        return g.name=="Gemini"?0:g.name=="Claude/GPT" || g.name=="Claude" || g.name=="GPT"?1:2;
    };
    std::stable_sort(groups.begin(),groups.end(),[&](auto& a,auto& b){return rank(a)<rank(b);});
}
inline Groups decodeAgy(std::string_view raw) {
    auto doc=parse(raw);
    auto root=yyjson_doc_get_root(doc.get());
    auto cmd=yyjson_obj_get(root,"command");
    auto data=root;
    if (cmd) {
        if (field(root,"status")!="SUCCESS" || field(cmd,"name")!="usage") return {};
        data=yyjson_obj_get(cmd,"data");
    } else {
        if (yyjson_obj_get(root,"status")) return {};
        if (auto code=yyjson_obj_get(root,"code")) {
            auto v=lower(field(root,"code"));
            if (number(code)!=0 && v!="ok" && v!="success" && v!="0") return {};
        }
        for (auto key:{"response","summary","data"})
            if (auto nested=yyjson_obj_get(root,key)) { data=nested; break; }
    }
    Groups result;
    auto add=[&](yyjson_val* group) {
        if (result.size()>=64) return;
        Group g{family(label(group,"display_name","displayName","name"),field(group,"description")),{}};
        bool disabledFive=false;
        size_t i,n;
        yyjson_val* b;
        yyjson_arr_foreach(yyjson_obj_get(group,"buckets"),i,n,b) {
            auto id=label(b,"bucket_id","bucketId","id");
            auto title=label(b,"display_name","displayName","name");
            auto window=trimmed(field(b,"window"));
            if (id.empty() && window.empty()) continue;
            auto period=cadence(window.empty()?id:window);
            if (window.empty() && period==Cadence::Other) period=cadence(title);
            auto f=fraction(b);
            if (yyjson_is_true(yyjson_obj_get(b,"disabled"))) {
                if (period==Cadence::Five && f>=0) disabledFive=true;
                continue;
            }
            if (title.empty()) title=id.empty()?window.substr(0,100):id;
            addQuota(g,period,title,f,-1,resetAt(b));
        }
        g.weeklyBlocked=disabledFive && g.usage.week.remaining==0 && g.usage.five.remaining<0;
        if (g.usage.five.remaining<0 && g.usage.week.remaining<0 && g.details.empty()) return;
        if (g.name.empty()) g.name="Quota "+std::to_string(result.size()+1);
        result.push_back(std::move(g));
    };
    size_t i,n;
    yyjson_val* group;
    yyjson_arr_foreach(yyjson_obj_get(data,"groups"),i,n,group) add(group);
    if (!cmd) add(data);
    orderGroups(result);
    return result;
}
}
