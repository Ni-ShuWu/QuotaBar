#define NOMINMAX
#include "accounts.h"
#include <filesystem>
#include <thread>
#include <fstream>
namespace fs=std::filesystem;
int main(int argc,char** argv) {
    if (argc!=2) return 1;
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
    fs::remove_all(root);
    return ok && qb::queryAgy(red).front().usage.error ? 0 : 3;
}
