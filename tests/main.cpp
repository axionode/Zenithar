#include <cstdio>
#include <string>

#include "runner.h"

static int run(const std::string& self) {
    std::string out = "test-results.txt";
    size_t k = self.find_last_of("\\/");
    if (k != std::string::npos) out = self.substr(0, k + 1) + out;
    ztest::g_log = std::fopen(out.c_str(), "w");
    for (auto& [name, fn] : ztest::registry()) {
        int before = ztest::g_fail;
        fn();
        ztest::logf("%s %s\n", ztest::g_fail == before ? "ok  " : "FAIL", name);
    }
    ztest::logf("%d checks, %d failed\n", ztest::g_checks, ztest::g_fail);
    if (ztest::g_log) std::fclose(ztest::g_log);
    return ztest::g_fail ? 1 : 0;
}

#ifdef _WIN32
#include <windows.h>
// the whole project links with -municode (ADR-0018), so the console entry point is wmain
int wmain(int, wchar_t**) {
    char buf[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, buf, MAX_PATH);
    return run(buf);
}
#else
int main(int argc, char** argv) { return run(argc > 0 && argv[0] ? argv[0] : ""); }
#endif
