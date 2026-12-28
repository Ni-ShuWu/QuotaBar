#pragma once
#include "agy.h"

namespace qb {
// Portable API and CodexBar report model. Timestamps are UTC epoch seconds.
// A gauge uses percentage points remaining. Text-only balances have no gauge.
struct Metric {
    std::string label;
    double remaining=-1;
    int64_t reset=0;
    std::string text;
    int minutes=0;
    bool blocked=false;
    int paceMinutes() const { return blocked?0:minutes; }
};
struct ServiceData {
    std::vector<Metric> metrics;
    std::string plan;
    std::string error;
    int64_t captured=0;
    Subscription subscription{};
};
struct ServiceSpec {
    const char *id,*name,*env,*host,*path,*authPrefix,*extraHeaders,*dashboard;
};
struct ImportedService {
    std::string id,name,account;
    ServiceData data;
};
}
