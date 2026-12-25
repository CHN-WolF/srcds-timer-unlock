// srcds_timer_unlock.cpp
// Source Engine (Win32 x86) Native Valve Server Plugin (VSP)
// Supports both ISERVERPLUGINCALLBACKS002 (L4D1/L4D2/OrangeBox/Source2013)
// and ISERVERPLUGINCALLBACKS003 (Alien Swarm/ASRD/Portal 2/CS:GO).
// Zero-driver, zero-BCD, zero-registry per-process high-resolution timer unlock for srcds.exe.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cstdint>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

typedef void* (*CreateInterfaceFn)(const char* pName, int* pReturnCode);

struct edict_t;
class CCommand;

typedef enum {
    PLUGIN_CONTINUE = 0,
    PLUGIN_OVERRIDE = 1,
    PLUGIN_STOP = 2
} PLUGIN_RESULT;

typedef enum {
    eQueryCvarValueStatus_ValueIntact = 0,
    eQueryCvarValueStatus_CvarNotFound = 1,
    eQueryCvarValueStatus_NotACvar = 2,
    eQueryCvarValueStatus_CvarProtected = 3
} EQueryCvarValueStatus;

typedef int QueryCvarCookie_t;

// ---------------------------------------------------------------------------
// VSP vtable 002 (18 slots): L4D1 / L4D2 / OrangeBox / Source 2013
// ---------------------------------------------------------------------------
class IServerPluginCallbacks002 {
public:
    virtual bool Load(CreateInterfaceFn interfaceFactory, CreateInterfaceFn gameServerFactory) = 0;
    virtual void Unload(void) = 0;
    virtual void Pause(void) = 0;
    virtual void UnPause(void) = 0;
    virtual const char* GetPluginDescription(void) = 0;
    virtual void LevelInit(char const* pMapName) = 0;
    virtual void ServerActivate(edict_t* pEdictList, int edictCount, int clientMax) = 0;
    virtual void GameFrame(bool simulating) = 0;
    virtual void LevelShutdown(void) = 0;
    virtual void ClientActive(edict_t* pEntity) = 0;
    virtual void ClientDisconnect(edict_t* pEntity) = 0;
    virtual void ClientPutInServer(edict_t* pEntity, char const* playername) = 0;
    virtual void SetCommandClient(int index) = 0;
    virtual void ClientSettingsChanged(edict_t* pEdict) = 0;
    virtual PLUGIN_RESULT ClientConnect(bool* bAllowConnect, edict_t* pEntity, const char* pszName, const char* pszAddress, char* reject, int maxrejectlen) = 0;
    virtual PLUGIN_RESULT ClientCommand(edict_t* pEntity, const CCommand& args) = 0;
    virtual PLUGIN_RESULT NetworkIDValidated(const char* pszUserName, const char* pszNetworkID) = 0;
    virtual void OnQueryCvarValueFinished(QueryCvarCookie_t iCookie, edict_t* pPlayerEntity, EQueryCvarValueStatus eStatus, const char* pCvarName, const char* pCvarValue) = 0;
};

// ---------------------------------------------------------------------------
// VSP vtable 003 (21 slots): Alien Swarm / ASRD / Portal 2 / CS:GO
// Inserts ClientFullyConnect after ClientActive, appends OnEdictAllocated/Freed
// ---------------------------------------------------------------------------
class IServerPluginCallbacks003 {
public:
    virtual bool Load(CreateInterfaceFn interfaceFactory, CreateInterfaceFn gameServerFactory) = 0;
    virtual void Unload(void) = 0;
    virtual void Pause(void) = 0;
    virtual void UnPause(void) = 0;
    virtual const char* GetPluginDescription(void) = 0;
    virtual void LevelInit(char const* pMapName) = 0;
    virtual void ServerActivate(edict_t* pEdictList, int edictCount, int clientMax) = 0;
    virtual void GameFrame(bool simulating) = 0;
    virtual void LevelShutdown(void) = 0;
    virtual void ClientActive(edict_t* pEntity) = 0;
    virtual void ClientFullyConnect(edict_t* pEntity) = 0;
    virtual void ClientDisconnect(edict_t* pEntity) = 0;
    virtual void ClientPutInServer(edict_t* pEntity, char const* playername) = 0;
    virtual void SetCommandClient(int index) = 0;
    virtual void ClientSettingsChanged(edict_t* pEdict) = 0;
    virtual PLUGIN_RESULT ClientConnect(bool* bAllowConnect, edict_t* pEntity, const char* pszName, const char* pszAddress, char* reject, int maxrejectlen) = 0;
    virtual PLUGIN_RESULT ClientCommand(edict_t* pEntity, const CCommand& args) = 0;
    virtual PLUGIN_RESULT NetworkIDValidated(const char* pszUserName, const char* pszNetworkID) = 0;
    virtual void OnQueryCvarValueFinished(QueryCvarCookie_t iCookie, edict_t* pPlayerEntity, EQueryCvarValueStatus eStatus, const char* pCvarName, const char* pCvarValue) = 0;
    virtual void OnEdictAllocated(edict_t* edict) = 0;
    virtual void OnEdictFreed(const edict_t* edict) = 0;
};

// ---------------------------------------------------------------------------
// Dynamic NT & Kernel32 API definitions
// ---------------------------------------------------------------------------
typedef LONG NTSTATUS;
typedef NTSTATUS(NTAPI* NtQueryTimerResolutionFn)(ULONG* MinimumResolution, ULONG* MaximumResolution, ULONG* CurrentResolution);
typedef NTSTATUS(NTAPI* NtSetTimerResolutionFn)(ULONG DesiredResolution, BOOLEAN SetResolution, ULONG* CurrentResolution);
typedef BOOL(WINAPI* SetProcessInformationFn)(HANDLE hProcess, int ProcessInformationClass, LPVOID ProcessInformation, DWORD ProcessInformationSize);
typedef void(WINAPI* SleepFn)(DWORD dwMilliseconds);
typedef void(__cdecl* Tier0MsgFn)(const char* fmt, ...);

#ifndef PROCESS_POWER_THROTTLING_CURRENT_VERSION
#define PROCESS_POWER_THROTTLING_CURRENT_VERSION 1
#endif
#ifndef PROCESS_POWER_THROTTLING_EXECUTION_SPEED
#define PROCESS_POWER_THROTTLING_EXECUTION_SPEED 0x1
#endif
#ifndef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
#define PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION 0x4
#endif

struct MY_PROCESS_POWER_THROTTLING_STATE {
    ULONG Version;
    ULONG ControlMask;
    ULONG StateMask;
};

static HMODULE g_hSelfModule = nullptr;

// ---------------------------------------------------------------------------
// High-Resolution Sleep(1) Hook State (IAT patch on engine/dedicated/tier0)
// ---------------------------------------------------------------------------
static SleepFn g_origSleep = nullptr;
static volatile LONG g_hookActive = 0;
static LONG g_sleep1TargetUs = 500;
static DWORD g_tlsTimerSlot = TLS_OUT_OF_INDEXES;

struct IatPatchRecord {
    void** slot;
    void* original;
};
static constexpr int kMaxIatPatches = 16;
static IatPatchRecord g_iatPatches[kMaxIatPatches] = {};
static int g_iatPatchCount = 0;

static HANDLE GetOrCreateThreadWaitableTimer() {
    if (g_tlsTimerSlot == TLS_OUT_OF_INDEXES) return nullptr;
    HANDLE hTimer = static_cast<HANDLE>(TlsGetValue(g_tlsTimerSlot));
    if (hTimer != nullptr) {
        return (hTimer == INVALID_HANDLE_VALUE) ? nullptr : hTimer;
    }
    hTimer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!hTimer) {
        hTimer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    }
    TlsSetValue(g_tlsTimerSlot, hTimer ? hTimer : INVALID_HANDLE_VALUE);
    return hTimer;
}

static void CleanupThreadWaitableTimer() {
    if (g_tlsTimerSlot == TLS_OUT_OF_INDEXES) return;
    HANDLE hTimer = static_cast<HANDLE>(TlsGetValue(g_tlsTimerSlot));
    if (hTimer != nullptr && hTimer != INVALID_HANDLE_VALUE) {
        CloseHandle(hTimer);
    }
    TlsSetValue(g_tlsTimerSlot, nullptr);
}

static void WINAPI HookedSleep(DWORD dwMilliseconds) {
    if (dwMilliseconds == 1 && InterlockedCompareExchange(&g_hookActive, 1, 1) == 1) {
        if (g_sleep1TargetUs == 0) {
            SwitchToThread();
            return;
        }
        HANDLE hTimer = GetOrCreateThreadWaitableTimer();
        if (hTimer) {
            LARGE_INTEGER due;
            due.QuadPart = -static_cast<LONGLONG>(g_sleep1TargetUs) * 10LL;
            if (SetWaitableTimer(hTimer, &due, 0, nullptr, nullptr, FALSE)) {
                WaitForSingleObject(hTimer, INFINITE);
                return;
            }
        }
    }
    if (g_origSleep) {
        g_origSleep(dwMilliseconds);
    } else {
        ::Sleep(dwMilliseconds);
    }
}

static bool PatchModuleIatSleep(HMODULE hMod) {
    if (!hMod || !g_origSleep || g_iatPatchCount >= kMaxIatPatches) return false;

    auto base = reinterpret_cast<const uint8_t*>(hMod);
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (dir.VirtualAddress == 0 || dir.Size == 0) return false;

    auto imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    bool patchedAny = false;

    for (; imp->Name != 0; ++imp) {
        const char* dllName = reinterpret_cast<const char*>(base + imp->Name);
        if (_stricmp(dllName, "KERNEL32.dll") != 0 && _stricmp(dllName, "KERNEL32.DLL") != 0) {
            continue;
        }
        auto oft = reinterpret_cast<const IMAGE_THUNK_DATA32*>(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto ft = reinterpret_cast<IMAGE_THUNK_DATA32*>(const_cast<uint8_t*>(base + imp->FirstThunk));

        for (; ft->u1.Function != 0; ++oft, ++ft) {
            bool isSleep = false;
            if (imp->OriginalFirstThunk != 0 && !(oft->u1.Ordinal & IMAGE_ORDINAL_FLAG32)) {
                auto ibn = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + oft->u1.AddressOfData);
                if (std::strcmp(reinterpret_cast<const char*>(ibn->Name), "Sleep") == 0) {
                    isSleep = true;
                }
            } else if (reinterpret_cast<void*>(static_cast<uintptr_t>(ft->u1.Function)) == reinterpret_cast<void*>(g_origSleep)) {
                isSleep = true;
            }

            if (isSleep) {
                void** slot = reinterpret_cast<void**>(&ft->u1.Function);
                void* curVal = *slot;
                if (curVal == reinterpret_cast<void*>(&HookedSleep)) {
                    patchedAny = true;
                    continue;
                }
                DWORD oldProt = 0;
                if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProt)) {
                    if (g_iatPatchCount < kMaxIatPatches) {
                        g_iatPatches[g_iatPatchCount++] = { slot, curVal };
                    }
                    *slot = reinterpret_cast<void*>(&HookedSleep);
                    DWORD dummy = 0;
                    VirtualProtect(slot, sizeof(void*), oldProt, &dummy);
                    patchedAny = true;
                }
            }
        }
    }
    return patchedAny;
}

static int InstallSleepHooks() {
    HMODULE hK32 = GetModuleHandleA("kernel32.dll");
    if (!hK32) return 0;
    g_origSleep = reinterpret_cast<SleepFn>(GetProcAddress(hK32, "Sleep"));
    if (!g_origSleep) return 0;

    if (g_tlsTimerSlot == TLS_OUT_OF_INDEXES) {
        g_tlsTimerSlot = TlsAlloc();
    }
    if (g_tlsTimerSlot == TLS_OUT_OF_INDEXES) return 0;

    InterlockedExchange(&g_hookActive, 1);

    const char* targets[] = { "engine.dll", "dedicated.dll", "tier0.dll", nullptr };
    int count = 0;
    for (int i = 0; i < 4; ++i) {
        HMODULE hMod = targets[i] ? GetModuleHandleA(targets[i]) : GetModuleHandleA(nullptr);
        if (hMod && hMod != g_hSelfModule) {
            if (PatchModuleIatSleep(hMod)) {
                ++count;
            }
        }
    }
    return count;
}

static void RemoveSleepHooks() {
    InterlockedExchange(&g_hookActive, 0);
    for (int i = g_iatPatchCount - 1; i >= 0; --i) {
        void** slot = g_iatPatches[i].slot;
        void* orig = g_iatPatches[i].original;
        if (slot && orig) {
            DWORD oldProt = 0;
            if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProt)) {
                *slot = orig;
                DWORD dummy = 0;
                VirtualProtect(slot, sizeof(void*), oldProt, &dummy);
            }
        }
    }
    g_iatPatchCount = 0;
    CleanupThreadWaitableTimer();
}

// ---------------------------------------------------------------------------
// Optional In-Memory NET_SendPacket Direct-Send Threshold Patch (ASRD engine.dll)
// Replaces:
//   3B FE                    cmp edi, esi
//   7F 55                    jg  NET_SendLong (+0x59)
//   8B 0D xx xx xx xx        mov ecx, [net_queued_packet_thread]
//   81 79 30 B8 DE 08 00     cmp dword ptr [ecx+0x30], 0x8DEB8
//   75 04                    jne NET_SendTo (+0x17)
//   85 ED                    test ebp, ebp
//   75 42                    jne NET_SendLong (+0x59)
// With:
//   81 FF <imm32>            cmp edi, MaxDirectPacketSize
//   7F 51                    jg  NET_SendLong (+0x59, preserving esi=1200!)
//   EB 0D                    jmp NET_SendTo (+0x17)
//   90 * 13                  nop padding
// Restored cleanly on Unload() / DLL_PROCESS_DETACH.
// ---------------------------------------------------------------------------
static constexpr size_t kNetPatchSize = 23;
static uint8_t* g_netPatchAddr = nullptr;
static uint8_t g_netPatchOrig[kNetPatchSize] = {};
static bool g_netPatchApplied = false;

static bool InstallNetDirectPatch(uint32_t maxDirectPacket, uintptr_t* outAddr) {
    if (outAddr) *outAddr = 0;
    if (g_netPatchApplied) {
        if (outAddr) *outAddr = reinterpret_cast<uintptr_t>(g_netPatchAddr);
        return true;
    }
    if (maxDirectPacket < 1200 || maxDirectPacket > 65000) return false;

    HMODULE hEngine = GetModuleHandleA("engine.dll");
    if (!hEngine) return false;

    auto base = reinterpret_cast<uint8_t*>(hEngine);
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    auto sec = IMAGE_FIRST_SECTION(nt);
    uint8_t* found = nullptr;
    int matchCount = 0;

    static const uint8_t kHead[6] = { 0x3B, 0xFE, 0x7F, 0x55, 0x8B, 0x0D };
    static const uint8_t kTail[13] = {
        0x81, 0x79, 0x30, 0xB8, 0xDE, 0x08, 0x00,
        0x75, 0x04, 0x85, 0xED, 0x75, 0x42
    };

    for (WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        size_t sz = sec->Misc.VirtualSize ? sec->Misc.VirtualSize : sec->SizeOfRawData;
        if (sz < kNetPatchSize) continue;
        uint8_t* start = base + sec->VirtualAddress;
        size_t limit = sz - kNetPatchSize;
        for (size_t i = 0; i <= limit; ++i) {
            if (start[i] == 0x3B &&
                std::memcmp(start + i, kHead, sizeof(kHead)) == 0 &&
                std::memcmp(start + i + 10, kTail, sizeof(kTail)) == 0) {
                found = start + i;
                ++matchCount;
            }
        }
    }

    if (matchCount != 1 || !found) return false;

    uint8_t patch[kNetPatchSize];
    patch[0] = 0x81;
    patch[1] = 0xFF;
    std::memcpy(&patch[2], &maxDirectPacket, 4);
    patch[6] = 0x7F;
    patch[7] = 0x51;
    patch[8] = 0xEB;
    patch[9] = 0x0D;
    std::memset(&patch[10], 0x90, 13);

    DWORD oldProt = 0;
    if (!VirtualProtect(found, kNetPatchSize, PAGE_EXECUTE_READWRITE, &oldProt)) {
        return false;
    }
    std::memcpy(g_netPatchOrig, found, kNetPatchSize);
    std::memcpy(found, patch, kNetPatchSize);
    DWORD dummy = 0;
    VirtualProtect(found, kNetPatchSize, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), found, kNetPatchSize);

    g_netPatchAddr = found;
    g_netPatchApplied = true;
    if (outAddr) *outAddr = reinterpret_cast<uintptr_t>(found);
    return true;
}

static void RemoveNetDirectPatch() {
    if (!g_netPatchApplied || !g_netPatchAddr) return;
    DWORD oldProt = 0;
    if (VirtualProtect(g_netPatchAddr, kNetPatchSize, PAGE_EXECUTE_READWRITE, &oldProt)) {
        std::memcpy(g_netPatchAddr, g_netPatchOrig, kNetPatchSize);
        DWORD dummy = 0;
        VirtualProtect(g_netPatchAddr, kNetPatchSize, oldProt, &dummy);
        FlushInstructionCache(GetCurrentProcess(), g_netPatchAddr, kNetPatchSize);
    }
    g_netPatchApplied = false;
    g_netPatchAddr = nullptr;
}

// ---------------------------------------------------------------------------
// Shared Core Implementation (used by both VSP 002 and VSP 003 shims)
// ---------------------------------------------------------------------------
class CTimerUnlockCore {
public:
    CTimerUnlockCore()
        : m_ntQuery(nullptr)
        , m_ntSet(nullptr)
        , m_tier0Msg(nullptr)
        , m_targetRes100ns(5000)
        , m_appliedRes100ns(0)
        , m_reassertIntervalMs(5000)
        , m_lastAssertTick(0)
        , m_highPriority(0)
        , m_highResSleep1(1)
        , m_sleep1TargetUs(500)
        , m_hookedModules(0)
        , m_maxDirectPacketSize(0)
        , m_logToConsole(1)
        , m_logToFile(1)
        , m_active(0)
        , m_loaded(0) {
        m_dirPath[0] = '\0';
        m_logPath[0] = '\0';
        m_iniPath[0] = '\0';
    }

    bool Load(const char* ifaceTag) {
        if (InterlockedCompareExchange(&m_loaded, 1, 0) != 0) {
            return true;
        }

        InitPaths();
        LoadConfig();
        ResolveApis();

        bool ignoreTimerOk = false;
        bool execSpeedOk = false;
        DisablePowerThrottling(&ignoreTimerOk, &execSpeedOk);

        if (m_highPriority != 0) {
            SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
        }

        ULONG minRes = 0, maxRes = 0, curRes = 0, actualRes = 0;
        NTSTATUS stQuery = -1;
        NTSTATUS stSet = -1;

        if (m_ntQuery) {
            stQuery = m_ntQuery(&minRes, &maxRes, &curRes);
        }

        ULONG desired = m_targetRes100ns;
        if (stQuery >= 0) {
            if (desired == 0 || desired < maxRes) {
                desired = maxRes;
            }
            if (minRes > 0 && desired > minRes) {
                desired = minRes;
            }
        } else if (desired == 0) {
            desired = 5000;
        }

        if (m_ntSet) {
            stSet = m_ntSet(desired, TRUE, &actualRes);
            if (stSet >= 0) {
                m_appliedRes100ns = desired;
                InterlockedExchange(&m_active, 1);
                m_lastAssertTick = GetTickCount64();
            }
        }

        if (m_highResSleep1 != 0) {
            g_sleep1TargetUs = (m_sleep1TargetUs <= 0) ? 0 : (m_sleep1TargetUs > 1000 ? 1000 : m_sleep1TargetUs);
            m_hookedModules = InstallSleepHooks();
        }

        char netPatchStatus[96];
        if (m_maxDirectPacketSize > 0) {
            uint32_t clamped = m_maxDirectPacketSize;
            if (clamped < 1200) clamped = 1200;
            if (clamped > 65000) clamped = 65000;
            uintptr_t patchAddr = 0;
            if (InstallNetDirectPatch(clamped, &patchAddr)) {
                std::snprintf(netPatchStatus, sizeof(netPatchStatus), "%lu(Patched@0x%08lX)",
                    static_cast<unsigned long>(clamped),
                    static_cast<unsigned long>(patchAddr));
            } else {
                std::snprintf(netPatchStatus, sizeof(netPatchStatus), "%lu(SigNotFound)",
                    static_cast<unsigned long>(clamped));
            }
        } else {
            std::snprintf(netPatchStatus, sizeof(netPatchStatus), "Off");
        }

        char msg[768];
        if (stSet >= 0) {
            std::snprintf(
                msg, sizeof(msg),
                "[srcds_timer_unlock] Loaded OK (%s) | PID=%lu | Desired=%.4fms | Actual=%.4fms (Range %.4f..%.4fms) | IgnoreTimerThrottle=%s | ExecSpeedThrottle=%s | HighPrio=%d | HighResSleep1=%s(%ldus,mods=%d) | MaxDirectPacket=%s\n",
                ifaceTag ? ifaceTag : "VSP",
                GetCurrentProcessId(),
                desired / 10000.0,
                actualRes / 10000.0,
                maxRes / 10000.0,
                minRes / 10000.0,
                ignoreTimerOk ? "Disabled" : "N/A(Win10)",
                execSpeedOk ? "Disabled" : "N/A",
                m_highPriority,
                m_highResSleep1 ? "On" : "Off",
                g_sleep1TargetUs,
                m_hookedModules,
                netPatchStatus);
        } else {
            std::snprintf(
                msg, sizeof(msg),
                "[srcds_timer_unlock] Loaded with warning (%s): NtSetTimerResolution failed (status=0x%08lX) | HighResSleep1=%s(%ldus,mods=%d) | MaxDirectPacket=%s\n",
                ifaceTag ? ifaceTag : "VSP",
                static_cast<unsigned long>(stSet),
                m_highResSleep1 ? "On" : "Off",
                g_sleep1TargetUs,
                m_hookedModules,
                netPatchStatus);
        }

        LogMessage(msg, true);
        return true;
    }

    void Unload() {
        RemoveNetDirectPatch();
        RemoveSleepHooks();
        ReleaseTimer("Unload");
        InterlockedExchange(&m_loaded, 0);
    }

    void Pause() {
        InterlockedExchange(&g_hookActive, 0);
        ReleaseTimer("Pause");
    }

    void UnPause() {
        ReassertTimer(true);
        if (m_highResSleep1 != 0 && m_hookedModules > 0) {
            InterlockedExchange(&g_hookActive, 1);
        }
    }

    const char* GetDescription() const {
        return "SRCDS Per-Process Timer Unlock v1.3 (Zero-Driver, VSP002/003)";
    }

    void GameFrame() {
        if (m_reassertIntervalMs == 0 || m_appliedRes100ns == 0 || !m_ntSet) {
            return;
        }
        ULONGLONG now = GetTickCount64();
        if (now - m_lastAssertTick >= m_reassertIntervalMs) {
            m_lastAssertTick = now;
            ReassertTimer(false);
        }
    }

    void ReassertTimer(bool force) {
        if (!m_ntSet || m_appliedRes100ns == 0) return;
        if (!force && InterlockedCompareExchange(&m_active, 1, 1) == 0) return;

        ULONG actualRes = 0;
        if (m_ntSet(m_appliedRes100ns, TRUE, &actualRes) >= 0) {
            InterlockedExchange(&m_active, 1);
            m_lastAssertTick = GetTickCount64();
        }
    }

    void ReleaseTimer(const char* reason) {
        if (InterlockedCompareExchange(&m_active, 0, 1) == 1) {
            ULONG actualRes = 0;
            if (m_ntSet && m_appliedRes100ns > 0) {
                m_ntSet(m_appliedRes100ns, FALSE, &actualRes);
            }
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                "[srcds_timer_unlock] Released timer resolution (%s). Current=%.4fms\n",
                reason ? reason : "Exit",
                actualRes / 10000.0);
            LogMessage(msg, false);
        }
    }

private:
    void InitPaths() {
        char modPath[MAX_PATH] = { 0 };
        if (g_hSelfModule && GetModuleFileNameA(g_hSelfModule, modPath, MAX_PATH) > 0) {
            char* lastSlash = std::strrchr(modPath, '\\');
            if (!lastSlash) lastSlash = std::strrchr(modPath, '/');
            if (lastSlash) {
                size_t dirLen = static_cast<size_t>(lastSlash - modPath);
                if (dirLen < sizeof(m_dirPath) - 1) {
                    std::memcpy(m_dirPath, modPath, dirLen);
                    m_dirPath[dirLen] = '\0';
                }
            }
        }
        if (m_dirPath[0] != '\0') {
            std::snprintf(m_iniPath, sizeof(m_iniPath), "%s\\srcds_timer_unlock.ini", m_dirPath);
            std::snprintf(m_logPath, sizeof(m_logPath), "%s\\srcds_timer_unlock.log", m_dirPath);
        } else {
            std::snprintf(m_iniPath, sizeof(m_iniPath), "srcds_timer_unlock.ini");
            std::snprintf(m_logPath, sizeof(m_logPath), "srcds_timer_unlock.log");
        }
    }

    void LoadConfig() {
        m_targetRes100ns = GetPrivateProfileIntA("TimerUnlock", "TargetResolution100ns", 5000, m_iniPath);
        m_reassertIntervalMs = GetPrivateProfileIntA("TimerUnlock", "ReassertIntervalMs", 5000, m_iniPath);
        m_highPriority = GetPrivateProfileIntA("TimerUnlock", "HighPriority", 0, m_iniPath);
        m_highResSleep1 = GetPrivateProfileIntA("TimerUnlock", "HighResSleep1", 1, m_iniPath);
        m_sleep1TargetUs = static_cast<LONG>(GetPrivateProfileIntA("TimerUnlock", "Sleep1TargetUs", 500, m_iniPath));
        m_maxDirectPacketSize = GetPrivateProfileIntA("TimerUnlock", "MaxDirectPacketSize", 0, m_iniPath);
        m_logToConsole = GetPrivateProfileIntA("TimerUnlock", "LogToConsole", 1, m_iniPath);
        m_logToFile = GetPrivateProfileIntA("TimerUnlock", "LogToFile", 1, m_iniPath);
    }

    void ResolveApis() {
        HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
        if (hNtdll) {
            m_ntQuery = reinterpret_cast<NtQueryTimerResolutionFn>(GetProcAddress(hNtdll, "NtQueryTimerResolution"));
            m_ntSet = reinterpret_cast<NtSetTimerResolutionFn>(GetProcAddress(hNtdll, "NtSetTimerResolution"));
        }

        HMODULE hTier0 = GetModuleHandleA("tier0.dll");
        if (hTier0) {
            m_tier0Msg = reinterpret_cast<Tier0MsgFn>(GetProcAddress(hTier0, "Msg"));
            if (!m_tier0Msg) {
                m_tier0Msg = reinterpret_cast<Tier0MsgFn>(GetProcAddress(hTier0, "?Msg@@YAXPBDZZ"));
            }
        }
    }

    void DisablePowerThrottling(bool* outIgnoreTimerOk, bool* outExecSpeedOk) {
        *outIgnoreTimerOk = false;
        *outExecSpeedOk = false;

        HMODULE hK32 = GetModuleHandleA("kernel32.dll");
        if (!hK32) return;

        auto pSetProcessInformation = reinterpret_cast<SetProcessInformationFn>(
            GetProcAddress(hK32, "SetProcessInformation"));
        if (!pSetProcessInformation) return;

        constexpr int kProcessPowerThrottling = 4;

        MY_PROCESS_POWER_THROTTLING_STATE stTimer = {};
        stTimer.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        stTimer.ControlMask = PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
        stTimer.StateMask = 0;
        if (pSetProcessInformation(GetCurrentProcess(), kProcessPowerThrottling, &stTimer, sizeof(stTimer))) {
            *outIgnoreTimerOk = true;
        }

        MY_PROCESS_POWER_THROTTLING_STATE stSpeed = {};
        stSpeed.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        stSpeed.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        stSpeed.StateMask = 0;
        if (pSetProcessInformation(GetCurrentProcess(), kProcessPowerThrottling, &stSpeed, sizeof(stSpeed))) {
            *outExecSpeedOk = true;
        }
    }

    void LogMessage(const char* text, bool truncateFile) {
        if (!text) return;
        OutputDebugStringA(text);
        if (m_logToConsole && m_tier0Msg) {
            m_tier0Msg("%s", text);
        }
        if (m_logToFile && m_logPath[0] != '\0') {
            FILE* fp = std::fopen(m_logPath, truncateFile ? "wb" : "ab");
            if (fp) {
                SYSTEMTIME st;
                GetLocalTime(&st);
                std::fprintf(fp, "[%04u-%02u-%02u %02u:%02u:%02u] %s",
                    st.wYear, st.wMonth, st.wDay,
                    st.wHour, st.wMinute, st.wSecond,
                    text);
                std::fclose(fp);
            }
        }
    }

    NtQueryTimerResolutionFn m_ntQuery;
    NtSetTimerResolutionFn m_ntSet;
    Tier0MsgFn m_tier0Msg;
    ULONG m_targetRes100ns;
    ULONG m_appliedRes100ns;
    ULONG m_reassertIntervalMs;
    ULONGLONG m_lastAssertTick;
    int m_highPriority;
    int m_highResSleep1;
    LONG m_sleep1TargetUs;
    int m_hookedModules;
    UINT m_maxDirectPacketSize;
    int m_logToConsole;
    int m_logToFile;
    volatile LONG m_active;
    volatile LONG m_loaded;
    char m_dirPath[MAX_PATH];
    char m_iniPath[MAX_PATH];
    char m_logPath[MAX_PATH];
};

static CTimerUnlockCore g_Core;

// ---------------------------------------------------------------------------
// VSP 002 Adapter (L4D1 / L4D2 / OrangeBox / Source 2013)
// ---------------------------------------------------------------------------
class CTimerUnlockVsp002 final : public IServerPluginCallbacks002 {
public:
    bool Load(CreateInterfaceFn, CreateInterfaceFn) override { return g_Core.Load("VSP002"); }
    void Unload(void) override { g_Core.Unload(); }
    void Pause(void) override { g_Core.Pause(); }
    void UnPause(void) override { g_Core.UnPause(); }
    const char* GetPluginDescription(void) override { return g_Core.GetDescription(); }
    void LevelInit(char const*) override { g_Core.ReassertTimer(true); }
    void ServerActivate(edict_t*, int, int) override { g_Core.ReassertTimer(true); }
    void GameFrame(bool) override { g_Core.GameFrame(); }
    void LevelShutdown(void) override {}
    void ClientActive(edict_t*) override {}
    void ClientDisconnect(edict_t*) override {}
    void ClientPutInServer(edict_t*, char const*) override {}
    void SetCommandClient(int) override {}
    void ClientSettingsChanged(edict_t*) override {}
    PLUGIN_RESULT ClientConnect(bool*, edict_t*, const char*, const char*, char*, int) override { return PLUGIN_CONTINUE; }
    PLUGIN_RESULT ClientCommand(edict_t*, const CCommand&) override { return PLUGIN_CONTINUE; }
    PLUGIN_RESULT NetworkIDValidated(const char*, const char*) override { return PLUGIN_CONTINUE; }
    void OnQueryCvarValueFinished(QueryCvarCookie_t, edict_t*, EQueryCvarValueStatus, const char*, const char*) override {}
};

// ---------------------------------------------------------------------------
// VSP 003 Adapter (Alien Swarm / ASRD / Portal 2 / CS:GO)
// ---------------------------------------------------------------------------
class CTimerUnlockVsp003 final : public IServerPluginCallbacks003 {
public:
    bool Load(CreateInterfaceFn, CreateInterfaceFn) override { return g_Core.Load("VSP003"); }
    void Unload(void) override { g_Core.Unload(); }
    void Pause(void) override { g_Core.Pause(); }
    void UnPause(void) override { g_Core.UnPause(); }
    const char* GetPluginDescription(void) override { return g_Core.GetDescription(); }
    void LevelInit(char const*) override { g_Core.ReassertTimer(true); }
    void ServerActivate(edict_t*, int, int) override { g_Core.ReassertTimer(true); }
    void GameFrame(bool) override { g_Core.GameFrame(); }
    void LevelShutdown(void) override {}
    void ClientActive(edict_t*) override {}
    void ClientFullyConnect(edict_t*) override {}
    void ClientDisconnect(edict_t*) override {}
    void ClientPutInServer(edict_t*, char const*) override {}
    void SetCommandClient(int) override {}
    void ClientSettingsChanged(edict_t*) override {}
    PLUGIN_RESULT ClientConnect(bool*, edict_t*, const char*, const char*, char*, int) override { return PLUGIN_CONTINUE; }
    PLUGIN_RESULT ClientCommand(edict_t*, const CCommand&) override { return PLUGIN_CONTINUE; }
    PLUGIN_RESULT NetworkIDValidated(const char*, const char*) override { return PLUGIN_CONTINUE; }
    void OnQueryCvarValueFinished(QueryCvarCookie_t, edict_t*, EQueryCvarValueStatus, const char*, const char*) override {}
    void OnEdictAllocated(edict_t*) override {}
    void OnEdictFreed(const edict_t*) override {}
};

static CTimerUnlockVsp002 g_Plugin002;
static CTimerUnlockVsp003 g_Plugin003;

extern "C" __declspec(dllexport) void* __cdecl CreateInterface(const char* pName, int* pReturnCode) {
    if (pName) {
        if (std::strcmp(pName, "ISERVERPLUGINCALLBACKS003") == 0) {
            if (pReturnCode) *pReturnCode = 0;
            return static_cast<IServerPluginCallbacks003*>(&g_Plugin003);
        }
        if (std::strcmp(pName, "ISERVERPLUGINCALLBACKS002") == 0 ||
            std::strcmp(pName, "ISERVERPLUGINCALLBACKS001") == 0) {
            if (pReturnCode) *pReturnCode = 0;
            return static_cast<IServerPluginCallbacks002*>(&g_Plugin002);
        }
    }
    if (pReturnCode) *pReturnCode = 1;
    return nullptr;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hSelfModule = hModule;
    } else if (ul_reason_for_call == DLL_THREAD_DETACH) {
        CleanupThreadWaitableTimer();
    } else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        if (lpReserved == nullptr) {
            RemoveNetDirectPatch();
            RemoveSleepHooks();
            g_Core.ReleaseTimer("DLL_PROCESS_DETACH");
        }
        if (g_tlsTimerSlot != TLS_OUT_OF_INDEXES) {
            TlsFree(g_tlsTimerSlot);
            g_tlsTimerSlot = TLS_OUT_OF_INDEXES;
        }
    }
    return TRUE;
}
