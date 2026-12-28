#include "pace.h"
#include "quota_presentation.h"
#define CHECK(a) do { if (!(a)) { std::printf("Failed at line %d\n",__LINE__);return 1; } } while(0)
int main() {
    using namespace qb;
    CHECK(quotaTone(5,Pace{95,0,0})==QuotaTone::Normal);
    CHECK(quotaTone(2,Pace{35,63,900})==QuotaTone::Critical);
    CHECK(quotaTone(50,Pace{30,20,7200})==QuotaTone::Tight);
    CHECK(quotaTone(0,std::nullopt)==QuotaTone::Critical);
    CHECK(privateAmount("2 USD · 10%") && privateAmount("¥ 23") && privateAmount("180.5"));
    CHECK(!privateAmount("33.33%") && !privateAmount("5h 约 13 / 20 次"));
    constexpr int64_t week=604800,now=1780000200;
    CHECK(!pace({20,now},10080,now));
    CHECK(!pace({20,now+week-100},10080,now));
    CHECK(!pace({20,now+week+60},10080,now));
    CHECK(!pace({-1,now+3600},300,now));
    auto example=pace({56,now+6*86400+16*3600},10080,now);
    CHECK(example && example->deficit==39 && example->runsOutIn>=36654 && example->runsOutIn<=36655);
    auto slow=pace({70,now+9000},300,now);
    CHECK(slow && slow->deficit==-20 && slow->runsOutIn==0);
    CHECK(pace({51,now+9000},300,now)->deficit==0);
    std::tm monday{};
    monday.tm_year=126; monday.tm_mon=0; monday.tm_mday=5; monday.tm_isdst=-1;
    auto start=std::mktime(&monday);
    auto work=pace({70,start+week},10080,start+2*86400,5);
    CHECK(work && work->expectedUsed==40 && work->deficit==-10);
    auto weekend=pace({10,start+week},10080,start+6*86400,5);
    CHECK(weekend && weekend->expectedUsed==100 && weekend->runsOutIn==0);

    PaceHistory history;
    for (int i=5;i>0;--i) {
        auto reset=now+week/2-i*week;
        for (int j=0;j<7;++j) CHECK(history.observe({100.-j*10,reset},reset-week+j*86400+3600));
        if (i==4) CHECK(!history.forecast({25,now+week/2},now));
    }
    PaceHistory restored;
    restored.decode(history.encode());
    CHECK(restored.encode()==history.encode());
    auto predicted=pace({25,now+week/2},10080,now,0,&restored);
    CHECK(predicted && predicted->expectedUsed<50 && predicted->risk>0.5 && predicted->runsOutIn>0);
    CHECK(pace({25,now+week/2},10080,now,7,&restored)->expectedUsed==50);
    restored.decode("invalid");
    CHECK(restored.encode().empty());
    return 0;
}
