#pragma once
#include "agy.h"
#include <ctime>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>

namespace qb {
struct CostDay {
    std::string date;
    int64_t input=0,cached=0,output=0;
    double usd=0;
    bool unknown=false;
    int64_t tokens() const { return input+output; }
};
struct CostSummary {
    CostDay today,latest,week,month;
    std::vector<CostDay> days;
    bool partial=false,weekEstimated=true,weekIncomplete=true;
};

namespace cost {
namespace fs=std::filesystem;
struct Counts {
    int64_t in=0,cache=0,out=0;
    bool operator==(const Counts&) const =default;
    bool covers(Counts b) const { return in>=b.in && cache>=b.cache && out>=b.out; }
    Counts growth(Counts b) const {
        return {in>b.in?in-b.in:0,cache>b.cache?cache-b.cache:0,out>b.out?out-b.out:0};
    }
};
struct Event {
    int64_t time;
    Counts n;
    double usd; // -1 means unavailable, not a free request.
};
inline std::string text(yyjson_val* o,const char* key) {
    return yyjson_get_len(yyjson_obj_get(o,key))<=160 ? trimmed(field(o,key)) : "";
}

inline double price(std::string_view model,Counts n,std::string_view tier,int64_t time) {
    // CodexBar CostUsagePricing.swift fallback list, USD per million tokens.
    struct Rate { const char* name; double input,cache,output; bool large; double fast; };
    static constexpr Rate rates[]={
        {"gpt-5",1.25,.125,10,false,0},{"gpt-5-codex",1.25,.125,10,false,0},
        {"gpt-5-mini",.25,.025,2,false,0},{"gpt-5-nano",.05,.005,.4,false,0},
        {"gpt-5-pro",15,15,120,false,0},{"gpt-5.1",1.25,.125,10,false,0},
        {"gpt-5.1-codex",1.25,.125,10,false,0},{"gpt-5.1-codex-max",1.25,.125,10,false,0},
        {"gpt-5.1-codex-mini",.25,.025,2,false,0},{"gpt-5.2",1.75,.175,14,false,0},
        {"gpt-5.2-codex",1.75,.175,14,false,0},{"gpt-5.2-pro",21,21,168,false,0},
        {"gpt-5.3-codex",1.75,.175,14,false,0},{"gpt-5.3-codex-spark",0,0,0,false,0},
        {"gpt-5.4",2.5,.25,15,true,2},{"gpt-5.4-mini",.75,.075,4.5,false,2},
        {"gpt-5.4-nano",.2,.02,1.25,false,0},{"gpt-5.4-pro",30,30,180,true,0},
        {"gpt-5.5",5,.5,30,true,2.5},{"gpt-5.5-pro",30,30,180,true,0},
        {"gpt-5.6-sol",4,.4,20,true,2},{"gpt-5.6-terra",2,.2,12,true,2},
        {"gpt-5.6-luna",.2,.02,1.2,true,2},{"gpt-5.5-cyber",12.5,1.25,75,false,0},
        {"gpt-5.6-cyber",12.5,1.25,75,false,0},{"gpt-6-astra",10,1,50,true,2},
        {"gpt-6-sol",2,.2,10,true,0},{"gpt-6-luna",.1,.01,.5,true,2},
        {"gpt-6.1-sol",2,.1,10,true,2},{"gpt-6.1-terra",1,.05,5,true,2},
        {"gpt-6.2-astra",8,.4,40,true,2},{"gpt-6.3-astra",8,.4,40,true,2},
        {"gpt-6.2-sol",2,.1,10,true,2}
    };
    if (model.starts_with("openai/")) model.remove_prefix(7);
    if (model.size()>11) {
        auto suffix=model.substr(model.size()-11);
        if (suffix[0]=='-' && suffix[5]=='-' && suffix[8]=='-' &&
            suffix.find_first_not_of("0123456789-")==suffix.npos) model.remove_suffix(11);
    }
    if (model=="gpt-5.6" || model=="gpt-daybreak-blue-latest") model="gpt-5.6-sol";
    if (model=="gpt-reserve") model="gpt-5.6-luna";
    if (model=="gpt-daybreak-red-latest") model="gpt-5.6-cyber";
    for (auto& r:rates) if (model==r.name) {
        double scale=1;
        if (tier=="priority" || tier=="fast") {
            if (!r.fast || (n.in>272000 && !model.starts_with("gpt-6"))) return -1;
            scale=r.fast;
        } else if (tier=="ultrafast") {
            if (model=="gpt-6-astra" || model=="gpt-6.1-sol") scale=6;
            else if (model=="gpt-6.2-astra" || model=="gpt-6.2-sol") scale=time<1803888000?3:6;
            else return -1;
        }
        bool large=r.large && n.in>272000;
        return (((n.in-n.cache)*r.input+n.cache*r.cache)*(large?2:1)+
            n.out*r.output*(large?1.5:1))*scale/1000000;
    }
    return -1;
}

inline std::optional<Counts> readCounts(yyjson_val* row,bool& partial) {
    if (!row || yyjson_is_null(row)) return {};
    bool bad=!yyjson_is_obj(row);
    auto value=[&](const char* k) -> int64_t {
        auto v=yyjson_obj_get(row,k);
        if (!v) return 0;
        auto x=number(v);
        if (x<0 || x>1e12 || x!=std::floor(x)) { bad=true; return 0; }
        return int64_t(x);
    };
    Counts n{value("input_tokens"),(std::max)(value("cached_input_tokens"),value("cache_read_input_tokens")),
        value("output_tokens")};
    if (bad || (!yyjson_obj_get(row,"input_tokens") && !yyjson_obj_get(row,"output_tokens"))) {
        partial=true;
        return {};
    }
    if (n.cache>n.in) { n.cache=n.in; partial=true; }
    return n;
}

inline uint64_t fingerprint(std::string_view bytes) {
    uint64_t v=14695981039346656037ULL;
    for (unsigned char c:bytes) v=(v^c)*1099511628211ULL;
    return v;
}
struct File {
    fs::file_time_type modified{};
    uintmax_t bytes=0;
    uint64_t tail=0;
    bool partial=false,completeLine=false,seen=false;
    std::string id,model,tier;
    std::set<uint64_t> requests;
    std::vector<Event> events;
    Counts high{};
    bool hasHigh=false,forked=false;
    int64_t forkTime=0;

    void line(std::string_view raw) {
        auto first=raw.find_first_not_of(" \t\r");
        if (first==raw.npos) return;
        if (raw[first]!='{') { partial=true; return; }
        if (raw.find("token_count")==raw.npos && raw.find("token_usage_record")==raw.npos &&
            raw.find("turn_context")==raw.npos && raw.find("session_meta")==raw.npos &&
            raw.find("thread_settings_applied")==raw.npos) return;
        auto doc=parse(raw);
        if (!doc) { partial=true; return; }
        auto root=yyjson_doc_get_root(doc.get());
        auto type=text(root,"type");
        auto p=yyjson_obj_get(root,"payload");
        auto info=yyjson_obj_get(p,"info");
        auto stamp=isoTime(text(root,"timestamp"));
        if (type=="session_meta") {
            id=text(p,"id");
            for (auto key:{"forked_from_id","forkedFromId","parent_session_id","parentSessionId"})
                if (!text(p,key).empty()) forked=true;
            if (forked) {
                forkTime=isoTime(text(p,"timestamp"));
                if (!forkTime) forkTime=stamp;
            }
            model=text(p,"model");
            tier=text(p,"service_tier");
            return;
        }
        auto kind=text(p,"type");
        if (type=="event_msg" && kind=="thread_settings_applied") {
            tier=text(yyjson_obj_get(p,"thread_settings"),"service_tier");
            return;
        }
        if (type=="turn_context") {
            if (yyjson_obj_get(p,"service_tier")) tier=text(p,"service_tier");
            for (auto src:{p,info}) for (auto name:{"model","model_name"}) {
                if (yyjson_obj_get(src,name)) { model=text(src,name); return; }
            }
            return;
        }
        bool native=type=="token_usage_record";
        if (!native && (type!="event_msg" || kind!="token_count" || !yyjson_is_obj(info))) return;
        auto last=readCounts(yyjson_obj_get(native?p:info,native?"usage":"last_token_usage"),partial);
        auto total=readCounts(yyjson_obj_get(native?p:info,native?"thread_token_usage":"total_token_usage"),partial);
        if (!last && !total) return;
        if (native) {
            auto thread=text(p,"thread_id");
            if (!id.empty() && !thread.empty() && id!=thread) return;
            auto response=text(p,"response_id");
            if (!last || response.empty()) { partial=true; return; }
            if (!requests.insert(fingerprint(response)).second) return;
        }
        // A repeated cumulative snapshot is often a rate-limit update or an
        // event_msg mirror of the new per-request record. Never lower the watermark.
        Counts n=last.value_or(Counts{});
        if (total) {
            auto growth=total->growth(high);
            if (hasHigh) {
                if (!total->covers(high)) partial=true;
                if (!last) n=growth;
                else n={(std::min)(growth.in,last->in),(std::min)(growth.cache,last->cache),
                        (std::min)(growth.out,last->out)};
                if (last && !last->covers(growth)) partial=true;
            } else if (!last) {
                if (forked && stamp>=forkTime) partial=true;
                else n=*total;
            } else if (*total!=*last && !forked) partial=true;
            high.in+=growth.in; high.cache+=growth.cache; high.out+=growth.out;
        } else {
            high.in+=n.in; high.cache+=n.cache; high.out+=n.out;
        }
        hasHigh=true;
        if (!stamp) { partial=true; return; }
        if (stamp<forkTime || (!n.in && !n.out)) return;
        n.cache=(std::min)(n.in,n.cache);
        auto active=text(info,"model");
        if (active.empty()) active=text(info,"model_name");
        if (active.empty()) active=text(p,"model");
        if (active.empty()) active=text(root,"model");
        if (active.empty()) active=model;
        auto service=text(p,"service_tier");
        events.push_back({stamp,n,price(active,n,service.empty()?tier:service,stamp)});
    }
};

// Retain only token events and parser state. No log text or message bodies
// survive a scan. A tail check catches replacement during apparent append.
inline bool seek(FILE* f,uintmax_t offset) {
#ifdef _WIN32
    return _fseeki64(f,int64_t(offset),SEEK_SET)==0;
#else
    return fseeko(f,off_t(offset),SEEK_SET)==0;
#endif
}
inline bool update(const fs::path& path,File& file,size_t& budget) {
    std::error_code error;
    auto size=fs::file_size(path,error);
    if (error) return false;
    auto modified=fs::last_write_time(path,error);
    if (error) return false;
    auto old=(std::max)(file.events.size(),file.requests.size());
    if (old>budget) return false;
    if (file.bytes==size && file.modified==modified) { budget-=old; return true; }
#ifdef _WIN32
    auto handle=_wfopen(path.c_str(),L"rb");
#else
    auto handle=std::fopen(path.c_str(),"rb");
#endif
    if (!handle) return false;
    std::unique_ptr<FILE,decltype(&std::fclose)> owner(handle,std::fclose);
    char buf[32768];
    auto signature=[&](uintmax_t end) {
        auto count=size_t((std::min)(end,uintmax_t(2048)));
        if (!seek(handle,end-count) || std::fread(buf,1,count,handle)!=count) return uint64_t(0);
        return fingerprint({buf,count});
    };
    bool append=size>file.bytes && file.completeLine && file.tail && signature(file.bytes)==file.tail;
    if (!append) file=File{};
    auto tail=signature(size);
    if (!tail || !seek(handle,file.bytes)) return false;
    std::string line;
    bool skip=false;
    for (auto offset=file.bytes;offset<size;) {
        auto count=size_t((std::min)(size-offset,uintmax_t(sizeof buf)));
        if (std::fread(buf,1,count,handle)!=count) { file=File{}; return false; }
        offset+=count;
        file.completeLine=buf[count-1]=='\n';
        const char* p=buf;
        auto end=buf+count;
        while (p<end) {
            auto next=static_cast<const char*>(std::memchr(p,'\n',end-p));
            auto len=size_t((next?next:end)-p);
            if (!skip && line.size()+len>512*1024) {
                skip=true;
                if (line.find("token_count")!=line.npos || line.find("token_usage_record")!=line.npos)
                    file.partial=true;
                if (line.find("turn_context")!=line.npos) { file.partial=true; file.model.clear(); }
            }
            if (!skip) line.append(p,len);
            if (!next) break;
            if (!skip) file.line(line);
            if (file.events.size()>budget || file.requests.size()>budget) { file=File{}; budget=0; return false; }
            line.clear(); skip=false;
            p=next+1;
        }
    }
    if (!line.empty() && !skip) file.line(line);
    auto used=(std::max)(file.events.size(),file.requests.size());
    if (used>budget) { file=File{}; budget=0; return false; }
    budget-=used;
    file.tail=tail;
    file.bytes=size;
    file.modified=modified;
    return true;
}

using Day=std::chrono::sys_days;
inline Day localDate(int64_t epoch) {
    std::time_t stamp=std::time_t(epoch);
    std::tm t{};
#ifdef _WIN32
    if (localtime_s(&t,&stamp)) return {};
#else
    if (!localtime_r(&stamp,&t)) return {};
#endif
    return Day{std::chrono::year{t.tm_year+1900}/unsigned(t.tm_mon+1)/unsigned(t.tm_mday)};
}
inline std::string date(Day d) {
    std::chrono::year_month_day ymd{d};
    char buf[24];
    std::snprintf(buf,sizeof buf,"%04d-%02u-%02u",int(ymd.year()),unsigned(ymd.month()),unsigned(ymd.day()));
    return buf;
}
inline void add(CostDay& day,const Event& e) {
    day.input+=e.n.in;
    day.cached+=e.n.cache;
    day.output+=e.n.out;
    if (e.usd<0) day.unknown=true;
    else day.usd+=e.usd;
}
} // namespace cost

class CostScanner {
    std::map<cost::fs::path,cost::File> cache;
public:
    CostSummary scan(const cost::fs::path& home,int64_t now=0,int64_t weeklyReset=0) {
        using namespace cost;
        using namespace std::chrono;
        if (!now) now=std::time(nullptr);
        CostSummary result;
        auto today=localDate(now),start=today-days{29};
        auto monday=today-days{weekday{today}.iso_encoding()-1};
        result.weekEstimated=weeklyReset<=now || weeklyReset-now>604800;
        auto boundary=result.weekEstimated?0:weeklyReset-604800;
        result.week.date=date(result.weekEstimated?monday:localDate(boundary));
        result.month.date=date(start);
        for (int i=0;i<30;++i) result.days.push_back({date(start+days{i})});

        for (auto& entry:cache) entry.second.seen=false;
        std::map<fs::path,const File*> sessions;
        size_t budget=500000;
        bool found=false;
        for (auto name:{"sessions","archived_sessions"}) {
            if (home.empty()) break;
            std::error_code ec;
            auto root=home/name;
            auto status=fs::symlink_status(root,ec);
            if (ec==std::errc::no_such_file_or_directory) continue;
            if (ec || !fs::is_directory(status)) { result.partial=true; continue; }
            found=true;
            fs::recursive_directory_iterator it(root,ec),end;
            for (;!ec && it!=end;it.increment(ec)) {
                if (it.depth()>32) { it.disable_recursion_pending(); result.partial=true; continue; }
                auto& path=it->path();
                if (path.extension()!=".jsonl") continue;
                std::error_code err;
                auto st=it->symlink_status(err);
                if (err) { result.partial=true; continue; }
                if (!fs::is_regular_file(st)) continue;
                if (!budget || (cache.size()>=64000 && !cache.contains(path))) { result.partial=true; break; }
                auto& file=cache[path];
                if (!update(path,file,budget)) { result.partial=true; continue; }
                file.seen=true;
                // A live rollout may be copied to archived_sessions before deletion.
                auto key=file.id.empty()?path.filename():fs::path(std::to_string(fingerprint(file.id)));
                auto& best=sessions[key];
                if (!best || file.events.size()>best->events.size() ||
                    (file.events.size()==best->events.size() && file.modified>best->modified)) best=&file;
            }
            if (ec) result.partial=true;
        }
        std::erase_if(cache,[](const auto& entry){return !entry.second.seen;});
        if (!found) result.partial=true;
        bool history=false;
        Day latest{};
        for (auto& entry:sessions) {
            auto& file=*entry.second;
            result.partial|=file.partial;
            for (auto& event:file.events) {
                if (event.time>now) continue;
                auto d=localDate(event.time);
                if (d>latest) { latest=d; result.latest=CostDay{date(d)}; }
                if (d==latest) add(result.latest,event);
                if (d>=start && d<=today) {
                    add(result.month,event);
                    add(result.days[size_t((d-start).count())],event);
                }
                if (result.weekEstimated?d>=monday:event.time>=boundary) add(result.week,event);
                else history=true;
            }
        }
        result.today=result.days.back();
        result.weekIncomplete=!history || result.partial || result.week.unknown;
        return result;
    }
};
} // namespace qb
