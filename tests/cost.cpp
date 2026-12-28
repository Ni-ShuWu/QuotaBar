#include "cost.h"
#include <fstream>

namespace fs=std::filesystem;
#define CHECK(x) do { if (!(x)) { std::printf("Check failed on line %d: %s\n",__LINE__,#x); return 1; } } while (0)

namespace {
struct Temp {
    fs::path root=fs::temp_directory_path()/("quotabar-cost-test-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    bool created=fs::create_directory(root);
    ~Temp(){ std::error_code ec; if (created) fs::remove_all(root,ec); }
};
std::string stamp(int64_t epoch) {
    time_t sec=time_t(epoch);
    std::tm t{};
#ifdef _WIN32
    gmtime_s(&t,&sec);
#else
    gmtime_r(&sec,&t);
#endif
    char time[40];
    std::strftime(time,sizeof time,"%Y-%m-%dT%H:%M:%SZ",&t);
    return time;
}
std::string event(int64_t sec,const char* info) {
    return "{\"timestamp\":\""+stamp(sec)+"\",\"type\":\"event_msg\",\"payload\":{\"type\":\"token_count\",\"info\":{"+info+"}}}\n";
}
bool nearValue(double a,double b) {return std::abs(a-b)<1e-10;}
}

int main() {
    using namespace qb;
    Temp temp;
    CHECK(temp.created);
    auto home=temp.root;
    std::tm t{};
    t.tm_year=126; t.tm_mon=11; t.tm_mday=17; t.tm_hour=12; t.tm_isdst=-1;
    int64_t now=std::mktime(&t);
    int64_t reset=now+5*86400;
    auto start=reset-7*86400;
    CostScanner scanner;
    CHECK(scanner.scan(home,now).partial);
    auto dir=home/"sessions"/"2026"/"12"/"17";
    fs::create_directories(dir);
    auto archived=home/"archived_sessions";
    fs::create_directories(archived);
    auto path=dir/"rollout-test.jsonl";
    auto first=event(start-1,R"("total_token_usage":{"input_tokens":100,"output_tokens":20,"cached_input_tokens":80})");
    auto second=event(start,R"("total_token_usage":{"input_tokens":200,"output_tokens":40,"cached_input_tokens":140})");
    auto third=event(now-1,R"("total_token_usage":{"input_tokens":250,"output_tokens":45,"cache_read_input_tokens":150},
        "last_token_usage":{"input_tokens":50,"output_tokens":5,"cached_input_tokens":10,"reasoning_output_tokens":4})");
    auto newline=third.find('\n');
    third.erase(newline,1);
    std::ofstream(path)<<R"({"type":"session_meta","payload":{"id":"session-1"}})"<<'\n'
        <<R"({"type":"turn_context","payload":{"model":"gpt-5.4"}})"<<'\n'
        <<first<<second<<second
        <<R"({"type":"turn_context","payload":{"model":"openai/gpt-5-mini-2025-08-07"}})"<<'\n'
        <<third;
    fs::copy_file(path,archived/"copy.jsonl");
    auto result=scanner.scan(home,now,reset);
    CHECK(result.days.size()==30 && result.today.date=="2026-12-17");
    CHECK(result.today.tokens()==55 && result.today.cached==10 && result.today.output==5);
    CHECK(nearValue(result.today.usd,(40*.25+10*.025+5*2)/1e6));
    CHECK(result.latest.date==result.today.date && result.latest.tokens()==55);
    CHECK(!result.partial && !result.weekEstimated && !result.weekIncomplete);
    CHECK(result.week.tokens()==175 && result.week.cached==70 && result.month.tokens()==295);
    CHECK(nearValue(result.week.usd,(40*2.5+60*.25+20*15)/1e6+result.today.usd));
    CHECK(result.days[27].tokens()==240 && result.days[28].tokens()==0);
    CHECK(scanner.scan(home,now).weekEstimated && scanner.scan(home,now).week.tokens()==295);

    // Appended records retain the previous counters and model. No duplicate billing.
    std::ofstream(path,std::ios::app)<<event(now,R"("total_token_usage":{"input_tokens":300,"output_tokens":50,"cached_input_tokens":160})");
    CHECK(scanner.scan(home,now).today.tokens()==110);
    CHECK(scanner.scan(home,now).today.tokens()==110);
    fs::remove(archived/"copy.jsonl");
    std::ofstream(path,std::ios::app)<<event(now,R"("model":"custom-model","last_token_usage":{"input_tokens":7,"output_tokens":2})");
    auto unknown=scanner.scan(home,now,reset);
    CHECK(unknown.today.tokens()==119 && unknown.today.unknown && unknown.month.unknown && unknown.weekIncomplete);
    CHECK(nearValue(unknown.today.usd,result.today.usd*2));

    // Rewriting a file discards cached events. A request-level record, a duplicate
    // response and its legacy mirror together describe just one request.
    auto request="{\"timestamp\":\""+stamp(now)+R"(","type":"token_usage_record","payload":{"thread_id":"one","response_id":"r1","model":"gpt-5.4","usage":{"input_tokens":10,"output_tokens":20},"thread_token_usage":{"input_tokens":10,"output_tokens":20}}})";
    std::ofstream(path)<<request<<'\n'<<request<<'\n'
        <<event(now,R"("total_token_usage":{"input_tokens":10,"output_tokens":20},"last_token_usage":{"input_tokens":10,"output_tokens":20})");
    auto native=scanner.scan(home,now);
    CHECK(native.month.tokens()==30 && native.weekIncomplete && nearValue(native.today.usd,325e-6));
    std::ofstream(path,std::ios::app)<<"{\"type\":\"token_count\"";
    CHECK(scanner.scan(home,now).partial);

    std::ofstream(path)<<event(now-40*86400,R"("model":"gpt-5.4","last_token_usage":{"input_tokens":10,"output_tokens":10})");
    auto old=scanner.scan(home,now);
    CHECK(old.today.tokens()==0 && old.month.tokens()==0 && old.latest.tokens()==20);
    fs::remove(path);
    CHECK(scanner.scan(home,now).latest.date.empty());
    // Inherited fork history and a copied parent request are not new charges.
    std::ofstream(path)<<"{\"type\":\"session_meta\",\"payload\":{\"id\":\"child\",\"forked_from_id\":\"one\",\"timestamp\":\""
        <<stamp(now-30)<<"\"}}\n"
        <<event(now-100,R"("total_token_usage":{"input_tokens":100,"output_tokens":100})")
        <<request<<'\n'
        <<event(now,R"("model":"gpt-5.5","total_token_usage":{"input_tokens":120,"output_tokens":107})");
    auto fork=scanner.scan(home,now);
    CHECK(fork.today.tokens()==27 && !fork.today.unknown);
    // Replacing a same-size log and touching its mtime invalidates the state.
    std::ofstream(path)<<first;
    CHECK(scanner.scan(home,now).month.tokens()==120);
    auto before=fs::last_write_time(path);
    auto replaced=first;
    replaced.replace(replaced.find("100"),3,"300");
    std::ofstream(path)<<replaced;
    fs::last_write_time(path,before+std::chrono::seconds{2});
    CHECK(scanner.scan(home,now).month.tokens()==320);
    std::ofstream(path,std::ios::app)<<std::string(600000,'x')<<'\n'
        <<event(now,R"("model":"gpt-5.4","last_token_usage":{"input_tokens":10,"output_tokens":1})");
    CHECK(scanner.scan(home,now).today.tokens()==11);
    CHECK(nearValue(cost::price("gpt-5.4",{272000,2000,10},"",now),.67565));
    CHECK(nearValue(cost::price("gpt-5.4",{272001,2000,10},"",now),1.35123));
    CHECK(nearValue(cost::price("gpt-5.5",{100,80,5},"priority",now),725e-6));
    CHECK(cost::price("unknown",{10,0,10},"",now)<0);
    return 0;
}
