#pragma once
#include <yyjson.h>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace qb {
using Doc = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
inline Doc parse(std::string_view s) {
    return Doc(yyjson_read(s.data(), s.size(), 0), yyjson_doc_free);
}
struct WindowData {
    double remaining = -1;
    int64_t reset = 0;
};
struct Usage {
    WindowData five, week;
    const wchar_t* error = nullptr;
};
inline Usage decode(std::string_view body, int64_t now) {
    auto doc = parse(body);
    auto limits = yyjson_obj_get(yyjson_doc_get_root(doc.get()), "rate_limit");
    Usage result;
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
