#pragma once
#include "quota.h"
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <vector>

namespace qb {
// Adapted from CodexBar UsagePace and HistoricalUsagePace, see NOTICE.txt.
struct Pace {
    double expectedUsed;
    int deficit;
    int64_t runsOutIn; // seconds, zero for enough until reset (or already empty)
    double risk=-1;
};
inline Pace paceResult(double expected,double actual,double eta,double risk=-1) {
    double delta=actual-expected;
    return {expected,std::abs(delta)<=2?0:int(std::round(delta)),eta>0?std::max<int64_t>(1,int64_t(eta)):0,risk};
}

class PaceHistory {
    static constexpr int64_t week=604800;
    struct Sample { int64_t at,reset; int used; }; // hundredths of one percent
    std::vector<Sample> samples;
    using Weighted=std::vector<std::pair<double,double>>;
    static double median(Weighted& values) {
        std::sort(values.begin(),values.end());
        double half=0;
        for (auto v:values) half+=v.second/2;
        for (auto v:values) if ((half-=v.second)<=0) return v.first;
        return values.back().first;
    }
public:
    bool observe(WindowData w,int64_t now) {
        if (!(w.remaining>=0 && w.remaining<=100) || w.reset<=now || w.reset>now+week) return false;
        Sample s{now,(w.reset+150)/300*300,int(std::round((100-w.remaining)*100))};
        if (!samples.empty()) {
            const auto& last=samples.back();
            if (s.at<last.at || (last.reset==s.reset && s.at-last.at<1800 && std::abs(s.used-last.used)<100)) return false;
        }
        std::erase_if(samples,[&](auto& v){return v.at<now-8*week;});
        if (samples.size()>=4096) samples.erase(samples.begin());
        samples.push_back(s);
        return true;
    }
    std::string encode() const {
        std::string out;
        for (auto& s:samples) out+=std::to_string(s.at)+" "+std::to_string(s.reset)+" "+std::to_string(s.used)+"\n";
        return out;
    }
    void decode(std::string_view raw) {
        samples.clear();
        if (raw.size()>150000) return;
        while (!raw.empty() && samples.size()<4096) {
            auto end=raw.find('\n');
            if (end==raw.npos || end>40) break;
            long long at=0,reset=0;
            int used=0;
            if (std::sscanf(std::string(raw.substr(0,end)).c_str(),"%11lld %11lld %5d",&at,&reset,&used)!=3 ||
                at<=0 || reset<at-150 || reset>at+week+150 || used<0 || used>10000 ||
                (!samples.empty() && at<samples.back().at)) { samples.clear(); return; }
            samples.push_back({at,reset,used});
            raw.remove_prefix(end+1);
        }
    }
    std::optional<Pace> forecast(WindowData w,int64_t now) const {
        const double elapsed=double(now+week-w.reset)/3600;
        const double actual=100-w.remaining;
        const int64_t current=(w.reset+150)/300*300;
        double weights=0,squares=0,runs=0;
        Weighted lower,upper,etas;
        for (size_t i=0,j;i<samples.size();i=j) {
            auto end=samples[i].reset,start=end-week;
            j=i+1;
            while (j<samples.size() && samples[j].reset==end) ++j;
            if (j-i<6 || end>=current || end>now+150 || end<now-8*week || samples[i].at>start+86550) continue;
            if (samples[j-1].at<end-86400) {
                size_t k=i;
                while (k<j && samples[k].used<10000) ++k;
                if (k==i || k==j || std::any_of(samples.begin()+k,samples.begin()+j,
                    [](auto& s){return s.used!=10000;})) continue;
            }
            // Reconstruct cumulative demand on the upstream hourly grid.
            double curve[169]={},peak=0,prior=0;
            int cap=0;
            size_t k=i;
            for (int h=1;h<=168;h++) {
                auto at=start+h*3600;
                while (k<j && (samples[k].at<=at || h==168)) {
                    peak=std::max(peak,samples[k].used/100.);
                    prior=double(samples[k++].at-start);
                }
                double u=peak;
                if (k<j) u+=(h*3600-prior)/(samples[k].at-start-prior)*std::max(0.,samples[k].used/100.-peak);
                curve[h]=std::max(curve[h-1],u);
                if (!cap && curve[h]>=100) cap=h;
            }
            double weight=std::exp(-double(current-end)/(3*week));
            weights+=weight;
            squares+=weight*weight;
            int n=std::clamp(int(elapsed),0,167);
            lower.emplace_back(curve[n],weight);
            upper.emplace_back(curve[n+1],weight);
            if (cap) for (int h=cap+1;h<=168;h++) curve[h]=100.*h/cap;
            double base=curve[n]+(curve[n+1]-curve[n])*(elapsed-n);
            double target=base+w.remaining;
            if (target>curve[168]+1e-8) continue;
            runs+=weight;
            for (int h=n+1;h<=168;h++) if (curve[h]>=target-1e-8) {
                double crossing=h-1+(target-curve[h-1])/std::max(1e-8,curve[h]-curve[h-1]);
                etas.emplace_back(std::max(0.,(crossing-elapsed)*3600),weight);
                break;
            }
        }
        if (lower.size()<3 || !squares) return {};
        double mix=std::clamp((weights*weights/squares-2)/6,0.,1.);
        auto blend=[&](Weighted& v,int h) {
            double linear=h*100./168;
            return linear+mix*std::min(0.,median(v)-linear);
        };
        int h=int(elapsed);
        double expected=blend(lower,h)*(1-(elapsed-h))+blend(upper,h+1)*(elapsed-h);
        double probability=actual>=100?1.:(runs+0.5)/(weights+1.);
        double seconds=(actual<100 && probability>=0.5 && !etas.empty())?median(etas):0;
        return paceResult(expected,actual,seconds,lower.size()>=5?probability:-1.);
    }
};

inline std::optional<Pace> pace(WindowData w,int minutes,int64_t now,int workdays=0,const PaceHistory* history=nullptr) {
    const int64_t duration=minutes*60LL;
    if (!(w.remaining>=0 && w.remaining<=100) || minutes<=0 || w.reset<=now || w.reset>now+duration) return {};
    const auto start=w.reset-duration;
    if ((now-start)*100<3*duration) return {};
    if (!workdays && minutes==10080 && history)
        if (auto prediction=history->forecast(w,now)) return prediction;
    const double actual=100-w.remaining;
    // Split a seven-day window at local midnights, including DST changes.
    struct Span { int64_t from,to; };
    Span spans[10]{};
    int count=0;
    if (minutes==10080 && workdays>=4 && workdays<7) {
        for (int64_t at=start;at<w.reset && count<10;) {
            std::time_t t=at;
            tm day{};
#ifdef _WIN32
            if (localtime_s(&day,&t)) return {};
#else
            if (!localtime_r(&t,&day)) return {};
#endif
            const bool active=day.tm_wday && day.tm_wday<=workdays;
            day.tm_mday++;
            day.tm_hour=day.tm_min=day.tm_sec=0;
            day.tm_isdst=-1;
            auto next=std::min<int64_t>(std::mktime(&day),w.reset);
            if (next<=at) return {};
            if (active) spans[count++]={at,next};
            at=next;
        }
    } else spans[count++]={start,w.reset};
    int64_t elapsed=0,total=0;
    for (int i=0;i<count;++i) {
        auto [from,to]=spans[i];
        total+=to-from;
        elapsed+=std::clamp(now,from,to)-from;
    }
    if (!total || (!elapsed && actual>0)) return {};
    double seconds=0;
    if (actual>0 && w.remaining>0) {
        double budget=w.remaining*elapsed/actual;
        if (budget<total-elapsed) for (int i=0;i<count;i++) {
            auto from=std::max(now,spans[i].from),to=spans[i].to;
            if (from>=to) continue;
            if (budget<=to-from) { seconds=from-now+budget; break; }
            budget-=to-from;
        }
    }
    return paceResult(100.*elapsed/total,actual,seconds);
}
}
