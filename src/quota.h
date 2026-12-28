#pragma once
#include "subscription.h"
#include <yyjson.h>
#include <cstdint>
#include <memory>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>

namespace qb {
using Doc = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
// Accept a single UTF-8 BOM only on the local files which permit it. Leave
// the caller's writable padding in place for in-situ decoding.
inline yyjson_doc* readJsonFile(const char* data,size_t size,yyjson_read_flag flags=0) {
    if (size>=3 && std::string_view(data,3)=="\xEF\xBB\xBF") { data+=3; size-=3; }
    return yyjson_read(data,size,flags);
}
inline Doc parse(std::string_view s) {
    return Doc(yyjson_read(s.data(), s.size(), 0), yyjson_doc_free);
}
struct WindowData {
    double remaining = -1;
    int64_t reset = 0;
};
// Percentage points above (+) or below (-) a uniform weekly budget.
inline std::optional<int> weeklyPace(WindowData w,int64_t now) {
    constexpr int64_t week=7*24*3600;
    if (w.remaining<0 || w.remaining>100 || w.reset<=now || w.reset>now+week) return {};
    const double left=100.0*(w.reset-now)/week;
    if (left>97) return {};
    return int(std::round(left-w.remaining));
}
struct Period {
    const wchar_t *label, *shortName;
    bool weekly;
};
struct Usage {
    WindowData five, week;
    const wchar_t* error = nullptr;
    const wchar_t* plan = L"";
    Subscription subscription{};

    // All views use the same set of reported periods. Zero is valid quota.
    template<class F> void eachWindow(F visit) const {
        if (five.remaining >= 0) visit(Period{L"5 小时",L"5h",false},five);
        if (week.remaining >= 0) visit(Period{L"每周",L"7d",true},week);
    }
};
inline Usage decode(std::string_view body, int64_t now,std::string_view expectedId={}) {
    auto doc = parse(body);
    auto root = yyjson_doc_get_root(doc.get());
    auto limits = yyjson_obj_get(root, "rate_limit");
    Usage result;
    if (!expectedId.empty() && !sub_detail::matches(root,expectedId)) {
        result.error=L"额度响应账号与当前登录不符";
        return result;
    }
    auto plan = yyjson_obj_get(root,"plan_type");
    if (yyjson_equals_str(plan,"pro")) result.plan=L"Pro";
    else if (yyjson_equals_str(plan,"plus")) result.plan=L"Plus";
    else if (yyjson_equals_str(plan,"free")) result.plan=L"Free";
    else if (yyjson_equals_str(plan,"team")) result.plan=L"Team";
    else if (yyjson_equals_str(plan,"business")) result.plan=L"Business";
    else if (yyjson_equals_str(plan,"enterprise")) result.plan=L"Enterprise";
    if (!yyjson_equals_str(plan,"free")) {
        auto subscription=yyjson_obj_get(root,"subscription");
        if (expectedId.empty() || sub_detail::matches(subscription,expectedId))
            result.subscription=sub_detail::active(subscription);
        if (!result.subscription) result.subscription=sub_detail::active(root);
    }
    for (bool primary : {true,false}) {
        auto w = yyjson_obj_get(limits, primary ? "primary_window" : "secondary_window");
        auto period = yyjson_obj_get(w, "limit_window_seconds");
        auto seconds = yyjson_is_null(period) || !period ? (primary ? 18000 : 604800)
                                                       : yyjson_get_sint(period);
        auto used = yyjson_obj_get(w, "used_percent");
        double n = yyjson_get_num(used);
        if (!yyjson_is_num(used) || !(n >= 0 && n <= 100)) continue;
        auto reset = yyjson_get_sint(yyjson_obj_get(w, "reset_at"));
        auto delay = yyjson_get_sint(yyjson_obj_get(w, "reset_after_seconds"));
        if (reset <= 0 && delay >= 0 && delay <= 604800 &&
            yyjson_is_int(yyjson_obj_get(w,"reset_after_seconds"))) reset = now + delay;
        WindowData data{100-n,reset};
        if (seconds == 18000) result.five = data;
        if (seconds == 604800) result.week = data;
    }
    if (result.five.remaining < 0 && result.week.remaining < 0)
        result.error = L"未找到可识别的 Codex 额度窗口";
    return result;
}
inline bool headerSafe(std::string_view s) {
    if (s.empty() || s.size() > 16384) return false;
    for (unsigned char c : s) if (c < 33 || c > 126) return false;
    return true;
}
}
