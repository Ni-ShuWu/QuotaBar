#pragma once
#include "service_data.h"
#include <charconv>
#include <ctime>

namespace qb {
// One HTTPS GET per selected account. Never retry a secret on a different region.
inline constexpr ServiceSpec services[]={
    {"claude","Claude","CLAUDE_CODE_OAUTH_TOKEN","api.anthropic.com","/api/oauth/usage",
     "Authorization: Bearer ","anthropic-beta: oauth-2025-04-20\r\n","https://claude.ai/settings/usage"},
    {"copilot","GitHub Copilot","COPILOT_GITHUB_TOKEN","api.github.com","/copilot_internal/user",
     "Authorization: token ","Editor-Version: vscode/1.96.2\r\nEditor-Plugin-Version: copilot-chat/0.26.7\r\n"
     "User-Agent: GitHubCopilotChat/0.26.7\r\nX-GitHub-Api-Version: 2025-04-01\r\n","https://github.com/settings/copilot"},
    {"kimi","Kimi Code","KIMI_CODE_API_KEY","api.kimi.com","/coding/v1/usages",
     "Authorization: Bearer ","","https://www.kimi.com/code/console"},
    {"kimi-intl","Kimi Code (.ai)","KIMI_CODE_INTL_API_KEY","api.kimi.ai","/coding/v1/usages",
     "Authorization: Bearer ","","https://www.kimi.ai/code/console"},
    {"zai","Z.ai","Z_AI_API_KEY","api.z.ai","/api/monitor/usage/quota/limit",
     "Authorization: Bearer ","","https://z.ai/manage-apikey/coding-plan/personal/my-plan"},
    {"zhipu","智谱 BigModel","BIGMODEL_API_KEY","open.bigmodel.cn","/api/monitor/usage/quota/limit",
     "Authorization: Bearer ","","https://bigmodel.cn/coding-plan/personal/usage"},
    {"minimax","MiniMax 国际","MINIMAX_CODING_API_KEY","api.minimax.io","/v1/token_plan/remains",
     "Authorization: Bearer ","Content-Type: application/json\r\nMM-API-Source: QuotaBar\r\n","https://platform.minimax.io/user-center/payment/coding-plan?cycle_type=3"},
    {"minimax-cn","MiniMax 国内","MINIMAX_CN_CODING_API_KEY","api.minimaxi.com","/v1/token_plan/remains",
     "Authorization: Bearer ","Content-Type: application/json\r\nMM-API-Source: QuotaBar\r\n","https://platform.minimax.cn/console/usage"},
    {"deepseek","DeepSeek","DEEPSEEK_API_KEY","api.deepseek.com","/user/balance",
     "Authorization: Bearer ","","https://platform.deepseek.com/usage"},
    {"openrouter","OpenRouter 余额","OPENROUTER_API_KEY","openrouter.ai","/api/v1/credits",
     "Authorization: Bearer ","","https://openrouter.ai/settings/credits"},
    {"moonshot","Moonshot 国际","MOONSHOT_API_KEY","api.moonshot.ai","/v1/users/me/balance",
     "Authorization: Bearer ","","https://platform.moonshot.ai/console/account"},
    {"moonshot-cn","Moonshot 国内","MOONSHOT_CN_API_KEY","api.moonshot.cn","/v1/users/me/balance",
     "Authorization: Bearer ","","https://platform.moonshot.cn/console/account"},
    {"siliconflow","SiliconFlow 国际","SILICONFLOW_API_KEY","api.siliconflow.com","/v1/user/info",
     "Authorization: Bearer ","","https://cloud.siliconflow.com"},
    {"clinepass","Cline Pass","CLINE_API_KEY","api.cline.bot","/api/v1/users/me/plan/usage-limits",
     "Authorization: Bearer ","","https://app.cline.bot"},
    {"opencodego","OpenCode Go","OPENCODE_API_KEY","opencode.ai","/zen/go/v1/usage",
     "Authorization: Bearer ","","https://opencode.ai/workspace"},
    {"openkodo","OpenKodo","OPENKODO_API_KEY","api.openkodo.ai","/api/plugin/usage",
     "Authorization: Bearer ","","https://openkodo.ai/dashboard/usage"},
    {"openrouter-key","OpenRouter 密钥","OPENROUTER_API_KEY","openrouter.ai","/api/v1/key",
     "Authorization: Bearer ","","https://openrouter.ai/settings/keys"},
};

namespace service_detail {
using Json=yyjson_val*;
inline Json get(Json obj,const char* key) { return yyjson_obj_get(obj,key); }

// Numeric strings occur in balance, timestamp and count responses. Reject
// partial conversions, booleans and non-finite values; keep real overdrafts.
inline std::optional<double> decimal(Json obj,const char* key,bool percent=false) {
    auto v=get(obj,key);
    double d;
    if (yyjson_is_num(v)) d=yyjson_get_num(v);
    else if (yyjson_is_str(v)) {
        std::string_view s(yyjson_get_str(v),yyjson_get_len(v));
        if (percent && s.ends_with('%')) s.remove_suffix(1);
        auto end=s.data()+s.size();
        auto parsed=std::from_chars(s.data(),end,d);
        if (parsed.ec!=std::errc{} || parsed.ptr!=end) return {};
    } else return {};
    if (!std::isfinite(d)) return {};
    return d;
}
inline double count(Json obj,const char* key,bool percent=false) {
    auto d=decimal(obj,key,percent);
    return d && *d>=0?*d:-1;
}
inline int64_t timeAt(Json obj,const char* key) {
    auto value=count(obj,key);
    if (value>=1e12) value/=1000;
    if (value>=0) return value<32503680000.0?int64_t(value):0;
    auto iso=field(obj,key);
    if (iso.size()==10) iso+="T00:00:00Z";
    return isoTime(iso);
}
inline std::string shortName(Json obj,const char* key) {
    auto s=trimmed(field(obj,key));
    if (s.size()>80 || std::any_of(s.begin(),s.end(),[](unsigned char c){return c<32;})) return {};
    return s;
}
inline std::string period(int mins) {
    if (mins==10080) return "每周";
    if (mins==43200) return "每月";
    if (mins==1440) return "每天";
    if (!mins) return "额度";
    if (!(mins%1440)) return std::to_string(mins/1440)+" 天";
    if (!(mins%60)) return std::to_string(mins/60)+" 小时";
    return std::to_string(mins)+" 分钟";
}
inline void gauge(ServiceData& out,int mins,double left,int64_t reset,std::string prefix={}) {
    if (!std::isfinite(left) || left<0 || left>100 || out.metrics.size()>=32) return;
    if (!prefix.empty()) prefix+=" · ";
    out.metrics.push_back({prefix+period(mins),left,reset,{},mins});
}
inline double remaining(double used) {
    return used<0?-1:std::max(0.0,100-used);
}
inline void balance(ServiceData& out,std::optional<double> money,const std::string& currency,
                    const char* title="可用余额") {
    if (!money || !std::isfinite(*money) || std::abs(*money)>1e16 || out.metrics.size()>=32) return;
    char text[64];
    int count=std::snprintf(text,sizeof text,"%.6f",*money);
    if (count<8 || count>=int(sizeof text)) return;
    auto end=text+count;
    // Preserve fractional-cent balances, with a minimum of two decimal places.
    for (int i=0;i<4 && end[-1]=='0';++i) --end;
    out.metrics.push_back({title,-1,0,currency+" "+std::string(text,end),0});
}
inline void claude(ServiceData& out,Json root) {
    auto window=[&](const char* key,int mins,const char* name=""){
        auto w=get(root,key);
        auto used=number(get(w,"utilization"));
        if (used<0 || used>100) return false;
        gauge(out,mins,remaining(used),timeAt(w,"resets_at"),name);
        return true;
    };
    window("five_hour",300);
    if (!window("seven_day",10080)) window("seven_day_oauth_apps",10080);
    window("seven_day_sonnet",10080,"Sonnet");
    window("seven_day_opus",10080,"Opus");
    size_t i,n; Json scoped;
    yyjson_arr_foreach(get(root,"limits"),i,n,scoped) {
        if (field(scoped,"group")!="weekly" || field(scoped,"kind")!="weekly_scoped") continue;
        auto model=get(get(scoped,"scope"),"model");
        auto name=shortName(model,"display_name"), id=lower(shortName(model,"id"));
        auto used=number(get(scoped,"percent"));
        if (name.empty() || lower(name)=="all models" || id.ends_with("all-models") ||
            used<0 || used>100) continue;
        if (std::any_of(out.metrics.begin(),out.metrics.end(),[&](const Metric& m){
            return m.label==name+" · 每周";
        })) continue;
        gauge(out,10080,remaining(used),timeAt(scoped,"resets_at"),name);
    }
    if (!window("seven_day_routines",10080,"Routines")) window("seven_day_cowork",10080,"Cowork");
    if (yyjson_is_true(get(get(root,"extra_usage"),"is_enabled")))
        window("extra_usage",43200,"额外用量");
}
inline void copilot(ServiceData& out,Json root) {
    if (field(root,"access_type_sku")=="subscription_ended") {
        out.error="Copilot 订阅已结束";
        return;
    }
    out.plan=shortName(root,"copilot_plan");
    auto reset=timeAt(root,"quota_reset_date");
    if (!reset) reset=timeAt(root,"limited_user_reset_date");
    auto quotas=get(root,"quota_snapshots");
    auto window=[&](const char* key,const char* name){
        auto item=get(quotas,key);
        if (yyjson_is_true(get(item,"unlimited"))) {
            out.metrics.push_back({name,-1,0,"不限量",0});
            return;
        }
        auto left=count(item,"percent_remaining");
        auto total=count(item,"entitlement"), rest=count(item,"remaining");
        if (left<0 && total>0 && rest>=0) left=100*(rest/total);
        if (left==100 && rest==total && total>0 && count(item,"overage_count")>0 &&
            count(item,"credits_used")==0) return;
        gauge(out,43200,left,reset,name);
    };
    window("premium_interactions","高级请求");
    window("chat","对话");
    window("completions","补全");
}

inline void kimi(ServiceData& out,Json root,bool desktop=false) {
    Json session=nullptr;
    size_t i,n; Json entry;
    yyjson_arr_foreach(get(root,"limits"),i,n,entry) {
        auto w=get(entry,"window");
        auto unit=field(w,"timeUnit");
        auto duration=count(w,"duration");
        if ((unit=="TIME_UNIT_MINUTE" && duration==300) || (unit=="TIME_UNIT_HOUR" && duration==5)) {
            session=get(entry,"detail");
            break;
        }
    }
    // Once the API supplies ratio windows, legacy usage alone does not
    // imply a weekly allowance. Counts may only refine a matching window.
    auto pools=get(root,"usages");
    const char* five=desktop?"limit5h":"limit_5h";
    const char* week=desktop?"limit7d":"limit_7d";
    const char* month=desktop?"monthTotal":"limit_month_total";
    const char* part=desktop?"monthCode":"limit_month_code";
    const char* resetKey=desktop?"resetAt":"reset_time";
    auto ratioOf=[&](const char* key){ return count(get(pools,key),desktop?"usedRatio":"used_ratio"); };
    bool modern=desktop || ratioOf(five)>=0 || ratioOf(week)>=0 || ratioOf(month)>=0;
    auto window=[&](const char* key,int mins,Json detail) {
        auto pool=get(pools,key);
        auto ratio=ratioOf(key);
        if (modern && ratio<0) return;
        auto reset=timeAt(pool,resetKey);
        auto total=count(detail,"limit"), used=count(detail,"used"), left=count(detail,"remaining");
        if (used<0 && left>=0 && left<=total) used=total-left;
        if (total>0 && used>=0 && used<=total && total<=9007199254740991.0 &&
            std::floor(total)==total && std::floor(used)==used) {
            auto date=timeAt(detail,"resetTime");
            if (!date) date=timeAt(detail,"reset_time");
            if (!date) date=timeAt(detail,"resetAt");
            if (!date) date=timeAt(detail,"reset_at");
            // Never combine two different billing windows.
            if (ratio<0 || (used/total>ratio && reset && date && std::abs(reset-date)<=2)) {
                ratio=used/total;
                reset=date;
            }
        }
        if (ratio>=0) gauge(out,mins,remaining(100*ratio),reset);
    };
    window(five,300,session);
    window(week,10080,get(root,"usage"));
    window(month,43200,nullptr);
    if (out.metrics.empty() || out.metrics.back().minutes!=43200) return;
    auto& monthly=out.metrics.back();
    monthly.label="月度总额度";
    if (monthly.remaining==0 && monthly.reset>out.captured) {
        for (auto& item:out.metrics) if (item.minutes<monthly.minutes && item.remaining>0) {
            item.blocked=true;
            item.text="月度总额度已用尽，当前窗口暂不可用";
        }
    }
    // Code is part of the same monthly pool, not a separate spending limit.
    auto total=ratioOf(month), code=ratioOf(part);
    auto codeReset=timeAt(get(pools,part),resetKey);
    if (code<0 || code>total || total>1 ||
        (codeReset && monthly.reset && std::abs(codeReset-monthly.reset)>2)) return;
    char text[96];
    std::snprintf(text,sizeof text,"本月已用  ·  Kimi Code %.2f%%  ·  其他 %.2f%%",code*100,(total-code)*100);
    monthly.text=text;
}
inline void zai(ServiceData& out,Json root) {
    if (!yyjson_is_true(get(root,"success")) || count(root,"code")!=200) return;
    auto data=get(root,"data");
    for (auto key:{"planName","plan","plan_type","packageName","level"}) {
        out.plan=shortName(data,key);
        if (!out.plan.empty()) break;
    }
    size_t i,n; Json item;
    yyjson_arr_foreach(get(data,"limits"),i,n,item) {
        auto type=field(item,"type");
        bool mcp=type=="TIME_LIMIT";
        if (!mcp && type!="TOKENS_LIMIT" && type!="CREDIT_LIMIT") continue;
        auto used=count(item,"percentage"), unit=count(item,"unit"), duration=count(item,"number");
        if (used<0 || unit<0 || duration<0) continue;
        auto total=count(item,"usage"), current=count(item,"currentValue"), left=count(item,"remaining");
        if (total>0 && (current>=0 || left>=0)) {
            if (left>=0) current=std::max(current,total-left);
            used=100*std::clamp(current/total,0.0,1.0);
        }
        auto scale=unit==1?1440:unit==3?60:unit==5?1:unit==6?10080:0;
        int mins=duration<=366?int(duration*scale):0;
        if (mcp && unit==5 && duration==1) mins=43200;
        auto reset=timeAt(item,"nextResetTime");
        if (!mcp && mins==300 && reset>out.captured+18060) reset=0;
        gauge(out,mins,remaining(used),reset,mcp?"MCP":type=="CREDIT_LIMIT"?"积分":"");
    }
    std::stable_sort(out.metrics.begin(),out.metrics.end(),[](const Metric& a,const Metric& b){
        if (a.label.starts_with("MCP")!=b.label.starts_with("MCP")) return b.label.starts_with("MCP");
        return a.minutes && (!b.minutes || a.minutes<b.minutes);
    });
}
inline void miniMax(ServiceData& out,Json root) {
    auto data=get(root,"data");
    if (!data) data=root;
    for (auto obj:{root,data}) {
        auto status=get(obj,"base_resp");
        if (status && count(status,"status_code")!=0) return;
    }
    for (auto key:{"current_subscribe_title","plan_name","combo_title","current_plan_title"}) {
        out.plan=shortName(data,key);
        if (!out.plan.empty()) break;
    }
    size_t i,n; Json item;
    yyjson_arr_foreach(get(data,"model_remains"),i,n,item) {
        if (out.metrics.size()>=31) break;
        auto model=shortName(item,"model_name");
        auto name=lower(model);
        bool textModel=name.empty() || name=="general" || name.starts_with("minimax-m") ||
                       name.find("text")!=name.npos || name.starts_with("abab");
        for (bool weekly:{false,true}) {
            if (weekly && !textModel) continue;
            std::string prefix=weekly?"current_weekly_":"current_interval_";
            auto value=[&](const char* k,bool pct=false){return count(item,(prefix+k).c_str(),pct);};
            auto left=value("remaining_percent",true), used=value("used_percent",true);
            auto limit=value("total_percent",true), cap=value("total_count");
            if (value("status")==3) {
                if (textModel && (used>=0 || (weekly && left>=100))) {
                    int mins=weekly?10080:300;
                    out.metrics.push_back({(model.empty()?"":model+" · ")+period(mins),-1,0,"不限量",mins});
                }
                continue;
            }
            // MiniMax's usage_count is the *remaining* count, despite the name.
            if (left<0 && used>=0) left=remaining(100*(used/(limit>0?limit:100)));
            if (left<0 && cap>0) left=100*(value("usage_count")/cap);
            auto reset=timeAt(item,weekly?"weekly_end_time":"end_time");
            auto start=timeAt(item,weekly?"weekly_start_time":"start_time");
            int mins=weekly?10080:used>=0?300:0;
            if (!weekly && start && reset>start && reset-start<31536000) {
                mins=int((reset-start+30)/60);
                if (mins>=240 && mins<=360) mins=300;
                else if (mins>=1380 && mins<=1500) mins=1440;
            }
            auto delay=count(item,weekly?"weekly_remains_time":"remains_time");
            if (delay>1000000) delay/=1000;
            if (!reset && delay>0 && delay<31536000) reset=out.captured+int64_t(delay);
            gauge(out,mins,left,reset,model);
        }
    }
}

inline void openKodo(ServiceData& out,Json root) {
    out.plan=shortName(root,"plan");
    if (out.plan.empty()) out.plan=shortName(root,"plan_code");
    // These are shares of a plan. Neither legacy microcredits nor model
    // request estimates represent a cash balance or a quota percentage.
    auto window=[&](int minutes,const char* percent,const char* reset) {
        auto used=count(root,percent);
        if (used>=0 && used<=100) gauge(out,minutes,remaining(used),timeAt(root,reset));
    };
    window(300,"window_5h_used_pct","resets_5h_at");
    window(10080,"window_7d_used_pct","resets_7d_at");
    window(43200,"plan_used_pct","period_end");

    auto requests=[](Json obj,const char* usedKey,const char* limitKey)->std::string {
        auto used=get(obj,usedKey),limit=get(obj,limitKey);
        if (!yyjson_is_uint(used) || !yyjson_is_uint(limit) || !yyjson_get_uint(limit)) return {};
        return std::to_string(yyjson_get_uint(used))+" / "+std::to_string(yyjson_get_uint(limit))+" 次";
    };
    auto total=requests(root,"requests_5h","requests_limit_5h");
    if (!total.empty()) {
        if (!out.metrics.empty() && out.metrics.front().minutes==300)
            out.metrics.front().text="5 小时请求  ·  "+total;
        else out.metrics.push_back({"5 小时请求",-1,0,total});
    }
    auto model=[&](Json obj) {
        auto name=shortName(obj,"model"),estimate=requests(obj,"used","limit");
        if (!name.empty() && !estimate.empty())
            out.metrics.push_back({name,-1,0,"5h 约 "+estimate});
    };
    // model_window repeats the most constrained entry of model_windows.
    auto before=out.metrics.size();
    size_t i,n; Json item;
    yyjson_arr_foreach(get(root,"model_windows"),i,n,item) {
        if (out.metrics.size()>=32) break;
        model(item);
    }
    if (out.metrics.size()==before) model(get(root,"model_window"));
}

inline void cline(ServiceData& out,Json data) {
    size_t i,n; Json item;
    yyjson_arr_foreach(get(data,"limits"),i,n,item) {
        auto type=field(item,"type");
        int mins=type=="five_hour"?300:type=="weekly"?10080:type=="monthly"?43200:0;
        if (mins) gauge(out,mins,remaining(number(get(item,"percentUsed"))),timeAt(item,"resetsAt"));
    }
}
inline void go(ServiceData& out,Json usage) {
    auto window=[&](const char* key,int mins){
        auto item=get(usage,key);
        double used=-1;
        for (auto name:{"usagePercent","usedPercent","percentUsed","percent","usage_percent","used_percent",
                       "utilization","utilizationPercent","utilization_percent","usage"}) {
            used=count(item,name);
            if (used>=0) break;
        }
        if (used<0) {
            auto spent=count(item,"used"), limit=count(item,"limit");
            if (spent>=0 && limit>0) used=100*(spent/limit);
        }
        int64_t reset=0;
        for (auto name:{"resetAt","resetsAt","reset_at","resets_at","nextReset","next_reset"}) {
            reset=timeAt(item,name);
            if (reset) break;
        }
        double delay=-1;
        for (auto name:{"resetInSec","resetInSeconds","resetSeconds","reset_sec","reset_in_sec",
                       "resetsInSec","resetsInSeconds","resetIn","resetSec"}) {
            delay=count(item,name);
            if (delay>=0) break;
        }
        if (!reset && delay>0 && delay<31536000) reset=out.captured+int64_t(delay);
        gauge(out,mins,remaining(used),reset);
    };
    window("rolling",300);
    window("weekly",10080);
    window("monthly",43200);
}
inline void wallet(ServiceData& out,std::string_view id,Json root) {
    auto data=get(root,"data");
    if (id=="deepseek") {
        size_t i,n; Json item;
        yyjson_arr_foreach(get(root,"balance_infos"),i,n,item) {
            auto currency=field(item,"currency");
            if (currency=="CNY" || currency=="USD") balance(out,decimal(item,"total_balance"),currency);
        }
    } else if (id=="openrouter") {
        auto purchased=count(data,"total_credits"), spent=count(data,"total_usage");
        if (purchased>=0 && spent>=0) balance(out,purchased-spent,"USD");
    } else if (id=="openrouter-key") {
        auto limit=count(data,"limit"), usage=count(data,"usage");
        auto left=decimal(data,"limit_remaining");
        auto reset=field(data,"limit_reset");
        int mins=reset=="daily"?1440:reset=="weekly"?10080:reset=="monthly"?43200:0;
        if (limit>0 && left) gauge(out,mins,std::clamp(*left/limit,0.0,1.0)*100,0,"密钥");
        if (left) balance(out,left,"USD","密钥可用");
        else if (usage>=0) balance(out,usage,"USD","密钥已用");
    } else if (id=="moonshot" || id=="moonshot-cn") {
        if (count(root,"code")==0 && yyjson_is_true(get(root,"status")))
            balance(out,decimal(data,"available_balance"),id=="moonshot-cn"?"CNY":"USD");
    } else if (id=="siliconflow") {
        if (count(root,"code")==20000 && yyjson_is_true(get(root,"status")))
            balance(out,decimal(data,"totalBalance"),"USD");
    }
}
} // namespace service_detail

// The Desktop host wraps its normalized quota in a local RPC response.
inline ServiceData decodeKimiDesktop(std::string_view raw) {
    ServiceData out;
    out.captured=std::time(nullptr);
    auto doc=parse(raw);
    auto root=yyjson_doc_get_root(doc.get());
    auto data=yyjson_obj_get(root,"data");
    if (service_detail::count(root,"code")==0 && field(data,"kind")=="ok")
        service_detail::kimi(out,yyjson_obj_get(data,"quota"),true);
    return out;
}

inline ServiceData decodeService(std::string_view id,std::string_view raw) {
    ServiceData out;
    out.captured=std::time(nullptr);
    auto doc=parse(raw);
    auto root=yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) out.error="接口未返回有效的 JSON 对象";
    else if (auto err=yyjson_obj_get(root,"error"); err && !yyjson_is_null(err) && !yyjson_is_false(err))
        out.error="服务返回错误，请检查账号、地区和访问权限";
    else if (id=="claude") service_detail::claude(out,root);
    else if (id=="copilot") service_detail::copilot(out,root);
    else if (id=="kimi" || id=="kimi-intl") service_detail::kimi(out,root);
    else if (id=="zai" || id=="zhipu") service_detail::zai(out,root);
    else if (id=="minimax" || id=="minimax-cn") service_detail::miniMax(out,root);
    else if (id=="clinepass") service_detail::cline(out,yyjson_obj_get(root,"data"));
    else if (id=="opencodego") service_detail::go(out,yyjson_obj_get(root,"usage"));
    else if (id=="openkodo") service_detail::openKodo(out,root);
    else service_detail::wallet(out,id,root);
    if (out.error.empty() && out.metrics.empty()) out.error="未找到可识别的额度或余额，请检查套餐或凭证";
    return out;
}
} // namespace qb
