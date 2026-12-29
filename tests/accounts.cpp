#define NOMINMAX
#include "viewer.h"
#include "tokens_cli.h"
#include "windows_services.h"
#include <filesystem>
#include <thread>
#include <fstream>
namespace fs=std::filesystem;
// Exercise the real GUI executable as agy's silent stdin callback under cmd /c.
bool runCallback(const fs::path& root,const fs::path& binary) {
    auto copy=root/L"Quota Bar.exe";
    fs::copy_file(binary,copy);
    auto event=root/L"event.json",log=root/L"stdout.txt";
    std::ofstream(event)<<R"({"quota":{"gemini-5h":{"remaining_fraction":0.75}},"session":"private"})";
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
    qb::Handle input,output,child;
    input.h=CreateFileW(event.c_str(),GENERIC_READ,FILE_SHARE_READ,&sa,OPEN_EXISTING,0,nullptr);
    output.h=CreateFileW(log.c_str(),GENERIC_WRITE,0,&sa,CREATE_NEW,0,nullptr);
    STARTUPINFOW si{sizeof(si)};
    si.dwFlags=STARTF_USESTDHANDLES;
    si.hStdInput=input.h;
    si.hStdOutput=si.hStdError=output.h;
    PROCESS_INFORMATION pi{};
    auto command=qb::callbackCommand({},copy.wstring());
    auto n=MultiByteToWideChar(CP_UTF8,0,command.c_str(),-1,nullptr,0);
    std::wstring arg(n,0);
    MultiByteToWideChar(CP_UTF8,0,command.c_str(),-1,arg.data(),n);
    auto cmd=qb::env(L"ComSpec");
    auto line=L"\""+cmd+L"\" /d /c "+arg;
    if (!CreateProcessW(cmd.c_str(),line.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,root.c_str(),&si,&pi))
        return false;
    child.h=pi.hProcess;
    CloseHandle(pi.hThread);
    output.close();
    DWORD code=1;
    if (WaitForSingleObject(child.h,5000)!=WAIT_OBJECT_0 || !GetExitCodeProcess(child.h,&code) || code) return false;
    std::string data;
    auto path=qb::snapshotPath(L"current");
    auto snap=qb::loadSnapshot(path);
    return fs::file_size(log)==0 && qb::readSmallFile(path,data) && data.find("private")==data.npos &&
        snap.quota["gemini-5h"].fraction==0.75;
}
int wmain(int argc,wchar_t** argv) {
    if (argc!=3) return 1;
    auto root=fs::temp_directory_path() / (L"QuotaBar-test-"+std::to_wstring(GetCurrentProcessId()));
    if (!fs::create_directory(root)) return 2;
    auto exe=fs::absolute(argv[1]).wstring();
    qb::Profile red{(root/"red").wstring(),exe}, blue{(root/"blue").wstring(),exe};
    for (auto& p:{red,blue}) {
        auto dir=fs::path(p.home)/".gemini"/"antigravity-cli";
        fs::create_directories(dir);
        std::ofstream(dir/(p.home==red.home?"antigravity-oauth-token":"antigravity-oauth-token-unified"))<<"fixture";
        std::ofstream(fs::path(p.home)/"auth.json")<<"{\"tokens\":{\"access_token\":\""<<(p.home==red.home?"red":"blue")<<"\"}}";
    }
    SetEnvironmentVariableW(L"APPDATA",(root/L"Roaming").c_str());
    SetEnvironmentVariableW(L"USERPROFILE",(root/L"native").c_str());
    SetEnvironmentVariableW(L"HOME",L"original-home");
    SetEnvironmentVariableW(L"AGY_CLI_FORCE_FILE_TOKEN_STORAGE",nullptr);
    auto home=qb::env(L"USERPROFILE");
    SetEnvironmentVariableW(L"GEMINI_API_KEY",L"fixture");
    qb::Groups a,b;
    std::thread t1([&]{a=qb::queryAgy(red);});
    std::thread t2([&]{b=qb::queryAgy(blue);});
    t1.join();
    t2.join();
    qb::Secret one,two;
    bool ok=a.size()==1 && b.size()==1 && a.front().usage.week.remaining==25 &&
        b.front().usage.week.remaining==75 && qb::env(L"USERPROFILE")==home &&
        one.load(red.home) && two.load(blue.home) &&
        one.headers.find(L"Bearer red\r\n")!=std::wstring::npos &&
        two.headers.find(L"Bearer blue\r\n")!=std::wstring::npos;
    #define CHECK(x) do { if (!(x)) { std::printf("Failed at line %d\n",__LINE__); return 1; } } while(0)
    CHECK(ok);
    CHECK(qb::supportedVersion("1.5.22\n") && qb::supportedVersion("2.0.1"));
    CHECK(!qb::supportedVersion("1.5.21") && !qb::supportedVersion("1.5.22rc"));
    qb::Profile current{L"",exe};
    auto report=qb::fetchAgy(current);
    CHECK(!report.captured && report.groups.front().usage.week.remaining==50);
    auto new1=qb::newHome(),new2=qb::newHome();
    CHECK(!new1.empty() && new1!=new2 && new1.starts_with((root/L"Roaming"/L"QuotaBar"/L"Antigravity"/L"Profiles").wstring()));
    CHECK(qb::snapshotKey(red)!=qb::snapshotKey(blue) && qb::snapshotKey(current)==L"current");
    auto data=R"({"quota":{"gemini-5h":{"remaining_fraction":0.5}},"session_id":"secret"})";
    CHECK(!qb::capture(L"..\\test",data,100) && qb::capture(L"current",data,100));
    CHECK(qb::capture(L"current",data,110) && qb::capture(L"current","{}",130));
    CHECK(!qb::capture(L"current","{",150) && !qb::capture(L"current",std::string(1048577,' '),150));
    CHECK(qb::loadSnapshot(qb::snapshotPath(L"current")).captured==100);
    CHECK(qb::capture(L"current",data,161) && qb::capture(L"current",data,95));
    CHECK(qb::loadSnapshot(qb::snapshotPath(L"current")).captured==161);
    CHECK(!qb::fetchAgy(current).captured);
    current.exe=L"missing";
    report=qb::fetchAgy(current);
    CHECK(report.fallback && report.captured==161 && report.groups.front().usage.five.remaining==50);
    current.source=qb::Source::Cli;
    CHECK(qb::fetchAgy(current).groups.front().usage.error);
    current.source=qb::Source::StatusLine;
    CHECK(qb::fetchAgy(current).captured==161 && !qb::fetchAgy(current).fallback);
    red.source=qb::Source::StatusLine;
    CHECK(qb::fetchAgy(red).groups.front().usage.error);
    CHECK(qb::capture(qb::snapshotKey(red),data,200) && qb::fetchAgy(red).captured==200);
    auto settings=qb::settingsPath(current);
    CHECK(qb::replaceFile(settings,R"({"theme":"light","other":{"precise":12345678901234567890}})",false));
    CHECK(!qb::configureCallback(current,exe,true));
    std::string config;
    CHECK(qb::readSmallFile(settings,config) && config.find("12345678901234567890")!=config.npos);
    auto doc=qb::parse(config);
    auto obj=yyjson_doc_get_root(doc.get());
    CHECK(qb::field(obj,"theme")=="light" && qb::field(yyjson_obj_get(obj,"statusLine"),"command")==qb::callbackCommand(current,exe));
    CHECK(qb::configureCallback(current,L"C:\\another.exe",true));
    CHECK(!qb::configureCallback(current,exe,false));
    config.clear();
    CHECK(qb::readSmallFile(settings,config) && config.find("statusLine")==config.npos);
    CHECK(qb::replaceFile(settings,"{bad",true) && qb::configureCallback(current,exe,true));
    CHECK(!qb::configureCallback(red,exe,true) && qb::settingsPath(red)!=settings);
    CHECK(runCallback(root,fs::absolute(argv[2])));
    auto viewer=root/L"viewer test";
    fs::create_directories(viewer/L"lib");
    SetEnvironmentVariableW(L"AG_METER_STATE_DIR",viewer.c_str());
    auto state=viewer/L"accounts_v1.json";
    std::ofstream(state)<<R"({"activeAccountEmail":"active@example.org","deletedAccounts":{"gone@example.org":{}},"accounts":{
        "gone@example.org":{},"backup@example.org":{"lastQuotaUpdatedAtMs":123456000},
        "active@example.org":{"credential":{"fake":"not-output"},"quotaSnapshot":{"planTierKey":"pro","fetchedAtMs":1000000,"staleThresholdMs":180000,
            "pools":[{"title":"Gemini 4 Carbon","buckets":[{"bucketId":"config-primary","windowKey":"weekly","remainingFraction":0.75,"resetAtMs":9876543000}]},
                     {"title":"Gemini Models","buckets":[{"windowKey":"weekly","remainingFraction":0},{"windowKey":"5h","remainingFraction":0.4}]},
                     {"title":"Claude and GPT models","noPermission":true,"buckets":[{"windowKey":"5h","remainingFraction":0.5}]}]}}}})";
    auto pool=qb::loadViewer(qb::viewerPaths());
    CHECK(pool && pool->size()==2 && pool->front().active && pool->front().captured==1000);
    auto& entry=pool->front();
    CHECK(entry.label.find("active")==entry.label.npos && entry.groups.size()==2 && entry.staleAt==1180);
    CHECK(entry.groups[0].usage.five.remaining==40 && entry.groups[0].usage.week.remaining==0);
    CHECK(entry.groups[1].usage.five.remaining<0 && entry.groups[1].usage.week.reset==9876543);
    CHECK(pool->back().groups.front().usage.error && pool->back().captured==123456);
    std::ofstream(viewer/L"accounts_state_v1.json")<<R"({"accounts":{"new@example.org":{}}})";
    std::ofstream(viewer/L"quota_intervals_v1.json")<<R"({"quotaSnapshotsByEmail":{
      "new@example.org":{"fetchedAtMs":234000,"pools":[{"title":"Claude","primaryBucket":{"bucketId":"3p-weekly","remainingFraction":1}}]},
      "gone@example.org":{"pools":[]}}})";
    pool=qb::loadViewer(qb::viewerPaths());
    CHECK(pool && pool->size()==1 && pool->front().captured==234 && pool->front().groups.front().usage.week.remaining==100);
    std::ofstream(viewer/L"accounts_state_v1.json")<<"{";
    CHECK(!qb::loadViewer(qb::viewerPaths()));
    auto cli=(viewer/L"cli.js").generic_u8string();
    for (auto& c:cli) if(c=='/') c='\\';
    qb::Mutable js(yyjson_mut_doc_new(nullptr),yyjson_mut_doc_free);
    auto objRoot=yyjson_mut_obj(js.get());
    yyjson_mut_doc_set_root(js.get(),objRoot);
    yyjson_mut_obj_add_str(js.get(),objRoot,"cliPath",reinterpret_cast<const char*>(cli.c_str()));
    std::ofstream(viewer/L"installation.json")<<qb::serialize(js.get());
    std::ofstream(viewer/L"lib"/L"meter-accounts.js")<<R"(module.exports={
        createAccountsManager:()=>({fake:true}),
        dispatchAccountsAction:async(mgr,req)=>{
            if(!mgr.fake || !req.manual || req.action!=='refresh_quota' || Object.keys(req).length!==3) throw Error();
            require('fs').writeFileSync('called','ok');
            return {ok:true,successCount:1,results:[]};
        }};)";
    auto bridge=qb::viewerBridge();
    if (bridge.ready()) {
        qb::ViewerReader reader;
        auto finish=[&] {
            reader.worker.join();
            reader.done=false;
            reader.requesting=false;
        };
        reader.bridge=bridge;
        reader.start(false,true);
        finish();
        CHECK(!fs::exists(viewer/L"called"));
        reader.start(true,true);
        finish();
        CHECK(fs::exists(viewer/L"called") && std::wstring(reader.result).find(L"Context Viewer")!=std::wstring::npos);
        reader.start(true,true);
        CHECK(!reader.requesting);
        finish();
        std::puts("Node plugin fixture passed");
    }
    // Isolate the Desktop probes from the user's installation and credentials.
    namespace kd=qb::kimi_desktop;
    auto desktopHost=kd::instance(R"({"product":"kimi-code-desktop","host":"127.0.0.1","pid":34,"port":53990})");
    CHECK(desktopHost.pid==34 && desktopHost.port==53990);
    CHECK(!kd::instance(R"({"product":"kimi-code-cli","host":"127.0.0.1","pid":34,"port":53990})").pid);
    CHECK(!kd::instance(R"({"product":"kimi-code-desktop","host":"192.0.2.1","pid":34,"port":53990})").pid);
    CHECK(!kd::instance(R"({"product":"kimi-code-desktop","host":"127.0.0.1","pid":34,"port":65536})").pid);
    CHECK(!kd::instance(R"({"product":"kimi-code-desktop","host":"127.0.0.1","pid":-1,"port":1234})").pid);
    SetEnvironmentVariableW(L"LOCALAPPDATA",(root/L"Local").c_str());
    for (auto var:{L"KIMI_CODE_HOME",L"KIMI_CODE_BASE_URL",L"KIMI_CODE_OAUTH_HOST",L"KIMI_OAUTH_HOST"})
        SetEnvironmentVariableW(var,nullptr);
    CHECK(kd::home()==(root/L"native"/L".kimi-code").wstring());
    auto dir=root/L"Kimi 桌面";
    SetEnvironmentVariableW(L"KIMI_CODE_HOME",dir.c_str());
    CHECK(kd::home()==dir.wstring());
    fs::create_directories(dir/L"credentials");
    fs::create_directories(dir/L"logs");
    auto kimiConfig=dir/L"config.toml",file=dir/L"credentials"/L"kimi-code.json";
    std::string region=R"([providers."managed:kimi-code"]
base_url = "https://api.kimi.com/coding/v1"
[providers."managed:kimi-code".oauth]
storage = "file"
key = "oauth/kimi-code" # Desktop
)";
    std::ofstream(kimiConfig)<<region;
    qb::Str result;
    CHECK(!kd::installed(kd::home()));
    std::ofstream(dir/L"logs"/L"kimi-code-desktop.log")<<"fixture";
    CHECK(kd::installed(kd::home()) && !kd::check(L"kimi",kd::home()));
    CHECK(kd::load(L"kimi",result) && result.empty());
    std::ofstream(file)<<R"({"token_type":"Bearer","access_token":"old","expires_at":123})";
    auto expiry=kd::load(L"kimi",result);
    CHECK(expiry && std::wstring_view(expiry).find(L"过期")!=std::wstring_view::npos && result.empty());
    // Desktop can renew its own session even while the last file has expired.
    qb::Profile desktopProfile;
    desktopProfile.provider=L"kimi";
    desktopProfile.reference=kd::reference;
    auto hostReply=[](const qb::Str&){
        return std::string(R"({"code":0,"data":{"kind":"ok","quota":{"usages":{"limit5h":{"usedRatio":0.25}}}}})");
    };
    qb::Str queryError;
    auto expiredStamp=fs::last_write_time(file);
    auto usage=qb::apiUsage(desktopProfile,queryError,hostReply);
    CHECK(queryError.empty() && usage.metrics.size()==1 && usage.metrics.front().remaining==75);
    CHECK(expiredStamp==fs::last_write_time(file));
    auto offline=qb::apiUsage(desktopProfile,queryError,[](const qb::Str&){return std::string{};});
    CHECK(offline.metrics.empty() && queryError.find(L"过期")!=qb::Str::npos);
    desktopProfile.provider=L"kimi-intl";
    CHECK(qb::apiUsage(desktopProfile,queryError,hostReply).metrics.empty() && !queryError.empty());
    std::ofstream(file)<<R"({"token_type":"Bearer","access_token":"a\r\nb","expires_at":4102444800})";
    CHECK(kd::load(L"kimi",result) && result.empty());
    std::ofstream(file)<<"{";
    CHECK(kd::load(L"kimi",result) && result.empty());
    std::ofstream(file)<<R"({"token_type":"bearer","access_token":"first","expires_at":4102444800})";
    CHECK(kd::load(L"kimi-intl",result) && kd::load(L"moonshot",result) && result.empty());
    CHECK(!kd::load(L"kimi",result) && result==L"first");
    qb::ServiceSetup setup;
    setup.init(*qb::serviceFor(L"kimi"),false);
    CHECK(setup.local && setup.method==qb::AuthMethod::Local && setup.suggestion()==L"Desktop");
    qb::Profile added;
    qb::Token empty;
    CHECK(!setup.prepare(added,L"Desktop",empty) && added.reference==kd::reference);
    setup.existing.push_back(added.alias);
    CHECK(setup.prepare(added,L"desktop",empty) && setup.prepare(added,L"bad|alias",empty));
    setup.init(*qb::serviceFor(L"kimi"),true);
    CHECK(!setup.local && setup.method==qb::AuthMethod::Key && setup.prepare(added,L"manual",empty));
    setup.method=qb::AuthMethod::Environment;
    CHECK(!setup.prepare(added,L"env",empty) && added.reference==L"env");
    setup.init(*qb::serviceFor(L"claude"),false);
    CHECK(setup.local && !setup.prepare(added,L"local",empty) && added.reference==L"claude");
    setup.init(*qb::serviceFor(L"copilot"),false);
    CHECK(!setup.local && setup.method==qb::AuthMethod::Key);
    auto openKodo=qb::serviceFor(L"openkodo");
    CHECK(openKodo && std::string_view(openKodo->host)=="api.openkodo.ai" &&
          std::string_view(openKodo->path)=="/api/plugin/usage" &&
          std::string_view(openKodo->authPrefix)=="Authorization: Bearer " &&
          std::string_view(openKodo->env)=="OPENKODO_API_KEY");
    setup.init(*openKodo,false);
    CHECK(!setup.local && setup.method==qb::AuthMethod::Key && !setup.kimi());
    setup.method=qb::AuthMethod::Environment;
    CHECK(!setup.prepare(added,L"test",empty) && added.reference==L"env" && added.provider==L"openkodo");
    std::ofstream(file)<<R"({"token_type":"Bearer","access_token":"second","expires_at":4102444800000})";
    auto stamp=fs::last_write_time(file);
    CHECK(!kd::load(L"kimi",result) && result==L"second" && stamp==fs::last_write_time(file));
    SetEnvironmentVariableW(L"KIMI_CODE_BASE_URL",L"https://example.org");
    CHECK(kd::load(L"kimi",result));
    SetEnvironmentVariableW(L"KIMI_CODE_BASE_URL",nullptr);
    region.replace(region.find(".com"),4,".ai");
    std::ofstream(kimiConfig)<<region;
    CHECK(kd::load(L"kimi",result) && !kd::load(L"kimi-intl",result));
    region.replace(region.find(".ai"),3,".ai.example.org");
    std::ofstream(kimiConfig)<<region;
    CHECK(kd::load(L"kimi-intl",result));
    // Only use the isolated fixture, even when the machine has a real tokens-cli.
    auto bin=root/L"上报 & tokens";
    fs::create_directories(bin);
    SetEnvironmentVariableW(L"PATH",L".;relative");
    SetEnvironmentVariableW(L"CODEX_HOME",L"tokens-test-home");
    CHECK(qb::tokens::find().empty());
    auto shim=bin/L"tokens.cmd",native=bin/L"tokens.exe";
    std::ofstream(shim)<<"@if not \"%~1\"==\"submit\" exit /b 1\n@if not \"%~2\"==\"\" exit /b 2\n@exit /b 0\n";
    SetEnvironmentVariableW(L"PATH",(L"\""+bin.wstring()+L"\";").c_str());
    CHECK(qb::tokens::find()==shim.wstring());
    std::atomic<bool> cancel=false;
    CHECK(qb::tokens::submit(shim.wstring(),cancel));
    std::ofstream(shim)<<"@exit /b 7\n";
    CHECK(!qb::tokens::submit(shim.wstring(),cancel));
    fs::copy_file(exe,native);
    CHECK(qb::tokens::find()==native.wstring());
    qb::tokens::Submission submission;
    submission.start(native.wstring());
    submission.start(shim.wstring());
    CHECK(submission.busy());
    std::optional<bool> submitted;
    for (int i=0;i<500 && !submitted;++i) { Sleep(10); submitted=submission.poll(); }
    CHECK(submitted && *submitted && !submission.busy() && !submission.poll());
    fs::remove(native);
    CHECK(!qb::tokens::submit(native.wstring(),cancel));
    fs::remove_all(root);
    return ok && qb::queryAgy(red).front().usage.error ? 0 : 3;
}
