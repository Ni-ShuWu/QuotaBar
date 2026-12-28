#pragma once
#include "pace.h"
#include <string_view>

namespace qb {
// The same severity applies to used and remaining views. A nearly empty
// window on schedule near its reset is different from an early exhaustion.
enum class QuotaTone { Normal, Tight, Critical };
inline QuotaTone quotaTone(double remaining,const std::optional<Pace>& pace) {
    if (remaining<=0 || (pace && pace->runsOutIn>0 && (remaining<=10 || pace->runsOutIn<=3600)))
        return QuotaTone::Critical;
    if (pace ? (pace->deficit>0 || pace->runsOutIn>0) : remaining<=10)
        return QuotaTone::Tight;
    return QuotaTone::Normal;
}

// Reports can omit the currency, so hide untyped numbers too. Keep explicit
// percentages, request counts and plain status messages readable.
inline bool privateAmount(std::string_view text) {
    if (text.find_first_of("0123456789")==text.npos) return false;
    if (text.ends_with(" 次") || text.starts_with("本月已用  ·  Kimi Code ")) return false;
    // A report can contain a balance and a percentage on the same line.
    return !text.ends_with('%') || text.find_first_not_of("0123456789.+- %")!=text.npos;
}
}
