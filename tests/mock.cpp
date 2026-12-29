// Offline stub, built in a test-only subdirectory and never shipped.
#include <cstdio>
#include <cstdlib>
#include <cstring>
int main(int argc,char** argv) {
    if (argc==2 && !std::strcmp(argv[1],"submit")) {
        auto home=std::getenv("CODEX_HOME");
        return home && !std::strcmp(home,"tokens-test-home") ? 0 : 1;
    }
    if (argc==2 && !std::strcmp(argv[1],"--version")) {
        std::puts("1.5.22");
        return 0;
    }
    auto home=std::getenv("HOME"),profile=std::getenv("USERPROFILE");
    auto flag=std::getenv("AGY_CLI_FORCE_FILE_TOKEN_STORAGE");
    if (argc!=3 || std::strcmp(argv[1],"usage") || std::strcmp(argv[2],"--json") ||
        !home || !profile || !std::getenv("AGY_CLI_DISABLE_AUTO_UPDATE")) return 1;
    auto suffix=std::strrchr(profile,'\\');
    if (!suffix) return 2;
    bool current=!std::strcmp(suffix,"\\native");
    if (current) {
        if (flag || std::strcmp(home,"original-home")) return 3;
    } else if (std::strcmp(home,profile) || !flag || std::strcmp(flag,"1") || std::getenv("GEMINI_API_KEY") ||
               (std::strcmp(suffix,"\\red") && std::strcmp(suffix,"\\blue"))) return 4;
    std::printf(R"({"status":"SUCCESS","command":{"name":"usage","data":{"groups":[{"name":"Gemini","buckets":[{"id":"gemini-weekly","remaining_fraction":%s}]}]}}})",
                current?"0.5":!std::strcmp(suffix,"\\red")?"0.25":"0.75");
}
