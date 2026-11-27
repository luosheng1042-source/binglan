// bhcli.exe — self-test console for BatteryEngine.dll (P1/P3 number checks on a real machine).
// Usage: bhcli.exe [path-to-BatteryEngine.dll] [poll-count] [dump]
// Loads the DLL, calls BhPollJson poll-count times (default 1), prints each JSON document
// (plus BhExtrasJson after each poll), optionally prints the BhDumpHid diagnostics when the
// third argument is "dump", then calls BhShutdown.
// Compare its output against `BatteryHub --json` on the same machine.
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

typedef const char* (*BhPollJsonFn)();
typedef void (*BhShutdownFn)();

int main(int argc, char** argv) {
    const char* dllPath = argc > 1 ? argv[1] : "BatteryEngine.dll";
    int polls = argc > 2 ? atoi(argv[2]) : 1;
    HMODULE dll = LoadLibraryA(dllPath);
    if (!dll) {
        printf("LoadLibrary(%s) failed, error %lu\n", dllPath, GetLastError());
        return 1;
    }
    auto poll = reinterpret_cast<BhPollJsonFn>(GetProcAddress(dll, "BhPollJson"));
    auto extras = reinterpret_cast<BhPollJsonFn>(GetProcAddress(dll, "BhExtrasJson"));
    auto dump = reinterpret_cast<BhPollJsonFn>(GetProcAddress(dll, "BhDumpHid"));
    auto shutdown = reinterpret_cast<BhShutdownFn>(GetProcAddress(dll, "BhShutdown"));
    if (!poll || !shutdown) {
        printf("exports missing (BhPollJson=%p BhShutdown=%p)\n", (void*)poll, (void*)shutdown);
        return 2;
    }
    for (int i = 0; i < polls; ++i) {
        const char* json = poll();
        printf("%s\n", json ? json : "(null)");
        fflush(stdout);
        if (extras) {
            const char* extraJson = extras();
            printf("%s\n", extraJson ? extraJson : "(null)");
            fflush(stdout);
        }
    }
    if (dump && argc > 3 && std::strcmp(argv[3], "dump") == 0) {
        const char* text = dump();
        printf("%s\n", text ? text : "(null)");
        fflush(stdout);
    }
    shutdown();
    FreeLibrary(dll);
    return 0;
}
