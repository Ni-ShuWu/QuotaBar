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
    std::puts("QuotaBar offline tests passed");
}
