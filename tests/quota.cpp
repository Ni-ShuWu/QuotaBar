#include "agy.h"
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
    for (auto s: {"", "null", "<html>", "{}", R"({"rate_limit":{"primary_window":{"used_percent":-1}}})",
        R"({"rate_limit":{"primary_window":{"used_percent":"50"}}})",
        R"({"rate_limit":{"primary_window":{"used_percent":101}}})",
        R"({"rate_limit":{"primary_window":{"used_percent":50,"limit_window_seconds":10}}})"})
        CHECK(decode(s,0).error);
    CHECK(headerSafe("opaque.example") && !headerSafe("x\r\nFoo: x") && !headerSafe(""));
    CHECK(!headerSafe(std::string_view("ab\0cd",5)));
    auto groups=decodeAgy(R"({"command":{"name":"usage","data":{"groups":[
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
    std::puts("QuotaBar offline tests passed");
}
