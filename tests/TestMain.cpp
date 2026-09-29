// Minimal self-contained test runner (no third-party framework needed).
//
//   opticmos_tests unit
//   opticmos_tests record vcodec=libx264 container=mp4 acodec=aac [channels=2] [layout=multi|pairs|mono]
//                        [profile=P] [tenbit=1] [interlaced=1] [seconds=3]
//
// Exit code 77 means "skipped" (e.g. a GPU encoder that this machine lacks).

#include "TestSupport.h"

#include "core/FfmpegUtil.h"
#include "core/Log.h"

#include <cstdio>
#include <map>
#include <string>

int runUnitTests();
int runRecordingTest(const std::map<std::string, std::string>& args);

int main(int argc, char** argv) {
    opticmos::Log::setConsoleOutput(true);
    opticmos::installFfmpegLogBridge();
    if (argc < 2) {
        std::fprintf(stderr, "usage: opticmos_tests unit | record key=value...\n");
        return 2;
    }
    const std::string mode = argv[1];
    if (mode == "unit") return runUnitTests();
    if (mode == "record") {
        std::map<std::string, std::string> args;
        for (int i = 2; i < argc; ++i) {
            std::string kv = argv[i];
            auto eq = kv.find('=');
            if (eq != std::string::npos) args[kv.substr(0, eq)] = kv.substr(eq + 1);
        }
        return runRecordingTest(args);
    }
    return 2;
}
