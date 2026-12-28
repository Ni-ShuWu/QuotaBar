#include "codexbar.h"
#include <cstdio>
#define CHECK(x) do { if (!(x)) { std::printf("Failed at line %d: %s\n",__LINE__,#x); return 1; } } while(0)
int main() {
    using namespace qb;
    constexpr std::string_view id="12345678-aaaa-bbbb-cccc-123456789abc";
    constexpr std::string_view second="12345678-aaaa-bbbb-cccc-123456789abd";
    constexpr int64_t day=1798761600; // 2027-01-01 UTC
    CHECK(subscriptionPath("")=="");
    CHECK(subscriptionPath("00000000-0000-0000-0000-000000000000")=="");
    CHECK(subscriptionPath("12345678-aaaa-bbbb-cccc-123456789abc&another=1")=="");
    CHECK(subscriptionPath("12345678-AAAA-BBBB-CCCC-123456789ABC")==
          "/backend-api/subscriptions?account_id=12345678-aaaa-bbbb-cccc-123456789abc");

    auto payload=R"({"active_until":"2027-01-01T08:00:00.345+08:00","will_renew":true,
        "account_id":"12345678-AAAA-BBBB-CCCC-123456789ABC"})";
    auto renew=decodeSubscription(payload,id);
    CHECK(renew && renew.renewsAt==day && !renew.expiresAt && !renew.activeUntil && !renew.dateOnly);
    CHECK(!decodeSubscription(payload,second));
    CHECK(!decodeSubscription(payload,""));
    auto expires=decodeSubscription(R"({"activeUntil":"2027-01-01T00:00:00Z","willRenew":false})",id);
    CHECK(expires && expires.expiresAt==day && !expires.renewsAt);
    for (auto bad:{"", "null", "[]", "<html>",
         R"({"active_until":"2027-02-29T00:00:00Z","will_renew":false})",
         R"({"active_until":"2027-01-01T00:00:00Z","will_renew":1})",
         R"({"active_until":"2027-01-01T00:00:00Z","will_renew":"true"})",
         R"({"active_until":"2027-01-01T00:00:00Z","will_renew":null})",
         R"({"active_until":"2027-01-01T00:00:00Z","will_renew":true,"account":{"id":"bad"}})",
         R"({"error":"denied","active_until":"2027-01-01T00:00:00Z","will_renew":true})",
         R"({"active_until":null,"will_renew":false})"})
        CHECK(!decodeSubscription(bad,id));

    auto body=R"({"plan_type":"pro","account_id":"12345678-aaaa-bbbb-cccc-123456789abc",
        "subscription":{"active_until":"2027-01-01T00:00:00Z","will_renew":true},
        "rate_limit":{"secondary_window":{"used_percent":21,"reset_at":12345678}}})";
    auto pro=decode(body,1000,id);
    CHECK(!pro.error && pro.subscription.renewsAt==day && pro.week.remaining==79 && pro.five.remaining<0);
    CHECK(decode(body,1000,second).error);
    auto free=decode(R"({"plan_type":"free","active_until":"2027-01-01T00:00:00Z","will_renew":true,
        "rate_limit":{"secondary_window":{"used_percent":25,"reset_at":12345678}}})",1000);
    CHECK(!free.error && !free.subscription);
    auto noDate=decode(R"({"plan_type":"pro","rate_limit":{"primary_window":{"used_percent":10,"reset_at":2000}}})",1000);
    CHECK(!noDate.error && !noDate.subscription);

    // Synthetic, unsigned fixture. Neither exp nor arbitrary account claims select a workspace.
    auto tokenSubscription=[](std::string_view account,std::string_view token) {
        auto doc=parse(std::string(R"({"account_id":")")+std::string(account)+R"(","id_token":")"+std::string(token)+R"("})");
        return codexTokenSubscription(yyjson_doc_get_root(doc.get()));
    };
    auto token="fixture.eyJodHRwczovL2FwaS5vcGVuYWkuY29tL2F1dGgiOnsiY2hhdGdwdF9hY2NvdW50X2lkIjoiMTIzNDU2NzgtYWFhYS1iYmJiLWNjY2MtMTIzNDU2Nzg5YWJjIiwiY2hhdGdwdF9zdWJzY3JpcHRpb25fYWN0aXZlX3VudGlsIjoiMjAyNy0wMS0wMVQwMDowMDowMFoifSwiZXhwIjoxMDAwfQ.fixture";
    auto fallback=tokenSubscription(id,token);
    CHECK(fallback.activeUntil==day && !fallback.expiresAt && !fallback.renewsAt);
    CHECK(!tokenSubscription(second,token) && !tokenSubscription("",token));
    for (auto invalid:{"", "one", "a.b", "a.***.b", ".e30.c", "a.e30.b", "a.eyJleHAiOjEwMDB9.c"})
        CHECK(!tokenSubscription(id,invalid));

    auto report=decodeCodexBar(R"([
        {"provider":"codex","usage":{"subscriptionRenewsAt":"2027-01-01T00:00:00Z","subscriptionRenewsAtIsDateOnly":true,
            "secondary":{"usedPercent":1,"windowMinutes":10080}}},
        {"provider":"claude","usage":{"subscriptionExpiresAt":"2027-01-01","primary":{"usedPercent":20}}},
        {"provider":"codex","usage":{"secondary":{"usedPercent":3,"resetsAt":"2027-01-01T00:00:00Z"}}},
        {"provider":"codex","usage":{"identity":{"accountID":"a"},"secondary":{"usedPercent":0}},
            "openaiDashboard":{"accountID":"a","subscriptionExpiresAt":"2027-01-01T00:00:00Z"}},
        {"provider":"codex","usage":{"identity":{"accountID":"a"},"secondary":{"usedPercent":4}},
            "openaiDashboard":{"accountID":"b","subscriptionExpiresAt":"2027-01-01T00:00:00Z"}}
    ])");
    CHECK(report.size()==5 && report[0].data.subscription.renewsAt==day && report[0].data.subscription.dateOnly);
    CHECK(report[1].data.subscription.expiresAt==day && report[1].data.subscription.dateOnly);
    CHECK(!report[2].data.subscription && report[2].data.metrics[0].reset==day);
    CHECK(report[3].data.subscription.expiresAt==day && !report[4].data.subscription);
    return 0;
}
