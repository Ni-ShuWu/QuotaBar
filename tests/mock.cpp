// Offline stub, built in a test-only subdirectory and never shipped.
#include <cstdio>
#include <cstdlib>
#include <cstring>
int main(int argc,char** argv) {
    auto home=std::getenv("HOME"),profile=std::getenv("USERPROFILE");
    auto flag=std::getenv("AGY_CLI_FORCE_FILE_TOKEN_STORAGE");
    if (argc!=3 || std::strcmp(argv[1],"usage") || std::strcmp(argv[2],"--json") ||
        !home || !profile || std::strcmp(home,profile) || !flag || std::strcmp(flag,"1") ||
        std::getenv("GEMINI_API_KEY")) return 1;
    auto suffix=std::strrchr(home,'\\');
    if (!suffix || (std::strcmp(suffix,"\\red") && std::strcmp(suffix,"\\blue"))) return 2;
    std::printf(R"({"command":{"data":{"groups":[{"name":"Gemini","buckets":[{"window":"weekly","remaining_fraction":%s}]}]}}})",
                !std::strcmp(suffix,"\\red")?"0.25":"0.75");
}
