// SleepTest.cpp
// 32-bit x86 diagnostic utility to measure Sleep(1) accuracy:
//   Phase 1: Baseline (no timer resolution request in this process)
//   Phase 2: Per-process 0.5ms request (simulating srcds_timer_unlock.dll inside srcds.exe)
// Releases timer cleanly before exiting.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

typedef LONG NTSTATUS;
typedef NTSTATUS(NTAPI* NtQueryTimerResolutionFn)(ULONG*, ULONG*, ULONG*);
typedef NTSTATUS(NTAPI* NtSetTimerResolutionFn)(ULONG, BOOLEAN, ULONG*);
typedef BOOL(WINAPI* SetProcessInformationFn)(HANDLE, int, LPVOID, DWORD);

struct MY_PROCESS_POWER_THROTTLING_STATE {
    ULONG Version;
    ULONG ControlMask;
    ULONG StateMask;
};

static DWORD GetWindowsBuildNumber() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
            "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
            0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return 0;
    }
    char buf[64] = { 0 };
    DWORD type = 0, sz = sizeof(buf);
    DWORD build = 0;
    if (RegQueryValueExA(hKey, "CurrentBuildNumber", nullptr, &type,
            reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS && type == REG_SZ) {
        build = static_cast<DWORD>(std::atoi(buf));
    }
    RegCloseKey(hKey);
    return build;
}

static void RunSleepBenchmark(const char* title, int samples) {
    LARGE_INTEGER freq = {}, t0 = {}, t1 = {};
    QueryPerformanceFrequency(&freq);

    double sumMs = 0.0;
    double minMs = 1e9;
    double maxMs = 0.0;

    // Warm up 3 iterations
    for (int i = 0; i < 3; ++i) Sleep(1);

    for (int i = 0; i < samples; ++i) {
        QueryPerformanceCounter(&t0);
        Sleep(1);
        QueryPerformanceCounter(&t1);
        double dtMs = static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
        sumMs += dtMs;
        if (dtMs < minMs) minMs = dtMs;
        if (dtMs > maxMs) maxMs = dtMs;
    }

    double avgMs = sumMs / samples;
    double estSv = (avgMs > 0.001) ? (1000.0 / avgMs) : 0.0;

    std::printf("[%s]\n", title);
    std::printf("  Samples (%d x Sleep(1)): avg = %.4f ms | min = %.4f ms | max = %.4f ms\n",
        samples, avgMs, minMs, maxMs);
    std::printf("  Approx SRCDS Sleep(1) Ceiling: ~%.0f SV\n", estSv);
}

int main(int argc, char* argv[]) {
    bool noPause = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--no-pause") == 0) noPause = true;
    }

    HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
    auto ntQuery = reinterpret_cast<NtQueryTimerResolutionFn>(GetProcAddress(hNtdll, "NtQueryTimerResolution"));
    auto ntSet = reinterpret_cast<NtSetTimerResolutionFn>(GetProcAddress(hNtdll, "NtSetTimerResolution"));

    DWORD build = GetWindowsBuildNumber();
    ULONG minRes = 0, maxRes = 0, curRes = 0;
    if (ntQuery) ntQuery(&minRes, &maxRes, &curRes);

    std::printf("==================================================================\n");
    std::printf("L4D2 SRCDS Per-Process Sleep(1) Diagnostic Tool (x86)\n");
    std::printf("Windows Build: %lu (%s)\n", build, build >= 22000 ? "Windows 11 / Server 2022+" : "Windows 10");
    std::printf("Current System Timer Resolution: %.4f ms (Range: %.4f .. %.4f ms)\n",
        curRes / 10000.0, maxRes / 10000.0, minRes / 10000.0);
    std::printf("==================================================================\n\n");

    // Phase 1: Baseline
    RunSleepBenchmark("Phase 1: Baseline (No Request in This Process)", 30);
    std::printf("\n");

    // Phase 2: Per-process PowerThrottling disable + NtSetTimerResolution(maxRes / 0.5ms)
    HMODULE hK32 = GetModuleHandleA("kernel32.dll");
    auto setProcInfo = reinterpret_cast<SetProcessInformationFn>(GetProcAddress(hK32, "SetProcessInformation"));
    if (setProcInfo) {
        MY_PROCESS_POWER_THROTTLING_STATE s1 = { 1, 0x4, 0 };
        setProcInfo(GetCurrentProcess(), 4, &s1, sizeof(s1));
        MY_PROCESS_POWER_THROTTLING_STATE s2 = { 1, 0x1, 0 };
        setProcInfo(GetCurrentProcess(), 4, &s2, sizeof(s2));
    }

    ULONG reqRes = (maxRes > 0 && maxRes <= 5000) ? 5000 : (maxRes > 0 ? maxRes : 5000);
    ULONG actualRes = 0;
    if (ntSet && ntSet(reqRes, TRUE, &actualRes) >= 0) {
        std::printf("Applied per-process NtSetTimerResolution(%.4f ms) -> Actual = %.4f ms\n",
            reqRes / 10000.0, actualRes / 10000.0);
        RunSleepBenchmark("Phase 2: Per-Process 0.5ms (Simulating Option 2 Plugin)", 50);

        ULONG afterRes = 0;
        ntSet(reqRes, FALSE, &afterRes);
        std::printf("\nReleased per-process timer cleanly. Current resolution: %.4f ms\n", afterRes / 10000.0);
    } else {
        std::printf("Failed to call NtSetTimerResolution.\n");
    }

    std::printf("\n==================================================================\n");
    std::printf("Tip: If Phase 1 is already ~1.0ms, a global timer tool (e.g. DPCLat/STR)\n");
    std::printf("     is currently active. Phase 2 shows what Option 2 achieves on its own.\n");
    std::printf("==================================================================\n");

    if (!noPause) {
        std::printf("\nPress Enter to exit...");
        std::getchar();
    }
    return 0;
}
