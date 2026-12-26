#pragma once
#include "quota.h"
#include <chrono>
#include <cstdio>
#include <vector>
#include <algorithm>
namespace qb {
struct Group {
    std::string name;
    Usage usage;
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
    return (sys_days{date}+hours{h}+minutes{min-offset}+seconds{sec}).time_since_epoch().count();
}
inline Groups decodeAgy(std::string_view raw) {
    auto doc=parse(raw);
    auto root=yyjson_doc_get_root(doc.get());
    auto cmd=yyjson_obj_get(root,"command");
    if (!field(cmd,"name").empty() && field(cmd,"name")!="usage") return {};
    auto data=yyjson_obj_get(cmd,"data");
    if (!data) data=yyjson_obj_get(root,"data");
    if (!data) data=root;
    Groups result;
    auto add=[&](yyjson_val* group) {
        Group g{field(group,"name"),{}};
        auto buckets=yyjson_obj_get(group,"buckets");
        size_t i,n;
        yyjson_val* b;
        yyjson_arr_foreach(buckets,i,n,b) {
            auto frac=yyjson_obj_get(b,"remaining_fraction");
            if (!frac) frac=yyjson_obj_get(b,"remainingFraction");
            auto f=yyjson_get_num(frac);
            if (!yyjson_is_num(frac) || !(f>=0 && f<=1)) continue;
            auto key=field(b,"window");
            auto id=field(b,"id");
            if (key.empty()) key=field(b,"id");
            for (auto& c:key) if (c>='A' && c<='Z') c+=32;
            auto reset=field(b,"reset_time");
            if (reset.empty()) reset=field(b,"resetTime");
            WindowData value{100*f,isoTime(reset)};
            if (key=="weekly" || key=="7d" || key=="604800s" || key.ends_with("-weekly") || id.ends_with("-weekly"))
                g.usage.week=value;
            else if (key=="5h" || key=="5hr" || key=="5_hour" || key=="five_hour" ||
                     key=="five_hourly" || key=="5-hour" || key=="18000s" || key.ends_with("-5h") || id.ends_with("-5h"))
                g.usage.five=value;
        }
        if (g.usage.five.remaining<0 && g.usage.week.remaining<0) return;
        if (g.name.empty() || g.name.size()>160) g.name="Quota "+std::to_string(result.size()+1);
        result.push_back(std::move(g));
    };
    size_t i,n;
    yyjson_val* group;
    yyjson_arr_foreach(yyjson_obj_get(data,"groups"),i,n,group) {
        if (result.size()>=64) break;
        add(group);
    }
    add(data);
    return result;
}
}
