#include "services.h"
#include "provider_tabs.h"
#include <cstdio>
#include <set>

#define CHECK(x) do { if (!(x)) { std::printf("Failed at line %d: %s\n",__LINE__,#x); return 1; } } while(0)
int main() {
    using namespace qb;
    ProviderTabs<std::string> pins{{"codex","antigravity",""}};
    CHECK(pins.destination("kimi")==2);
    CHECK(pins.assign(2,"kimi") && pins.assign(0,"kimi"));
    CHECK(pins.find("kimi")==0 && pins.find("codex")==2);
    CHECK(pins.assign(1,"openkodo") && pins.find("antigravity")==-1);
    CHECK(!pins.assign(3,"codex") && !pins.assign(-1,"kimi") && !pins.assign(0,""));
    CHECK(!pins.restore({"codex","kimi","codex"}) && pins.find("openkodo")==1);
    CHECK(pins.restore({"openkodo","",""}) && pins.destination("codex")==1);
    std::set<std::string_view> ids;
    for (auto& spec:services) {
        CHECK(ids.insert(spec.id).second);
        CHECK(*spec.name && *spec.env && *spec.host && spec.path[0]=='/');
        CHECK(std::string_view(spec.host).find_first_of(" /:@\r\n")==std::string_view::npos);
        CHECK(std::string_view(spec.dashboard).starts_with("https://"));
        for (auto bad:{"", "null", "{}", "<html>", "[]", R"({"error":{"message":"sensitive"}})"}) {
            auto result=decodeService(spec.id,bad);
            CHECK(result.metrics.empty() && !result.error.empty() && result.error.find("sensitive")==std::string::npos);
        }
    }
    auto a=decodeService("claude",R"({
        "five_hour":null,"seven_day_oauth_apps":{"utilization":3,"resets_at":"2026-01-01T08:00:00+08:00"},
        "seven_day_sonnet":{"utilization":100},"seven_day_opus":{"utilization":"90"}
    })");
    CHECK(a.error.empty() && a.metrics.size()==2 && a.metrics[0].minutes==10080);
    CHECK(a.metrics[0].remaining==97 && a.metrics[0].reset==1767225600 && a.metrics[1].remaining==0);
    CHECK(!decodeService("claude",R"({"five_hour":{"utilization":true}})").error.empty());
    auto scoped=decodeService("claude",R"({"limits":[
        {"group":"weekly","kind":"weekly_scoped","percent":5,"scope":{"model":{"display_name":"All models"}}},
        {"group":"weekly","kind":"weekly_scoped","percent":6,"scope":{"model":{"display_name":"Fable"}}}
    ]})");
    CHECK(scoped.metrics.size()==1 && scoped.metrics[0].label=="Fable · 每周" && scoped.metrics[0].remaining==94);
    auto b=decodeService("copilot",R"({
        "copilot_plan":"pro","quota_reset_date":"2026-01-01",
        "quota_snapshots":{"premium_interactions":{"percent_remaining":75.5},
        "chat":{"unlimited":true},"completions":{"remaining":5,"entitlement":100}}
    })");
    CHECK(b.plan=="pro" && b.metrics.size()==3 && b.metrics[0].remaining==75.5);
    CHECK(b.metrics[0].reset==1767225600 && b.metrics[1].text=="不限量" && b.metrics[2].remaining==5);
    CHECK(decodeService("copilot",R"({"access_type_sku":"subscription_ended"})").error=="Copilot 订阅已结束");
    CHECK(!decodeService("copilot",R"({"quota_snapshots":{"premium_interactions":{
        "percent_remaining":100,"overage_count":20,"credits_used":0,"remaining":5,"entitlement":5}}})").error.empty());

    auto k=decodeService("kimi",R"({"usages":{"limit_5h":{"used_ratio":0.3},
        "limit_7d":{"used_ratio":0.1,"reset_time":"2026-01-01T00:00:00Z"},"limit_month_total":{"used_ratio":1.5}},
        "usage":{"limit":"200","used":"50","resetTime":"2026-01-01T00:00:01.100Z"}})");
    CHECK(k.metrics.size()==3 && k.metrics[0].remaining==70 && k.metrics[1].remaining==75 && k.metrics[2].remaining==0);
    auto legacy=decodeService("kimi-intl",R"({"usage":{"limit":"100","remaining":"20"},"limits":[
        {"window":{"duration":300,"timeUnit":"TIME_UNIT_MINUTE"},"detail":{"limit":200,"used":100}}]})");
    CHECK(legacy.metrics.size()==2 && legacy.metrics[0].remaining==50 && legacy.metrics[1].remaining==20);
    auto desktop=decodeService("kimi",R"({"usages":{
        "limit_5h":{"used_ratio":"0","reset_time":"2026-01-01T12:00:00Z"},
        "limit_month_total":{"used_ratio":0.25,"reset_time":"2026-01-31T00:00:00Z"},
        "limit_month_code":{"used_ratio":"0.1875","reset_time":"2026-01-31T00:00:00Z"}},
        "usage":{"limit":"100","remaining":"20","resetTime":"2026-01-08T00:00:00Z"},
        "limits":[{"window":{"duration":300,"timeUnit":"TIME_UNIT_MINUTE"},
            "detail":{"limit":100,"used":55,"resetTime":"2026-01-01T11:00:00Z"}}]})");
    CHECK(desktop.metrics.size()==2 && desktop.metrics[0].remaining==100 && desktop.metrics[0].minutes==300);
    CHECK(desktop.metrics[1].remaining==75 && desktop.metrics[1].minutes==43200 &&
          desktop.metrics[1].text.find("Kimi Code 18.75%")!=std::string::npos &&
          desktop.metrics[1].text.find("其他 6.25%")!=std::string::npos);
    auto host=qb::decodeKimiDesktop(R"({"code":0,"data":{"kind":"ok","quota":{"usages":{
        "limit5h":{"usedRatio":0,"resetAt":"2026-01-01T12:00:00Z"},
        "monthTotal":{"usedRatio":0.25,"resetAt":"2026-01-31T00:00:00Z"},
        "monthCode":{"usedRatio":0.1875,"resetAt":"2026-01-31T00:00:00Z"}}}}})");
    CHECK(host.metrics.size()==2 && host.metrics[0].minutes==300 && host.metrics[0].remaining==100 &&
          host.metrics[0].reset==desktop.metrics[0].reset && host.metrics[1].minutes==43200 &&
          host.metrics[1].remaining==75 && host.metrics[1].text==desktop.metrics[1].text);
    auto hostWeek=qb::decodeKimiDesktop(R"({"code":0,"data":{"kind":"ok","quota":{"usages":{
        "limit7d":{"usedRatio":0.5}}}}})");
    CHECK(hostWeek.metrics.size()==1 && hostWeek.metrics[0].minutes==10080 && hostWeek.metrics[0].remaining==50);
    CHECK(qb::decodeKimiDesktop(R"({"code":0,"data":{"kind":"error","quota":{"usages":{
        "limit7d":{"usedRatio":0.5}}}}})").metrics.empty());
    CHECK(qb::decodeKimiDesktop(R"({"code":403,"data":{"kind":"ok","quota":{"usages":{
        "limit7d":{"usedRatio":0.5}}}}})").metrics.empty());
    CHECK(qb::decodeKimiDesktop("invalid").metrics.empty());
    auto mismatch=decodeService("kimi-intl",R"({"usages":{
        "limit_month_total":{"used_ratio":0.5,"reset_time":1800000000},
        "limit_month_code":{"used_ratio":0.1,"reset_time":1801000000}}})");
    CHECK(mismatch.metrics.size()==1 && mismatch.metrics[0].remaining==50 && mismatch.metrics[0].text.empty());
    auto invalidShare=decodeService("kimi",R"({"usages":{
        "limit_month_total":{"used_ratio":0.3},"limit_month_code":{"used_ratio":"broken"}}})");
    CHECK(invalidShare.metrics.size()==1 && invalidShare.metrics[0].text.empty());
    auto exhausted=decodeService("kimi",R"({"usages":{"limit_5h":{"used_ratio":0.25},
        "limit_month_total":{"used_ratio":1,"reset_time":"2099-01-01T00:00:00Z"}}})");
    CHECK(exhausted.metrics.size()==2 && exhausted.metrics[0].remaining==75 &&
          exhausted.metrics[0].blocked && exhausted.metrics[0].paceMinutes()==0 &&
          !exhausted.metrics[0].text.empty() && !exhausted.metrics[1].blocked);
    auto staleMonth=decodeService("kimi",R"({"usages":{"limit_5h":{"used_ratio":0.25},
        "limit_month_total":{"used_ratio":1,"reset_time":"2020-01-01T00:00:00Z"}}})");
    CHECK(staleMonth.metrics.size()==2 && !staleMonth.metrics[0].blocked && staleMonth.metrics[0].paceMinutes()==300);
    auto zai=R"({"success":true,"code":200,"data":{"planName":"Lite","limits":[
        {"type":"TIME_LIMIT","unit":5,"number":1,"percentage":10},
        {"type":"CREDIT_LIMIT","unit":6,"number":1,"percentage":1,"nextResetTime":1767225600000},
        {"type":"TOKENS_LIMIT","unit":3,"number":5,"percentage":99,"usage":100,"remaining":75,"currentValue":30},
        {"type":"unknown","percentage":10}]}})";
    for (auto id:{"zai","zhipu"}) {
        auto z=decodeService(id,zai);
        CHECK(z.plan=="Lite" && z.metrics.size()==3 && z.metrics[0].minutes==300 && z.metrics[0].remaining==70);
        CHECK(z.metrics[1].reset==1767225600 && z.metrics[1].minutes==10080 && z.metrics[2].minutes==43200);
    }
    auto m=decodeService("minimax",R"({"model_remains":[{"model_name":"MiniMax-M2",
        "current_interval_total_count":200,"current_interval_usage_count":150,
        "start_time":1767207600000,"end_time":1767225600000,"current_weekly_remaining_percent":32.5}]})");
    CHECK(m.metrics.size()==2 && m.metrics[0].minutes==300 && m.metrics[0].remaining==75);
    CHECK(m.metrics[1].remaining==32.5 && m.metrics[1].minutes==10080);
    auto cn=decodeService("minimax-cn",R"({"data":{"model_remains":[{"model_name":"text",
        "current_interval_used_percent":"50%","current_interval_total_percent":"200%",
        "current_weekly_status":3,"current_weekly_remaining_percent":100}]}})");
    CHECK(cn.metrics.size()==2 && cn.metrics[0].remaining==75 && cn.metrics[1].text=="不限量");
    CHECK(!decodeService("minimax",R"({"base_resp":{"status_code":1004},"model_remains":[
        {"current_interval_remaining_percent":90}]})").error.empty());
    auto d=decodeService("deepseek",R"({"is_available":false,"balance_infos":[
        {"currency":"CNY","total_balance":"0.00"},{"currency":"USD","total_balance":"-0.0012"}]})");
    CHECK(d.metrics.size()==2 && d.metrics[0].text=="CNY 0.00" && d.metrics[0].remaining<0);
    CHECK(d.metrics[1].text=="USD -0.0012");
    auto r=decodeService("openrouter",R"({"data":{"total_credits":10,"total_usage":2.5}})");
    CHECK(r.metrics.size()==1 && r.metrics[0].text=="USD 7.50");
    auto key=decodeService("openrouter-key",R"({"data":{"limit":20,"limit_remaining":5,"limit_reset":"weekly"}})");
    CHECK(key.metrics.size()==2 && key.metrics[0].remaining==25 && key.metrics[0].minutes==10080);
    auto payload=R"({"code":0,"status":true,"data":{"available_balance":-1.25}})";
    auto usd=decodeService("moonshot",payload), cny=decodeService("moonshot-cn",payload);
    CHECK(usd.metrics.size()==1 && usd.metrics[0].text=="USD -1.25");
    CHECK(cny.metrics.size()==1 && cny.metrics[0].text=="CNY -1.25");
    auto s=decodeService("siliconflow",R"({"code":20000,"status":true,"data":{"balance":"1.00","totalBalance":"88.88"}})");
    CHECK(s.metrics.size()==1 && s.metrics[0].text=="USD 88.88");
    for (auto invalid:{"true","null","\"nan\"","\"2bad\"","\"1e400\""}) {
        auto bad=std::string(R"({"code":20000,"status":true,"data":{"totalBalance":)")+invalid+"}}";
        CHECK(!decodeService("siliconflow",bad).error.empty());
    }
    auto cp=decodeService("clinepass",R"({"data":{"limits":[{"type":"weekly","percentUsed":0,
        "resetsAt":"2026-01-01T00:00:00Z"},{"type":"monthly","percentUsed":80}]}})");
    CHECK(cp.metrics.size()==2 && cp.metrics[0].minutes==10080 && cp.metrics[0].remaining==100);
    CHECK(cp.metrics[0].reset==1767225600 && cp.metrics[1].remaining==20);
    auto go=decodeService("opencodego",R"({"usage":{"rolling":{"usagePercent":0.5,"resetInSec":300},
        "weekly":{"used":25,"limit":50},"monthly":{"percentUsed":100}}})");
    CHECK(go.metrics.size()==3 && go.metrics[0].remaining==99.5 && go.metrics[0].reset==go.captured+300);
    CHECK(go.metrics[1].remaining==50 && go.metrics[2].remaining==0);
    auto ok=decodeService("openkodo",R"({"api_version":1,"plan":"Sample","plan_code":"sample",
        "window_5h_used_pct":6.25,"window_7d_used_pct":0,"plan_used_pct":100,
        "resets_5h_at":"2026-01-01T02:00:00+02:00","resets_7d_at":"2026-01-08T00:00:00Z",
        "period_end":"2026-01-31T00:00:00Z","credits_remaining_micros":42000000,
        "requests_5h":21,"requests_limit_5h":550,
        "model_windows":[{"model":"example-a","used":17,"limit":100},{"model":"example-b","used":4,"limit":200}],
        "model_window":{"model":"example-a","used":17,"limit":100},"extra_field":"future"})");
    CHECK(ok.error.empty() && ok.plan=="Sample" && ok.metrics.size()==5);
    CHECK(ok.metrics[0].remaining==93.75 && ok.metrics[0].minutes==300 && ok.metrics[0].reset==1767225600);
    CHECK(ok.metrics[0].text.find("21 / 550")!=std::string::npos);
    CHECK(ok.metrics[1].remaining==100 && ok.metrics[1].minutes==10080 && ok.metrics[1].reset==1767830400);
    CHECK(ok.metrics[2].remaining==0 && ok.metrics[2].minutes==43200 && ok.metrics[2].reset==1769817600);
    CHECK(ok.metrics[3].label=="example-a" && ok.metrics[3].remaining<0 &&
          ok.metrics[3].text.find("17 / 100")!=std::string::npos && ok.metrics[4].label=="example-b");
    auto partial=decodeService("openkodo",R"({"plan_code":"lite","window_5h_used_pct":null,
        "plan_used_pct":36.5,"requests_5h":0,"requests_limit_5h":0,"model_windows":[],
        "model_window":{"model":"example","used":3,"limit":50}})");
    CHECK(partial.plan=="lite" && partial.metrics.size()==2 && partial.metrics[0].remaining==63.5 &&
          !partial.metrics[0].reset && partial.metrics[0].minutes==43200 && partial.metrics[1].label=="example");
    CHECK(!decodeService("openkodo",R"({"credits_remaining_micros":500000000,"window_5h_used_pct":-1,
        "window_7d_used_pct":true,"plan_used_pct":101,"requests_limit_5h":200})").error.empty());
    CHECK(!decodeService("openkodo",R"({"model_window":{"model":"bad\nname","limit":2,"used":1}})").error.empty());
    return 0;
}
