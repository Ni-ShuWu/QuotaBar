#include "codexbar.h"
#include <cstdio>

#define CHECK(x) do { if (!(x)) { std::printf("Check failed at line %d: %s\n",__LINE__,#x); return 1; } } while (0)

int main() {
    using namespace qb;
    // Synthetic values in the layout documented by CodexBar's CLI.
    auto sample=decodeCodexBar("\xef\xbb\xbf" R"([
      {"provider":"codex","account":"personal","source":"oauth",
       "usage":{"primary":{"usedPercent":28,"windowMinutes":300,"resetsAt":"2025-12-04T19:15:00Z"},
                "secondary":{"usedPercent":59.5,"windowMinutes":10080},"tertiary":null,
                "updatedAt":"2025-12-04T18:10:22Z",
                "identity":{"providerID":"codex","accountEmail":"user@example.com","loginMethod":"plus"}},
       "credits":{"remaining":112.4,"updatedAt":"2025-12-04T18:10:21Z"},
       "rateWindowLabels":{"primary":"Session","secondary":"Weekly"},
       "resetCredits":{"available":2,"nextExpiresAt":"2026-01-01T00:00:00Z"}},
      {"provider":"codex","usage":{"loginMethod":"Pro","accountEmail":"user@other.example",
       "secondary":{"usedPercent":0,"windowMinutes":10080}}},
      {"provider":"claude","usage":{"primary":{"usedPercent":0,"isSyntheticPlaceholder":true},
        "tertiary":{"usedPercent":112}},"rateWindowLabels":{"tertiary":"Sonnet"}},
      {"provider":"cursor","error":{"message":"sensitive raw upstream error"}}
    ])");
    CHECK(sample.size()==4);
    auto& first=sample[0];
    CHECK(first.name=="Codex" && first.data.plan=="Plus");
    CHECK(first.account.starts_with("u***r") && first.account.find("@")==std::string::npos);
    CHECK(first.account!=sample[1].account);
    CHECK(first.data.captured==isoTime("2025-12-04T18:10:22Z"));
    auto& rows=first.data.metrics;
    CHECK(rows.size()==4);
    CHECK(rows[0].remaining==72 && rows[0].minutes==300 && rows[0].label=="5 小时");
    CHECK(rows[0].reset==isoTime("2025-12-04T19:15:00Z"));
    CHECK(rows[1].remaining==40.5 && rows[1].minutes==10080 && rows[1].label=="每周");
    CHECK(rows[2].remaining<0 && rows[2].text=="112.4");
    CHECK(rows[3].text=="2" && !rows[3].reset);
    CHECK(sample[1].data.plan=="Pro" && sample[1].data.metrics.size()==1);
    CHECK(sample[1].data.metrics[0].remaining==100 && sample[1].data.metrics[0].minutes==10080);
    CHECK(sample[2].data.metrics.size()==1 && sample[2].data.metrics[0].label=="Sonnet");
    CHECK(sample[2].data.metrics[0].remaining==0);
    CHECK(sample[3].name=="Grok Build" && sample[3].data.error=="上游读取失败");

    auto pools=decodeCodexBar(R"({"provider":"antigravity","usage":{
        "primary":{"usedPercent":20,"windowMinutes":300},
        "secondary":{"usedPercent":20,"windowMinutes":300},
        "extraRateWindows":[
            {"id":"antigravity-quota-summary-3p-session","title":"Claude","window":{"usedPercent":20,"windowMinutes":300}},
            {"id":"antigravity-quota-summary-gemini-5h","title":"Gemini","window":{"usedPercent":20,"windowMinutes":300}},
            {"id":"modelB","title":"Gemini Carbon","window":{"usedPercent":20,"windowMinutes":300}},
            {"id":"unknown","usageKnown":false,"window":{"usedPercent":100}},
            {"id":"missing","window":{"usedPercent":"4.2"}}
        ]}})");
    CHECK(pools.size()==1 && pools[0].data.metrics.size()==3);
    CHECK(pools[0].data.metrics[0].label=="Gemini" && pools[0].data.metrics[1].label=="Claude");
    CHECK(pools[0].data.metrics[2].label=="Gemini Carbon");

    auto money=decodeCodexBar(R"([
        {"provider":"codex","credits":{"remaining":0,"balanceReadSucceeded":false,"codexCreditLimit":{"remaining":49}}},
        {"provider":"codex","credits":{"remaining":0,"balanceIsWorkspace":true,"codexCreditLimit":{"remaining":49}}},
        {"provider":"zai","usage":{"providerCost":{"used":15,"limit":60,"balance":0,"currencyCode":"USD",
             "updatedAt":"2026-02-12T01:02:03.5+08:00"}}},
        {"provider":"alibabatokenplan","usage":{"providerCost":{"used":3,"limit":0,"currencyCode":"CNY"}}}
    ])");
    CHECK(money.size()==4 && money[0].data.metrics.size()==1 && money[1].data.metrics.size()==1);
    CHECK(money[0].data.metrics[0].text=="49" && money[1].data.metrics[0].text=="0");
    CHECK(money[2].data.metrics.size()==2 && money[2].data.metrics[0].remaining==75);
    CHECK(money[2].data.metrics[1].text=="0 USD" && money[2].data.captured==isoTime("2026-02-11T17:02:03Z"));
    CHECK(money[3].data.metrics.size()==1 && money[3].data.metrics[0].text=="3 CNY");

    auto detail=decodeCodexBar(R"({"provider":"openrouter","usage":{"details":[{"title":"Monthly",
        "rows":[{"label":"Spend","value":"$4.72","secondaryValue":"12%"},
                {"label":"API key","value":"12345678"},{"label":"Account","value":"private@example.com"}]}]}})");
    CHECK(detail.size()==1 && detail[0].data.metrics.size()==1);
    CHECK(detail[0].data.metrics[0].label=="Monthly · Spend");
    CHECK(detail[0].data.metrics[0].text=="$4.72 · 12%" && detail[0].data.metrics[0].remaining<0);

    auto unsafe=decodeCodexBar(R"([null,{},{"provider":"../unsafe"},{"provider":"custom-api","account":"secret",
        "usage":{"loginMethod":"sk-test-secret","primary":{"usedPercent":-3},"secondary":{"usedPercent":7,"windowMinutes":1e50},
        "extraRateWindows":[{"id":"x","title":"private@example.com","window":{"usedPercent":3}}]},
        "rateWindowLabels":{"secondary":"Bearer secret"}}])");
    CHECK(unsafe.size()==1 && unsafe[0].account.find("secret")==std::string::npos && unsafe[0].data.plan.empty());
    CHECK(unsafe[0].data.metrics.size()==2 && unsafe[0].data.metrics[0].label=="次额度");
    CHECK(unsafe[0].data.metrics[1].label=="附加额度");
    CHECK(decodeCodexBar("").empty() && decodeCodexBar("{").empty() && decodeCodexBar("{}").empty());
    std::string list="[";
    for (int i=0;i<256;++i) list+=R"({"provider":"openai"},)";
    CHECK(decodeCodexBar(list+"{}]").empty());
    CHECK(decodeCodexBar(list.substr(0,list.size()-1)+"]").size()==256);
    return 0;
}
