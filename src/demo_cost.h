#pragma once
#include "cost.h"

namespace qb {
// Synthetic figures only for --demo and rendering tests.
inline CostSummary demoCosts(bool fixedValues=false) {
    CostSummary c;
    const auto today=cost::localDate(std::time(nullptr));
    for (int i=0;i<30;++i) {
        auto& day=c.days.emplace_back();
        day.date=cost::date(today-std::chrono::days{29-i});
        if (fixedValues) {
            day.input=(i*7%11)<4?799:325;
            day.usd=day.input;
            continue;
        }
        day.usd=i==29?341.60:i==28?792:3719.93*(1+i*11%28)/406;
        day.input=i==29?442000000:i==28?792000000:11000000LL*(1+i*11%28);
    }
    c.today=c.latest=c.days.back();
    if (fixedValues) {
        // Independent display fixtures, not a billing ledger.
        c.week.usd=c.month.usd=799;
        c.week.input=c.month.input=799;
        c.weekIncomplete=false;
        return c;
    }
    c.week.usd=79.76;
    c.week.input=71000000;
    c.month.usd=4853.53;
    c.month.input=5700000000;
    return c;
}
}
