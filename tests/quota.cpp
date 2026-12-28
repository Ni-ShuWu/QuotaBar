#include "snapshot.h"
#include "quota.h"
#include <cstdio>
#define CHECK(x) do { if (!(x)) { std::printf("Failed at line %d\n",__LINE__); return 1; } } while(0)
int main() {
    using namespace qb;
    auto a=decode(R"({"rate_limit":{"primary_window":{"used_percent":12.5,"reset_at":500},"secondary_window":{"used_percent":100,"reset_after_seconds":30}}})",100);
    CHECK(!a.error && a.five.remaining==87.5 && a.week.remaining==0);
    CHECK(a.five.reset==500 && a.week.reset==130);
    auto b=decode(R"({"rate_limit":{"primary_window":{"limit_window_seconds":604800,"used_percent":0}}})",1);
    CHECK(!b.error && b.week.remaining==100 && b.five.remaining<0);
    auto c=decode(R"({"rate_limit":{"secondary_window":{"limit_window_seconds":18000,"used_percent":90}}})",1);
    CHECK(!c.error && c.five.remaining==10 && c.week.remaining<0);
    auto periods=[](const Usage& u) {
        std::wstring text;
        u.eachWindow([&](Period period,WindowData){ text+=period.shortName; });
        return text;
    };
    CHECK(periods(a)==L"5h7d" && periods(b)==L"7d" && periods(c)==L"5h");
    auto weekly=decode(R"({"plan_type":"pro","rate_limit":{"primary_window":null,"secondary_window":{"used_percent":3,"limit_window_seconds":604800}}})",1);
    CHECK(periods(weekly)==L"7d" && weekly.week.remaining==97);
    CHECK(std::wstring(weekly.plan)==L"Pro" && std::wstring(b.plan).empty());
    CHECK(periods(decode(R"({"rate_limit":{"primary_window":{"used_percent":100,"limit_window_seconds":604800}}})",1))==L"7d");
    CHECK(periods(decode("{}",1)).empty());
    CHECK(weeklyPace({40,302500},100)==10 && weeklyPace({62,302500},100)==-12);
    CHECK(!weeklyPace({98,604800},100) && !weeklyPace({60,0},100));
    CHECK(!weeklyPace({0,100},100) && !weeklyPace({-1,302500},100));
    for (auto s: {"", "null", "<html>", "{}", R"({"rate_limit":{"primary_window":{"used_percent":-1}}})",
        R"({"rate_limit":{"primary_window":{"used_percent":"50"}}})",
        R"({"rate_limit":{"primary_window":{"used_percent":101}}})",
        R"({"rate_limit":{"primary_window":{"used_percent":50,"limit_window_seconds":10}}})"})
        CHECK(decode(s,0).error);
    CHECK(headerSafe("opaque.example") && !headerSafe("x\r\nFoo: x") && !headerSafe(""));
    CHECK(!headerSafe(std::string_view("ab\0cd",5)));
    auto groups=decodeAgy(R"({"status":"SUCCESS","command":{"name":"usage","data":{"groups":[
      {"name":"Gemini","buckets":[{"window":"weekly","remaining_fraction":0.75,"reset_time":"2026-09-26T22:16:37Z"},{"window":"5h","remaining_fraction":0}]},
      {"name":"Claude","buckets":[{"window":"18000s","remainingFraction":1}]}
    ]}}})");
    CHECK(groups.size()==2 && groups[0].usage.week.remaining==75);
    CHECK(groups[0].usage.five.remaining==0 && groups[1].usage.five.remaining==100);
    CHECK(groups[1].usage.week.remaining==-1 && groups[0].usage.week.reset>0);
    CHECK(isoTime("2026-09-27T06:16:37.123+08:00")==groups[0].usage.week.reset);
    CHECK(isoTime("2026-02-30T10:00:00Z")==0 && isoTime("1970-01-01T01:00:00Z")==3600);
    CHECK(decodeAgy(R"({"buckets":[{"window":"7d","remaining_fraction":1.1}]})").empty());
    CHECK(decodeAgy(R"({"buckets":[{"window":"7d","remaining_fraction":0.2}]})").size()==1);
    CHECK(decodeAgy("invalid").empty() && decodeAgy("{}").empty());
    auto nested=decodeAgy(R"({"code":"OK","summary":{"groups":[
      {"displayName":"Claude & GPT","description":"Models within this group: Claude Opus, Claude Sonnet","buckets":[
        {"bucketId":"3p-session","remaining":{"case":"remainingFraction","value":0.8},"disabled":true},
        {"bucket_id":"3p-weekly","remaining":{"remainingFraction":0}}]},
      {"display_name":"Gemini Models","buckets":[{"bucket_id":"gemini_five_hour","remaining":{"remaining_fraction":0.25},"resetTime":"0001-01-01T00:00:00Z"}]},
      {"name":"Gemini 4 Argon","buckets":[{"id":"other","displayName":"Weekly limit","remainingFraction":0.5},
        {"id":"other-5h","window":"monthly","remaining_fraction":0.25}]}]}})");
    CHECK(nested.size()==3 && nested[0].name=="Gemini" && nested[0].usage.five.remaining==25);
    CHECK(nested[0].usage.five.reset==0 && nested[1].name=="Claude" && nested[1].weeklyBlocked);
    CHECK(nested[1].usage.five.remaining<0 && nested[1].usage.week.remaining==0);
    CHECK(nested[2].name=="Gemini 4 Argon" && nested[2].usage.week.remaining==50);
    CHECK(nested[2].usage.five.remaining<0 && nested[2].details.size()==1);
    CHECK(family("Claude & GPT","Models within this group: Claude, Other")=="Claude/GPT");
    CHECK(family("Claude & GPT","Includes GPT")=="Claude/GPT");
    CHECK(decodeAgy(R"({"status":"FAILED","command":{"name":"usage","data":{"groups":[{"buckets":[{"id":"weekly","remainingFraction":1}]}]}}})").empty());
    CHECK(decodeAgy(R"({"code":403,"groups":[{"buckets":[{"id":"weekly","remainingFraction":1}]}]})").empty());
    CHECK(decodeAgy(R"({"status":"SUCCESS","buckets":[{"id":"weekly","remainingFraction":1}]})").empty());
    CHECK(decodeAgy(R"({"groups":[{"buckets":[{"id":"weekly","disabled":true,"remainingFraction":1}]}]})").empty());
    auto event=parse(R"({"prompt":"secret","quota":{
        "gemini-session":{"remaining_fraction":0.4,"reset_in_seconds":123,"secret":"ignore"},
        "3p_weekly":{"remainingFraction":0,"resetTime":"1970-01-01T01:00:00Z","resetInSeconds":52},
        "credits":{"remaining_amount":42},"bad":{"remaining_fraction":4},"unused":{"remainingAmount":0,"disabled":true}}})");
    auto snapshot=readQuota(yyjson_doc_get_root(event.get()),100);
    auto encoded=encodeSnapshot(snapshot);
    CHECK(snapshot.quota.size()==3 && encoded.find("secret")==encoded.npos && encoded.find("ignore")==encoded.npos);
    auto saved=parse(encoded);
    auto restored=readQuota(yyjson_doc_get_root(saved.get()));
    CHECK(restored.quota==snapshot.quota && restored.captured==100);
    auto details=restored.groups();
    CHECK(details.size()==3 && details[0].name=="Gemini" && details[0].usage.five.reset==223);
    CHECK(details[1].name=="Claude/GPT" && details[1].usage.week.reset==3600 && details[1].usage.week.remaining==0);
    CHECK(details[2].details.size()==1 && details[2].details[0].amount && details[2].details[0].value==42);
    Groups mixed{
        {"Claude",{{1,100},{2,200}}},
        {"Claude/GPT",{{0,300},{10,400}}},
        {"Gemini",{{90,500},{80,600}}},
        {"Gemini 4 Carbon",{{},{60,700}}},
        {"GPT",{{75,800},{95,900}}}
    };
    auto all=visibleUsage(mixed,false),filtered=visibleUsage(mixed,true);
    CHECK(all && all->five.remaining==0 && all->week.remaining==2);
    CHECK(filtered && filtered->five.remaining==75 && filtered->five.reset==800);
    CHECK(filtered->week.remaining==60 && filtered->week.reset==700);
    CHECK(!visibleUsage({mixed[0],mixed[1]},true));
    CHECK(!visibleGroup({"Claude & GPT",{}},true) && !visibleGroup({"CLAUDE Sonnet",{}},true));
    CHECK(visibleGroup({"Claude",{{},{},L"failed"}},true));
    CHECK(visibleUsage(mixed,false)->week.remaining==2);
    CHECK(visibleUsage(details,true)->week.remaining<0);
    std::puts("QuotaBar offline tests passed");
}
