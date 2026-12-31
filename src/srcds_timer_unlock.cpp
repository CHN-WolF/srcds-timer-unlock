// srcds_timer_unlock.cpp
// Source Engine (Win32 x86) Native Valve Server Plugin (VSP)
// Supports both ISERVERPLUGINCALLBACKS002 (L4D1/L4D2/OrangeBox/Source2013)
// and ISERVERPLUGINCALLBACKS003 (Alien Swarm/ASRD/Portal 2/CS:GO).
// Zero-driver, zero-BCD, zero-registry per-process high-resolution timer unlock for srcds.exe.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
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
// Optional In-Memory NET_SendLong Split-Queue Removal Patch (ASRD engine.dll)
// Stock ASRD clamps net_splitrate to 2, so in NET_SendLong chunk index >= 2
// is deferred to CQueuedPacketSender (25ms+ delay at rate=100000). Because
// client NET_GetLong only keeps ONE split-packet reassembly slot per server,
// tick T+1's immediate chunk 0/1 arrives before tick T's delayed chunk 2 and
// wipes out both packets (mutual self-destruction at 100 tick!).
// Patching the sole `jge +0x12` (7D 12 -> 90 90) at NET_SendLong makes ALL
// 1200B chunks fire immediately back-to-back in strict FIFO order.
// Restored cleanly on Unload() / DLL_PROCESS_DETACH.
// ---------------------------------------------------------------------------
static constexpr size_t kSplitQueueSigSize = 33;
static constexpr size_t kSplitQueuePatchOffset = 13; // 7D 12 (jge +0x12)
static uint8_t* g_splitQueuePatchAddr = nullptr;
static uint8_t g_splitQueuePatchOrig[2] = {};
static bool g_splitQueuePatchApplied = false;

static bool InstallDisableSplitQueuePatch(uintptr_t* outAddr) {
    if (outAddr) *outAddr = 0;
    if (g_splitQueuePatchApplied) {
        if (outAddr) *outAddr = reinterpret_cast<uintptr_t>(g_splitQueuePatchAddr);
        return true;
    }

    HMODULE hEngine = GetModuleHandleA("engine.dll");
    if (!hEngine) return false;

    auto base = reinterpret_cast<uint8_t*>(hEngine);
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    static const uint8_t kMid[9] = {
        0x8B, 0x54, 0x24, 0x18,       // mov edx, [esp+0x18]
        0x3B, 0x51, 0x30,             // cmp edx, [ecx+0x30]
        0x7D, 0x12                    // jge +0x12  <-- patch to 90 90
    };
    static const uint8_t kTail[13] = {
        0x81, 0x78, 0x30, 0xB8, 0xDE, 0x08, 0x00, // cmp dword ptr [eax+0x30], 0x8DEB8
        0x0F, 0x85, 0xB7, 0x00, 0x00, 0x00        // jne +0xB7 (immediate sendto)
    };

    auto sec = IMAGE_FIRST_SECTION(nt);
    uint8_t* found = nullptr;
    int matchCount = 0;

    for (WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        size_t sz = sec->Misc.VirtualSize ? sec->Misc.VirtualSize : sec->SizeOfRawData;
        if (sz < kSplitQueueSigSize) continue;
        uint8_t* start = base + sec->VirtualAddress;
        size_t limit = sz - kSplitQueueSigSize;
        for (size_t i = 0; i <= limit; ++i) {
            if (start[i] == 0x8B && start[i + 1] == 0x0D &&
                start[i + 15] == 0xA1 &&
                std::memcmp(start + i + 6, kMid, sizeof(kMid)) == 0 &&
                std::memcmp(start + i + 20, kTail, sizeof(kTail)) == 0) {
                found = start + i + kSplitQueuePatchOffset;
                ++matchCount;
            }
        }
    }

    if (matchCount != 1 || !found) return false;

    DWORD oldProt = 0;
    if (!VirtualProtect(found, 2, PAGE_EXECUTE_READWRITE, &oldProt)) {
        return false;
    }
    g_splitQueuePatchOrig[0] = found[0];
    g_splitQueuePatchOrig[1] = found[1];
    found[0] = 0x90;
    found[1] = 0x90;
    DWORD dummy = 0;
    VirtualProtect(found, 2, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), found, 2);

    g_splitQueuePatchAddr = found;
    g_splitQueuePatchApplied = true;
    if (outAddr) *outAddr = reinterpret_cast<uintptr_t>(found);
    return true;
}

static void RemoveDisableSplitQueuePatch() {
    if (!g_splitQueuePatchApplied || !g_splitQueuePatchAddr) return;
    DWORD oldProt = 0;
    if (VirtualProtect(g_splitQueuePatchAddr, 2, PAGE_EXECUTE_READWRITE, &oldProt)) {
        g_splitQueuePatchAddr[0] = g_splitQueuePatchOrig[0];
        g_splitQueuePatchAddr[1] = g_splitQueuePatchOrig[1];
        DWORD dummy = 0;
        VirtualProtect(g_splitQueuePatchAddr, 2, oldProt, &dummy);
        FlushInstructionCache(GetCurrentProcess(), g_splitQueuePatchAddr, 2);
    }
    g_splitQueuePatchApplied = false;
    g_splitQueuePatchAddr = nullptr;
}

// ---------------------------------------------------------------------------
// Optional In-Memory NET_SendPacket Direct-Send Threshold & Adaptive Fallback
// (ASRD engine.dll)
// Replaces the 23 bytes at NET_SendPacket's split decision:
//   3B FE                    cmp edi, esi
//   7F 55                    jg  NET_SendLong (+0x59)
//   8B 0D xx xx xx xx        mov ecx, [net_queued_packet_thread]
//   81 79 30 B8 DE 08 00     cmp dword ptr [ecx+0x30], 0x8DEB8
//   75 04                    jne NET_SendTo (+0x17)
//   85 ED                    test ebp, ebp
//   75 42                    jne NET_SendLong (+0x59)
//
// Mode 1 (AdaptiveSplitFallback=0, pure inline 23 bytes):
//   Connectionless packets (ebp == NULL, A2S/Master) keep stock 1200B split.
//   Connected players send direct UDP up to MaxDirectPacketSize.
//
// Mode 2 (AdaptiveSplitFallback=1, 23 bytes with fast-path):
//   wireLen <= 1200 (99% of packets) -> direct NET_SendTo (zero call overhead).
//   ebp == NULL (A2S/Master)         -> stock NET_SendLong.
//   ebp != NULL && wireLen > 1200    -> calls ShouldUseSplitPacket(ebp, edi):
//     * Always splits if wireLen > MaxDirectPacketSize.
//     * Monitors CNetChan m_nOutSequenceNr (+0x08), m_nOutSequenceNrAck (+0x10),
//       and FLOW_OUTGOING avglatency (+0x564). When unacked packets exceed
//       normal in-flight budget (e.g. an oversized MissionComplete IPv4-fragmented
//       datagram dropped by NAT/ISP), fires ONE clean NET_SendLong burst
//       (non-fragmented 1200B chunks, strict FIFO with DisableSplitQueue=1)
//       with a per-client reassembly cooldown, cutting 1.53s stalls to ~0.10-0.15s.
// Restored cleanly on Unload() / DLL_PROCESS_DETACH.
// ---------------------------------------------------------------------------
static constexpr size_t kNetPatchSize = 23;
static uint8_t* g_netPatchAddr = nullptr;
static uint8_t g_netPatchOrig[kNetPatchSize] = {};
static bool g_netPatchApplied = false;

struct AdaptiveFallbackSlot {
    void*     chan;
    int       lastFallbackAck;
    ULONGLONG lastFallbackTickMs;
    ULONGLONG lastSeenTickMs;
};
static constexpr int kMaxFallbackSlots = 64;
static AdaptiveFallbackSlot g_fallbackSlots[kMaxFallbackSlots] = {};
static CRITICAL_SECTION g_fallbackLock;
static bool g_fallbackLockInit = false;
static uint32_t g_adaptiveMaxDirect = 60000;
static int g_adaptiveMarginTicks = 6;
static int g_logLargePacketMinBytes = 0;
static int g_peakLoggedWireBytes = 0;
static ULONGLONG g_lastFallbackLogMs = 0;
static ULONGLONG g_lastLargeLogMs = 0;
static volatile LONG g_adaptiveFallbackTotal = 0;

static void LogAdaptiveFallbackEvent(int wireLen, int chunks, int unacked, int threshold, int outSeq, int outSeqAck, int latMs, LONG total);
static void LogLargePacketEvent(int wireLen, int outSeq, int outSeqAck, int unacked, int latMs, bool isPeak);

static int __fastcall ShouldUseSplitPacket(void* pChan, int wireLen) {
    if (wireLen > static_cast<int>(g_adaptiveMaxDirect)) {
        return 1;
    }
    if (!pChan) {
        return 1;
    }

    const auto* raw = reinterpret_cast<const uint8_t*>(pChan);
    const int outSeq    = *reinterpret_cast<const int*>(raw + 0x08);
    const int outSeqAck = *reinterpret_cast<const int*>(raw + 0x10);
    float avgLat        = *reinterpret_cast<const float*>(raw + 0x564);

    if (!(avgLat >= 0.0f && avgLat <= 2.0f)) {
        avgLat = 0.05f;
    }
    const int latMs = static_cast<int>(avgLat * 1000.0f + 0.5f);
    const int unacked = (outSeq > 0 && outSeqAck > 0 && outSeq >= outSeqAck) ? (outSeq - outSeqAck) : 0;

    if (g_logLargePacketMinBytes > 0 && wireLen >= g_logLargePacketMinBytes) {
        ULONGLONG now = GetTickCount64();
        bool isPeak = (wireLen > g_peakLoggedWireBytes);
        if (isPeak || (now - g_lastLargeLogMs) >= 1000ULL) {
            if (isPeak) g_peakLoggedWireBytes = wireLen;
            g_lastLargeLogMs = now;
            LogLargePacketEvent(wireLen, outSeq, outSeqAck, unacked, latMs, isPeak);
        }
    }

    if (outSeq <= 0 || outSeqAck <= 0 || outSeq < outSeqAck || unacked <= 0 || unacked > 10000) {
        return 0;
    }

    int margin = g_adaptiveMarginTicks;
    if (margin < 3) margin = 3;
    if (margin > 64) margin = 64;

    int threshold = static_cast<int>(avgLat * 120.0f) + margin;
    if (threshold < margin) threshold = margin;

    if (unacked < threshold) {
        return 0;
    }

    const int chunks = (wireLen + 1187) / 1188;
    ULONGLONG cooldownMs = static_cast<ULONGLONG>(latMs) + static_cast<ULONGLONG>(chunks) * 10ULL + 50ULL;
    if (cooldownMs < 110ULL) cooldownMs = 110ULL;
    if (cooldownMs > 600ULL) cooldownMs = 600ULL;

    const ULONGLONG now = GetTickCount64();
    bool fireSplit = false;
    bool shouldLog = false;
    LONG totalCount = 0;

    if (g_fallbackLockInit) EnterCriticalSection(&g_fallbackLock);

    AdaptiveFallbackSlot* slot = nullptr;
    AdaptiveFallbackSlot* oldest = &g_fallbackSlots[0];
    for (int i = 0; i < kMaxFallbackSlots; ++i) {
        if (g_fallbackSlots[i].chan == pChan) {
            slot = &g_fallbackSlots[i];
            break;
        }
        if (g_fallbackSlots[i].chan == nullptr) {
            slot = &g_fallbackSlots[i];
            break;
        }
        if (g_fallbackSlots[i].lastSeenTickMs < oldest->lastSeenTickMs) {
            oldest = &g_fallbackSlots[i];
        }
    }
    if (!slot) {
        slot = oldest;
    }
    if (slot->chan != pChan) {
        slot->chan = pChan;
        slot->lastFallbackAck = 0;
        slot->lastFallbackTickMs = 0;
    }
    slot->lastSeenTickMs = now;

    if (!(slot->lastFallbackAck == outSeqAck &&
          slot->lastFallbackTickMs != 0 &&
          (now - slot->lastFallbackTickMs) < cooldownMs)) {
        slot->lastFallbackAck = outSeqAck;
        slot->lastFallbackTickMs = now;
        fireSplit = true;
        totalCount = InterlockedIncrement(&g_adaptiveFallbackTotal);
        if (g_lastFallbackLogMs == 0 || (now - g_lastFallbackLogMs) >= 1500ULL) {
            g_lastFallbackLogMs = now;
            shouldLog = true;
        }
    }

    if (g_fallbackLockInit) LeaveCriticalSection(&g_fallbackLock);

    if (shouldLog) {
        LogAdaptiveFallbackEvent(wireLen, chunks, unacked, threshold, outSeq, outSeqAck, latMs, totalCount);
    }

    return fireSplit ? 1 : 0;
}

static bool InstallNetDirectPatch(uint32_t maxDirectPacket, bool adaptiveFallback, int marginTicks, int logMinBytes, uintptr_t* outAddr) {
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
    if (adaptiveFallback) {
        g_adaptiveMaxDirect = maxDirectPacket;
        g_adaptiveMarginTicks = marginTicks;
        g_logLargePacketMinBytes = logMinBytes;
        g_peakLoggedWireBytes = 0;
        g_lastFallbackLogMs = 0;
        g_lastLargeLogMs = 0;
        std::memset(g_fallbackSlots, 0, sizeof(g_fallbackSlots));
        if (!g_fallbackLockInit) {
            InitializeCriticalSection(&g_fallbackLock);
            g_fallbackLockInit = true;
        }

        int32_t relCall = static_cast<int32_t>(
            reinterpret_cast<intptr_t>(&ShouldUseSplitPacket) -
            reinterpret_cast<intptr_t>(found + 17));

        patch[0]  = 0x3B; // cmp edi, esi (wireLen <= maxroutable 1200?)
        patch[1]  = 0xFE;
        patch[2]  = 0x7E; // jle NET_SendTo (+0x17)
        patch[3]  = 0x13;
        patch[4]  = 0x85; // test ebp, ebp (connectionless A2S/Master?)
        patch[5]  = 0xED;
        patch[6]  = 0x74; // je NET_SendLong (+0x59)
        patch[7]  = 0x51;
        patch[8]  = 0x8B; // mov ecx, ebp (arg1 = CNetChan*)
        patch[9]  = 0xCD;
        patch[10] = 0x8B; // mov edx, edi (arg2 = wireLen)
        patch[11] = 0xD7;
        patch[12] = 0xE8; // call ShouldUseSplitPacket
        std::memcpy(&patch[13], &relCall, 4);
        patch[17] = 0x85; // test eax, eax
        patch[18] = 0xC0;
        patch[19] = 0x75; // jne NET_SendLong (+0x59)
        patch[20] = 0x44;
        patch[21] = 0x90; // fall through to NET_SendTo (+0x17)
        patch[22] = 0x90;
    } else {
        patch[0]  = 0x85; // test ebp, ebp (INetChannel* chan)
        patch[1]  = 0xED;
        patch[2]  = 0x75; // jne +0x0A (connected player -> MaxDirectPacketSize)
        patch[3]  = 0x06;
        patch[4]  = 0x3B; // cmp edi, esi (connectionless A2S/Master -> stock 1200B)
        patch[5]  = 0xFE;
        patch[6]  = 0x7F; // jg NET_SendLong (+0x59)
        patch[7]  = 0x51;
        patch[8]  = 0xEB; // jmp NET_SendTo (+0x17)
        patch[9]  = 0x0D;
        patch[10] = 0x81; // cmp edi, maxDirectPacket
        patch[11] = 0xFF;
        std::memcpy(&patch[12], &maxDirectPacket, 4);
        patch[16] = 0x7F; // jg NET_SendLong (+0x59)
        patch[17] = 0x47;
        patch[18] = 0xEB; // jmp NET_SendTo (+0x17)
        patch[19] = 0x03;
        patch[20] = 0x90;
        patch[21] = 0x90;
        patch[22] = 0x90;
    }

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
// Optional ASRD SDKHooks Cross-Heap Fix (gEntList.m_entityListeners)
// SourceMod's sdkhooks.ext.2.swarm.dll allocates m_entityListeners via CRT
// HeapAlloc (capacity 8) instead of tier0.dll!g_pMemAlloc. When the 9th
// IEntityListener (e.g. CASW_Laser_Mine) triggers _server_asrd.dll's
// tier0!Realloc, dlrealloc reads the Windows LFH header and crashes (0xC0000005).
// Migrating / pre-allocating m_entityListeners with 512 slots (2048B, fits
// inside tier0 SBH) eliminates the cross-heap Realloc/Free crash completely.
// Supports both stock server.dll and proxy setups (_server_asrd.dll).
// ---------------------------------------------------------------------------
class IMemAllocMinimal {
public:
    virtual void* AllocDebug(size_t nSize, const char* pFileName, int nLine) = 0; // +0x00
    virtual void* Alloc(size_t nSize) = 0;                                         // +0x04
};

struct UtlVectorRaw {
    void** m_pMemory;          // +0x00
    int    m_nAllocationCount; // +0x04
    int    m_nGrowSize;        // +0x08
    int    m_Size;             // +0x0C
    void** m_pElements;        // +0x10
};

static UtlVectorRaw* g_entListenersVec = nullptr;
static bool g_entListenersMigrated = false;

static UtlVectorRaw* FindAsrdEntityListenersVec() {
    if (g_entListenersVec) return g_entListenersVec;

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (hSnap == INVALID_HANDLE_VALUE) return nullptr;

    MODULEENTRY32W me = {};
    me.dwSize = sizeof(me);

    static const uint8_t kMid1[6] = { 0x33, 0xC0, 0x53, 0x8B, 0x5C, 0x24 };
    static const uint8_t kMid2[3] = { 0x56, 0x8B, 0x35 };
    static const uint8_t kMid3[3] = { 0x85, 0xC9, 0x7E };
    static const uint8_t kGrowTail[3] = { 0x85, 0xC0, 0x78 };

    UtlVectorRaw* foundVec = nullptr;
    int matchCount = 0;

    if (Module32FirstW(hSnap, &me)) {
        do {
            if (_wcsicmp(me.szModule, L"server.dll") != 0 &&
                _wcsicmp(me.szModule, L"_server_asrd.dll") != 0) {
                continue;
            }
            // Skip tiny proxy/Metamod server.dll modules (< 4 MB)
            if (me.modBaseSize < 4 * 1024 * 1024) {
                continue;
            }
            auto base = reinterpret_cast<uint8_t*>(me.modBaseAddr);
            auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE) continue;
            auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
            if (nt->Signature != IMAGE_NT_SIGNATURE) continue;

            uintptr_t imgStart = reinterpret_cast<uintptr_t>(base);
            uintptr_t imgEnd = imgStart + nt->OptionalHeader.SizeOfImage;
            auto sec = IMAGE_FIRST_SECTION(nt);

            for (WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s, ++sec) {
                if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
                size_t sz = sec->Misc.VirtualSize ? sec->Misc.VirtualSize : sec->SizeOfRawData;
                if (sz < 0x64) continue;
                uint8_t* start = base + sec->VirtualAddress;
                size_t limit = sz - 0x64;
                for (size_t i = 0; i <= limit; ++i) {
                    if (start[i] == 0x8B && start[i + 1] == 0x0D &&
                        std::memcmp(start + i + 6, kMid1, sizeof(kMid1)) == 0 &&
                        (start[i + 12] == 0x08 || start[i + 12] == 0x0C) &&
                        std::memcmp(start + i + 13, kMid2, sizeof(kMid2)) == 0 &&
                        std::memcmp(start + i + 20, kMid3, sizeof(kMid3)) == 0) {
                        uint32_t addrSize = 0, addrMem = 0;
                        std::memcpy(&addrSize, start + i + 2, 4);
                        std::memcpy(&addrMem, start + i + 16, 4);
                        if (addrSize != addrMem + 12 ||
                            addrMem < imgStart ||
                            addrMem + sizeof(UtlVectorRaw) > imgEnd) {
                            continue;
                        }
                        const uint32_t expectedAlloc = addrMem + 4;
                        const uint32_t expectedGrow = addrMem + 8;
                        bool hasLoopCmp = false;
                        bool hasAllocLoad = false;
                        bool hasGrowLoad = false;
                        for (size_t j = 23; j <= 84; ++j) {
                            if (!hasLoopCmp &&
                                start[i + j] == 0x39 && start[i + j + 1] == 0x1C && start[i + j + 2] == 0x86) {
                                hasLoopCmp = true;
                            }
                            if (!hasAllocLoad &&
                                start[i + j] == 0x8B && start[i + j + 1] == 0x15) {
                                uint32_t candAlloc = 0;
                                std::memcpy(&candAlloc, start + i + j + 2, 4);
                                if (candAlloc == expectedAlloc) {
                                    hasAllocLoad = true;
                                }
                            }
                            if (!hasGrowLoad &&
                                start[i + j] == 0xA1 &&
                                std::memcmp(start + i + j + 5, kGrowTail, sizeof(kGrowTail)) == 0 &&
                                start[i + j + 9] == 0x6A && start[i + j + 10] == 0x04) {
                                uint32_t candGrow = 0;
                                std::memcpy(&candGrow, start + i + j + 1, 4);
                                if (candGrow == expectedGrow) {
                                    hasGrowLoad = true;
                                }
                            }
                        }
                        if (hasLoopCmp && hasAllocLoad && hasGrowLoad) {
                            foundVec = reinterpret_cast<UtlVectorRaw*>(static_cast<uintptr_t>(addrMem));
                            ++matchCount;
                        }
                    }
                }
            }
        } while (Module32NextW(hSnap, &me));
    }

    CloseHandle(hSnap);
    if (matchCount == 1 && foundVec) {
        g_entListenersVec = foundVec;
        return foundVec;
    }
    return nullptr;
}

static bool FixAsrdEntityListeners(char* statusBuf, size_t statusBufSize) {
    constexpr int kTargetCap = 512; // 512 * 4 = 2048 bytes (fits inside tier0 Small Block Heap)
    UtlVectorRaw* vec = FindAsrdEntityListenersVec();
    if (!vec) {
        if (statusBuf && statusBufSize) std::snprintf(statusBuf, statusBufSize, "SigNotFound");
        return false;
    }
    if (g_entListenersMigrated && vec->m_nAllocationCount >= kTargetCap) {
        if (statusBuf && statusBufSize) {
            std::snprintf(statusBuf, statusBufSize, "AlreadyOK(0x%08lX,cap=%d,cnt=%d)",
                static_cast<unsigned long>(reinterpret_cast<uintptr_t>(vec)),
                vec->m_nAllocationCount, vec->m_Size);
        }
        return true;
    }
    if (vec->m_nGrowSize < 0 || vec->m_Size < 0 ||
        vec->m_nAllocationCount < 0 || vec->m_Size > vec->m_nAllocationCount ||
        vec->m_nAllocationCount > 65536) {
        if (statusBuf && statusBufSize) {
            std::snprintf(statusBuf, statusBufSize, "UnsafeState(cap=%d,cnt=%d,grow=%d)",
                vec->m_nAllocationCount, vec->m_Size, vec->m_nGrowSize);
        }
        return false;
    }

    HMODULE hTier0 = GetModuleHandleA("tier0.dll");
    if (!hTier0) {
        if (statusBuf && statusBufSize) std::snprintf(statusBuf, statusBufSize, "NoTier0");
        return false;
    }
    auto ppMemAlloc = reinterpret_cast<IMemAllocMinimal**>(GetProcAddress(hTier0, "g_pMemAlloc"));
    if (!ppMemAlloc || !*ppMemAlloc) {
        if (statusBuf && statusBufSize) std::snprintf(statusBuf, statusBufSize, "NoMemAlloc");
        return false;
    }

    int newCap = (vec->m_nAllocationCount >= kTargetCap) ? (vec->m_nAllocationCount * 2) : kTargetCap;
    void** newBuf = static_cast<void**>((*ppMemAlloc)->Alloc(static_cast<size_t>(newCap) * sizeof(void*)));
    if (!newBuf) {
        if (statusBuf && statusBufSize) std::snprintf(statusBuf, statusBufSize, "AllocFailed");
        return false;
    }
    std::memset(newBuf, 0, static_cast<size_t>(newCap) * sizeof(void*));

    void** oldBuf = vec->m_pMemory;
    int oldCap = vec->m_nAllocationCount;
    int curCount = vec->m_Size;
    if (oldBuf && curCount > 0) {
        std::memcpy(newBuf, oldBuf, static_cast<size_t>(curCount) * sizeof(void*));
    }

    // Replace vector storage with genuine tier0 heap block.
    // Intentionally do not free oldBuf: if allocated by sdkhooks' CRT HeapAlloc,
    // passing it to tier0!Free would crash (at most ~32B leaked once per process).
    vec->m_pMemory = newBuf;
    vec->m_nAllocationCount = newCap;
    vec->m_pElements = newBuf;
    g_entListenersMigrated = true;

    if (statusBuf && statusBufSize) {
        std::snprintf(statusBuf, statusBufSize, "OK(vec=0x%08lX,old=0x%08lX,new=0x%08lX,cap=%d->%d,cnt=%d)",
            static_cast<unsigned long>(reinterpret_cast<uintptr_t>(vec)),
            static_cast<unsigned long>(reinterpret_cast<uintptr_t>(oldBuf)),
            static_cast<unsigned long>(reinterpret_cast<uintptr_t>(newBuf)),
            oldCap, newCap, curCount);
    }
    return true;
}

// ---------------------------------------------------------------------------
// Optional ASRD PackedEntity Pool Clear Fix (engine.dll CUtlRBTree overflow!)
// Stock Source Engine CClassMemoryPool<PackedEntity>::Clear() builds a temporary
// 16-bit CUtlRBTree<void*, unsigned short> (max 65,534 nodes) of every block in
// m_pHeadOfFreeList without even checking m_BlocksAllocated == 0. On 100-tick
// 16-slot horde servers, peak PackedEntity allocations exceed 65,534, making
// the next mapchange (CFrameSnapshotManager::LevelChanged) 100% crash with
// "CUtlRBTree overflow!".
// Replacing the sole call site inside CFrameSnapshotManager::LevelChanged:
//   - Fast path (m_BlocksAllocated <= 0): calls CUtlMemoryPool::Clear() directly.
//   - General path (m_BlocksAllocated > 0): uses a 32-bit HeapAlloc array +
//     std::sort + std::binary_search (no 65,534 cap) to destroy live objects
//     and then calls CUtlMemoryPool::Clear().
// Restored cleanly on Unload() / DLL_PROCESS_DETACH.
// ---------------------------------------------------------------------------
struct CUtlMemoryPoolBlobRaw {
    CUtlMemoryPoolBlobRaw* m_pPrev;    // +0x00
    CUtlMemoryPoolBlobRaw* m_pNext;    // +0x04
    int                    m_NumBytes; // +0x08
    uint8_t                m_Data[1];  // +0x0C
};

struct CUtlMemoryPoolRaw {
    int                    m_BlockSize;       // +0x00
    int                    m_BlocksPerBlob;   // +0x04
    int                    m_GrowMode;        // +0x08
    void*                  m_pHeadOfFreeList; // +0x0C
    int                    m_BlocksAllocated; // +0x10
    int                    m_PeakAlloc;       // +0x14
    uint16_t               m_nAlignment;      // +0x18
    uint16_t               m_NumBlobs;        // +0x1A
    const char*            m_pszAllocOwner;   // +0x1C
    CUtlMemoryPoolBlobRaw* m_BlobHeadPrev;    // +0x20
    CUtlMemoryPoolBlobRaw* m_BlobHeadNext;    // +0x24
};

typedef void(__thiscall* EngineThiscallVoidFn)(void* pThis);

static uint8_t* g_poolClearCallSite = nullptr;
static int32_t g_poolClearOrigRel32 = 0;
static bool g_poolClearPatched = false;
static EngineThiscallVoidFn g_packedEntityDtor = nullptr;
static EngineThiscallVoidFn g_memPoolClear = nullptr;
static volatile LONG g_poolClearCalls = 0;
static volatile LONG g_poolClearPrevented = 0;

static void LogPoolOverflowPrevented(size_t totalSlots, int liveBlocks, int peakAlloc);

static void __fastcall SafeClearPackedEntitiesPool(void* pPool) {
    auto* pool = reinterpret_cast<CUtlMemoryPoolRaw*>(pPool);
    if (!pool || !g_memPoolClear) return;

    InterlockedIncrement(&g_poolClearCalls);

    const int liveBlocks = pool->m_BlocksAllocated;
    const int blockSize = pool->m_BlockSize;
    const int peakAlloc = pool->m_PeakAlloc;

    size_t totalSlots = 0;
    auto* head = reinterpret_cast<CUtlMemoryPoolBlobRaw*>(&pool->m_BlobHeadPrev);
    if (blockSize >= 4) {
        for (CUtlMemoryPoolBlobRaw* b = pool->m_BlobHeadNext; b && b != head; b = b->m_pNext) {
            if (b->m_NumBytes > 0) {
                totalSlots += static_cast<size_t>(b->m_NumBytes / blockSize);
            }
        }
    }

    if (totalSlots >= 65534) {
        InterlockedIncrement(&g_poolClearPrevented);
        LogPoolOverflowPrevented(totalSlots, liveBlocks, peakAlloc);
    }

    // Fast path: 0 live PackedEntity objects on mapchange -> skip free-list scan completely.
    if (liveBlocks <= 0) {
        g_memPoolClear(pool);
        return;
    }

    // General path: live objects still exist -> destroy every block not on m_pHeadOfFreeList
    // using a 32-bit sorted pointer array (zero 65,534 uint16 limit).
    if (blockSize >= 4 && totalSlots > 0 && g_packedEntityDtor) {
        HANDLE hHeap = GetProcessHeap();
        void** freeArr = hHeap
            ? static_cast<void**>(HeapAlloc(hHeap, 0, (totalSlots + 1) * sizeof(void*)))
            : nullptr;
        if (freeArr) {
            size_t freeCount = 0;
            void* p = pool->m_pHeadOfFreeList;
            while (p && freeCount < totalSlots) {
                freeArr[freeCount++] = p;
                p = *reinterpret_cast<void**>(p);
            }
            if (freeCount > 1) {
                std::sort(freeArr, freeArr + freeCount);
            }

            uintptr_t align = pool->m_nAlignment ? static_cast<uintptr_t>(pool->m_nAlignment) : 1u;
            for (CUtlMemoryPoolBlobRaw* b = pool->m_BlobHeadNext; b && b != head; b = b->m_pNext) {
                if (b->m_NumBytes < blockSize) continue;
                uintptr_t dataStart = (reinterpret_cast<uintptr_t>(b) + 0x0B + align) & ~(align - 1u);
                uintptr_t dataEnd = dataStart + static_cast<uintptr_t>(b->m_NumBytes);
                for (uintptr_t cur = dataStart; cur + static_cast<uintptr_t>(blockSize) <= dataEnd; cur += static_cast<uintptr_t>(blockSize)) {
                    void* elem = reinterpret_cast<void*>(cur);
                    if (!std::binary_search(freeArr, freeArr + freeCount, elem)) {
                        g_packedEntityDtor(elem);
                    }
                }
            }

            HeapFree(hHeap, 0, freeArr);
        }
    }

    g_memPoolClear(pool);
}

static bool InstallPackedEntityPoolFix(char* statusBuf, size_t statusBufSize) {
    if (g_poolClearPatched) {
        if (statusBuf && statusBufSize) {
            std::snprintf(statusBuf, statusBufSize, "AlreadyOK(call@0x%08lX)",
                static_cast<unsigned long>(reinterpret_cast<uintptr_t>(g_poolClearCallSite)));
        }
        return true;
    }

    HMODULE hEngine = GetModuleHandleA("engine.dll");
    if (!hEngine) {
        if (statusBuf && statusBufSize) std::snprintf(statusBuf, statusBufSize, "NoEngine");
        return false;
    }

    auto base = reinterpret_cast<uint8_t*>(hEngine);
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    uintptr_t imgStart = reinterpret_cast<uintptr_t>(base);
    uintptr_t imgEnd = imgStart + nt->OptionalHeader.SizeOfImage;

    // Signature for CFrameSnapshotManager::LevelChanged() in ASRD engine.dll (53 bytes):
    //   56 8B F1 8D 4E 58 E8 ?? ?? ?? ??
    //   8D 4E 28 E8 ?? ?? ?? ??
    //   68 00 20 00 00 C7 86 94 00 00 00 00 00 00 00 6A 00 81 C6 9C 00 00 00 56 E8 ?? ?? ?? ??
    //   83 C4 0C 5E C3
    static const uint8_t kSig0[7] = { 0x56, 0x8B, 0xF1, 0x8D, 0x4E, 0x58, 0xE8 };
    static const uint8_t kSig1[4] = { 0x8D, 0x4E, 0x28, 0xE8 };
    static const uint8_t kSig2[25] = {
        0x68, 0x00, 0x20, 0x00, 0x00,
        0xC7, 0x86, 0x94, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x6A, 0x00,
        0x81, 0xC6, 0x9C, 0x00, 0x00, 0x00,
        0x56, 0xE8
    };
    static const uint8_t kSig3[5] = { 0x83, 0xC4, 0x0C, 0x5E, 0xC3 };

    auto sec = IMAGE_FIRST_SECTION(nt);
    uint8_t* levelChanged = nullptr;
    int matchCount = 0;

    for (WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        size_t sz = sec->Misc.VirtualSize ? sec->Misc.VirtualSize : sec->SizeOfRawData;
        if (sz < 53) continue;
        uint8_t* start = base + sec->VirtualAddress;
        size_t limit = sz - 53;
        for (size_t i = 0; i <= limit; ++i) {
            if (start[i] == 0x56 &&
                std::memcmp(start + i, kSig0, sizeof(kSig0)) == 0 &&
                std::memcmp(start + i + 11, kSig1, sizeof(kSig1)) == 0 &&
                std::memcmp(start + i + 19, kSig2, sizeof(kSig2)) == 0 &&
                std::memcmp(start + i + 48, kSig3, sizeof(kSig3)) == 0) {
                levelChanged = start + i;
                ++matchCount;
            }
        }
    }

    if (matchCount != 1 || !levelChanged) {
        if (statusBuf && statusBufSize) std::snprintf(statusBuf, statusBufSize, "SigNotFound");
        return false;
    }

    uint8_t* callSite = levelChanged + 14; // E8 <rel32> -> CClassMemoryPool<PackedEntity>::Clear
    int32_t origRel = 0;
    std::memcpy(&origRel, callSite + 1, 4);
    uintptr_t origClearAddr = reinterpret_cast<uintptr_t>(callSite + 5) + static_cast<intptr_t>(origRel);
    if (origClearAddr < imgStart || origClearAddr + 0x180 > imgEnd) {
        if (statusBuf && statusBufSize) std::snprintf(statusBuf, statusBufSize, "BadTarget");
        return false;
    }

    // Extract PackedEntity::~PackedEntity and CUtlMemoryPool::Clear dynamically from origClearAddr
    auto* fn = reinterpret_cast<const uint8_t*>(origClearAddr);
    static const uint8_t kDtorPre[9] = { 0x66, 0x3D, 0xFF, 0xFF, 0x75, 0x07, 0x8B, 0xCE, 0xE8 };
    static const uint8_t kDtorPost[3] = { 0x83, 0xC6, 0x34 }; // add esi, 0x34

    uintptr_t dtorAddr = 0;
    uintptr_t memClearAddr = 0;
    size_t dtorOffset = 0;

    for (size_t i = 0; i + 16 < 0x170; ++i) {
        if (fn[i] == 0x66 &&
            std::memcmp(fn + i, kDtorPre, sizeof(kDtorPre)) == 0 &&
            std::memcmp(fn + i + 13, kDtorPost, sizeof(kDtorPost)) == 0) {
            int32_t rel = 0;
            std::memcpy(&rel, fn + i + 9, 4);
            dtorAddr = reinterpret_cast<uintptr_t>(fn + i + 13) + static_cast<intptr_t>(rel);
            dtorOffset = i + 16;
            break;
        }
    }

    if (dtorAddr >= imgStart && dtorAddr < imgEnd && dtorOffset > 0) {
        for (size_t i = dtorOffset; i + 7 < 0x180; ++i) {
            if (fn[i] == 0x33 && fn[i + 1] == 0xED && fn[i + 2] == 0xE8) {
                int32_t rel = 0;
                std::memcpy(&rel, fn + i + 3, 4);
                memClearAddr = reinterpret_cast<uintptr_t>(fn + i + 7) + static_cast<intptr_t>(rel);
                break;
            }
        }
    }

    if (dtorAddr < imgStart || dtorAddr >= imgEnd || memClearAddr < imgStart || memClearAddr >= imgEnd) {
        if (statusBuf && statusBufSize) std::snprintf(statusBuf, statusBufSize, "SubSigNotFound");
        return false;
    }

    g_packedEntityDtor = reinterpret_cast<EngineThiscallVoidFn>(dtorAddr);
    g_memPoolClear = reinterpret_cast<EngineThiscallVoidFn>(memClearAddr);

    int32_t newRel = static_cast<int32_t>(
        reinterpret_cast<intptr_t>(&SafeClearPackedEntitiesPool) -
        reinterpret_cast<intptr_t>(callSite + 5));

    DWORD oldProt = 0;
    if (!VirtualProtect(callSite + 1, 4, PAGE_EXECUTE_READWRITE, &oldProt)) {
        if (statusBuf && statusBufSize) std::snprintf(statusBuf, statusBufSize, "ProtectFailed");
        return false;
    }
    std::memcpy(callSite + 1, &newRel, 4);
    DWORD dummy = 0;
    VirtualProtect(callSite + 1, 4, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), callSite, 5);

    g_poolClearCallSite = callSite;
    g_poolClearOrigRel32 = origRel;
    g_poolClearPatched = true;

    if (statusBuf && statusBufSize) {
        std::snprintf(statusBuf, statusBufSize, "OK(call@0x%08lX,dtor=0x%08lX,clear=0x%08lX)",
            static_cast<unsigned long>(reinterpret_cast<uintptr_t>(callSite)),
            static_cast<unsigned long>(dtorAddr),
            static_cast<unsigned long>(memClearAddr));
    }
    return true;
}

static void RemovePackedEntityPoolFix() {
    if (!g_poolClearPatched || !g_poolClearCallSite) return;
    DWORD oldProt = 0;
    if (VirtualProtect(g_poolClearCallSite + 1, 4, PAGE_EXECUTE_READWRITE, &oldProt)) {
        std::memcpy(g_poolClearCallSite + 1, &g_poolClearOrigRel32, 4);
        DWORD dummy = 0;
        VirtualProtect(g_poolClearCallSite + 1, 4, oldProt, &dummy);
        FlushInstructionCache(GetCurrentProcess(), g_poolClearCallSite, 5);
    }
    g_poolClearPatched = false;
    g_poolClearCallSite = nullptr;
    g_packedEntityDtor = nullptr;
    g_memPoolClear = nullptr;
}

// ---------------------------------------------------------------------------
// Optional ASRD consistency.dll sv_maxupdaterate 0.999x Truncation Fix
// Official ASRD bin/consistency.dll registers a global ICvar change callback
// that intercepts sv_maxupdaterate / sv_minupdaterate / sv_maxcmdrate /
// sv_mincmdrate whenever server tickrate is in [60, 100] and forces:
//   sv_maxupdaterate = (float)((double)tickrate * 0.999)
// At -tickrate 100 this writes 99.900002f (0x42C7CCCD), which ConVar truncates
// via cvttss2si to integer m_nValue = 99 (and clamps sv_minupdaterate to 99).
// Because engine.dll!CGameClient::SetUpdateRate reads integer m_nValue (99),
// every client's snapshot interval becomes 1/99 = 10.101ms instead of 10.0ms,
// dropping 1 snapshot every ~1 second on a 100-tick server (and 59/s on 60-tick).
//
// In-memory patch in consistency.dll:
//   1. NOPs the 8-byte `mulsd xmm0, [0.999]` so cap = (float)tickrate (100.0f).
//   2. Changes `jb +0x0E` (0x72) to `jbe +0x0E` (0x76) so values <= tickrate
//      (e.g. "100") stay untouched as exact integer strings while values > tickrate
//      are still clamped cleanly to tickrate.
//   3. If consistency.dll::Init() already truncated sv_maxupdaterate before VSP
//      loaded (e.g. 59.939999 on 60-tick or 99.900002 on hot-load), immediately
//      restores the clean integer value via VEngineCvar007.
// Restored cleanly on Unload() / DLL_PROCESS_DETACH.
// ---------------------------------------------------------------------------
typedef void* (__thiscall* ICvarFindVarFn)(void* pThis, const char* pVarName);
typedef void  (__thiscall* IConVarSetIntFn)(void* pThis, int nValue);

static constexpr size_t kConsRateSigSize = 65;
static constexpr uint64_t kDouble0999Bits = 0x3FEFF7CED916872BULL;

static uint8_t* g_maxUpdateRateMulsdAddr = nullptr;
static uint8_t  g_maxUpdateRateOrigMulsd[8] = {};
static uint8_t* g_maxUpdateRateJccAddr = nullptr;
static uint8_t  g_maxUpdateRateOrigJcc = 0;
static bool     g_maxUpdateRatePatched = false;

static bool TryRestoreClampedMaxUpdateRate(int* outRestoredInt) {
    if (outRestoredInt) *outRestoredInt = 0;

    HMODULE hVstdlib = GetModuleHandleA("vstdlib.dll");
    if (!hVstdlib) return false;
    auto createIface = reinterpret_cast<CreateInterfaceFn>(GetProcAddress(hVstdlib, "CreateInterface"));
    if (!createIface) return false;

    void* pCvar = createIface("VEngineCvar007", nullptr);
    if (!pCvar) return false;

    void** cvarVtable = *reinterpret_cast<void***>(pCvar);
    if (!cvarVtable || !cvarVtable[16]) return false;

    auto fnFindVar = reinterpret_cast<ICvarFindVarFn>(cvarVtable[16]); // +0x40 = ICvar::FindVar
    auto* pVar = reinterpret_cast<uint8_t*>(fnFindVar(pCvar, "sv_maxupdaterate"));
    if (!pVar) return false;

    // Verify ConVar layout (+0x0C = m_pszName, +0x18 = IConVar, +0x1C = m_pParent == self)
    uint8_t* pParent = *reinterpret_cast<uint8_t**>(pVar + 0x1C);
    const char* pszName = *reinterpret_cast<const char**>(pVar + 0x0C);
    if (pParent != pVar || !pszName || std::strcmp(pszName, "sv_maxupdaterate") != 0) {
        return false;
    }

    const float fVal = *reinterpret_cast<const float*>(pVar + 0x2C);
    const int nVal = *reinterpret_cast<const int*>(pVar + 0x30);
    if (nVal < 59 || nVal >= 100) return false;

    const int targetInt = nVal + 1;
    const float expectedClamped = static_cast<float>(static_cast<double>(targetInt) * 0.999);
    float diff = fVal - expectedClamped;
    if (diff < 0.0f) diff = -diff;
    if (fVal <= static_cast<float>(nVal) || diff > 0.002f) {
        return false;
    }

    void* pIConVar = pVar + 0x18;
    void** iconvarVtable = *reinterpret_cast<void***>(pIConVar);
    if (!iconvarVtable || !iconvarVtable[1]) return false;

    auto fnSetInt = reinterpret_cast<IConVarSetIntFn>(iconvarVtable[1]); // +0x04 = IConVar::SetValue(int)
    fnSetInt(pIConVar, targetInt);
    if (outRestoredInt) *outRestoredInt = targetInt;
    return true;
}

static bool InstallMaxUpdateRateClampFix(char* statusBuf, size_t statusBufSize) {
    if (g_maxUpdateRatePatched) {
        if (statusBuf && statusBufSize) {
            std::snprintf(statusBuf, statusBufSize, "AlreadyOK(0x%08lX)",
                static_cast<unsigned long>(reinterpret_cast<uintptr_t>(g_maxUpdateRateMulsdAddr)));
        }
        return true;
    }

    HMODULE hCons = GetModuleHandleA("consistency.dll");
    if (!hCons) {
        if (statusBuf && statusBufSize) std::snprintf(statusBuf, statusBufSize, "NoConsistencyDll");
        return false;
    }

    auto base = reinterpret_cast<uint8_t*>(hCons);
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    uintptr_t imgStart = reinterpret_cast<uintptr_t>(base);
    uintptr_t imgEnd = imgStart + nt->OptionalHeader.SizeOfImage;

    static const uint8_t kHead[19] = {
        0x8B, 0x45, 0xE8,                   // mov eax, [ebp-18h]
        0x66, 0x0F, 0x6E, 0xC7,             // movd xmm0, edi (tickrate)
        0xF3, 0x0F, 0xE6, 0xC0,             // cvtdq2pd xmm0, xmm0
        0x83, 0x78, 0x30, 0x14,             // cmp dword ptr [eax+30h], 14h
        0xF2, 0x0F, 0x59, 0x05              // mulsd xmm0, qword ptr [addrDouble]
    };
    static const uint8_t kTail[42] = {
        0x66, 0x0F, 0x5A, 0xC8,             // cvtpd2ps xmm1, xmm0
        0xF3, 0x0F, 0x11, 0x4D, 0xF0,       // movss [ebp-10h], xmm1
        0x7D, 0x0F,                         // jge +0x0F
        0x8B, 0x4D, 0xE4,                   // mov ecx, [ebp-1Ch]
        0x6A, 0x14,                         // push 14h
        0x8B, 0x01,                         // mov eax, [ecx]
        0xFF, 0x50, 0x04,                   // call dword ptr [eax+4]
        0xF3, 0x0F, 0x10, 0x4D, 0xF0,       // movss xmm1, [ebp-10h]
        0x8B, 0x45, 0xE0,                   // mov eax, [ebp-20h]
        0x66, 0x0F, 0x6E, 0x40, 0x30,       // movd xmm0, dword ptr [eax+30h]
        0x0F, 0x5B, 0xC0,                   // cvtdq2ps xmm0, xmm0
        0x0F, 0x2F, 0xC1,                   // comiss xmm0, xmm1
        0x72, 0x0E                          // jb +0x0E
    };

    auto sec = IMAGE_FIRST_SECTION(nt);
    uint8_t* found = nullptr;
    int matchCount = 0;

    for (WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        size_t sz = sec->Misc.VirtualSize ? sec->Misc.VirtualSize : sec->SizeOfRawData;
        if (sz < kConsRateSigSize) continue;
        uint8_t* start = base + sec->VirtualAddress;
        size_t limit = sz - kConsRateSigSize;
        for (size_t i = 0; i <= limit; ++i) {
            if (start[i] == 0x8B &&
                std::memcmp(start + i, kHead, sizeof(kHead)) == 0 &&
                std::memcmp(start + i + 23, kTail, sizeof(kTail)) == 0) {
                uint32_t addrDouble = 0;
                std::memcpy(&addrDouble, start + i + 19, 4);
                if (addrDouble >= imgStart && addrDouble + sizeof(uint64_t) <= imgEnd) {
                    uint64_t bits = 0;
                    std::memcpy(&bits, reinterpret_cast<const void*>(static_cast<uintptr_t>(addrDouble)), sizeof(bits));
                    if (bits == kDouble0999Bits) {
                        found = start + i;
                        ++matchCount;
                    }
                }
            }
        }
    }

    if (matchCount != 1 || !found) {
        if (statusBuf && statusBufSize) std::snprintf(statusBuf, statusBufSize, "SigNotFound");
        return false;
    }

    uint8_t* mulsdAddr = found + 15; // 8-byte mulsd xmm0, [0.999]
    uint8_t* jccAddr = found + 63;   // 0x72 (jb +0x0E) -> 0x76 (jbe +0x0E)
    constexpr size_t kPatchSpan = 49; // [found + 15 .. found + 63]

    DWORD oldProt = 0;
    if (!VirtualProtect(mulsdAddr, kPatchSpan, PAGE_EXECUTE_READWRITE, &oldProt)) {
        if (statusBuf && statusBufSize) std::snprintf(statusBuf, statusBufSize, "ProtectFailed");
        return false;
    }

    std::memcpy(g_maxUpdateRateOrigMulsd, mulsdAddr, 8);
    g_maxUpdateRateOrigJcc = *jccAddr;
    std::memset(mulsdAddr, 0x90, 8);
    *jccAddr = 0x76;

    DWORD dummy = 0;
    VirtualProtect(mulsdAddr, kPatchSpan, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), mulsdAddr, kPatchSpan);

    g_maxUpdateRateMulsdAddr = mulsdAddr;
    g_maxUpdateRateJccAddr = jccAddr;
    g_maxUpdateRatePatched = true;

    int restoredVal = 0;
    if (TryRestoreClampedMaxUpdateRate(&restoredVal) && restoredVal > 0) {
        if (statusBuf && statusBufSize) {
            std::snprintf(statusBuf, statusBufSize, "OK(Patched@0x%08lX,Restored=%d)",
                static_cast<unsigned long>(reinterpret_cast<uintptr_t>(mulsdAddr)),
                restoredVal);
        }
    } else {
        if (statusBuf && statusBufSize) {
            std::snprintf(statusBuf, statusBufSize, "OK(Patched@0x%08lX)",
                static_cast<unsigned long>(reinterpret_cast<uintptr_t>(mulsdAddr)));
        }
    }
    return true;
}

static void RemoveMaxUpdateRateClampFix() {
    if (!g_maxUpdateRatePatched || !g_maxUpdateRateMulsdAddr || !g_maxUpdateRateJccAddr) return;
    constexpr size_t kPatchSpan = 49;
    DWORD oldProt = 0;
    if (VirtualProtect(g_maxUpdateRateMulsdAddr, kPatchSpan, PAGE_EXECUTE_READWRITE, &oldProt)) {
        std::memcpy(g_maxUpdateRateMulsdAddr, g_maxUpdateRateOrigMulsd, 8);
        *g_maxUpdateRateJccAddr = g_maxUpdateRateOrigJcc;
        DWORD dummy = 0;
        VirtualProtect(g_maxUpdateRateMulsdAddr, kPatchSpan, oldProt, &dummy);
        FlushInstructionCache(GetCurrentProcess(), g_maxUpdateRateMulsdAddr, kPatchSpan);
    }
    g_maxUpdateRatePatched = false;
    g_maxUpdateRateMulsdAddr = nullptr;
    g_maxUpdateRateJccAddr = nullptr;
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
        , m_disableSplitQueue(0)
        , m_adaptiveSplitFallback(0)
        , m_adaptiveFallbackMarginTicks(6)
        , m_logLargePacketMinBytes(0)
        , m_fixEntityListeners(0)
        , m_fixPackedEntityPool(0)
        , m_fixMaxUpdateRateClamp(0)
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

        char splitQueueStatus[64];
        if (m_disableSplitQueue != 0) {
            uintptr_t sqAddr = 0;
            if (InstallDisableSplitQueuePatch(&sqAddr)) {
                std::snprintf(splitQueueStatus, sizeof(splitQueueStatus), "On(Patched@0x%08lX)",
                    static_cast<unsigned long>(sqAddr));
            } else {
                std::snprintf(splitQueueStatus, sizeof(splitQueueStatus), "SigNotFound");
            }
        } else {
            std::snprintf(splitQueueStatus, sizeof(splitQueueStatus), "Off");
        }

        char netPatchStatus[144];
        if (m_maxDirectPacketSize > 0) {
            uint32_t clamped = m_maxDirectPacketSize;
            if (clamped < 1200) clamped = 1200;
            if (clamped > 65000) clamped = 65000;
            uintptr_t patchAddr = 0;
            const bool useAdaptive = (m_adaptiveSplitFallback != 0);
            if (InstallNetDirectPatch(clamped, useAdaptive, m_adaptiveFallbackMarginTicks, m_logLargePacketMinBytes, &patchAddr)) {
                if (useAdaptive) {
                    std::snprintf(netPatchStatus, sizeof(netPatchStatus), "%lu+Adaptive(margin=%d,Patched@0x%08lX)",
                        static_cast<unsigned long>(clamped),
                        m_adaptiveFallbackMarginTicks,
                        static_cast<unsigned long>(patchAddr));
                } else {
                    std::snprintf(netPatchStatus, sizeof(netPatchStatus), "%lu(Patched@0x%08lX)",
                        static_cast<unsigned long>(clamped),
                        static_cast<unsigned long>(patchAddr));
                }
            } else {
                std::snprintf(netPatchStatus, sizeof(netPatchStatus), "%lu(SigNotFound)",
                    static_cast<unsigned long>(clamped));
            }
        } else {
            std::snprintf(netPatchStatus, sizeof(netPatchStatus), "Off");
        }

        char entFixStatus[160];
        if (m_fixEntityListeners != 0) {
            FixAsrdEntityListeners(entFixStatus, sizeof(entFixStatus));
        } else {
            std::snprintf(entFixStatus, sizeof(entFixStatus), "Off");
        }

        char poolFixStatus[160];
        if (m_fixPackedEntityPool != 0) {
            InstallPackedEntityPoolFix(poolFixStatus, sizeof(poolFixStatus));
        } else {
            std::snprintf(poolFixStatus, sizeof(poolFixStatus), "Off");
        }

        char rateFixStatus[128];
        if (m_fixMaxUpdateRateClamp != 0) {
            InstallMaxUpdateRateClampFix(rateFixStatus, sizeof(rateFixStatus));
        } else {
            std::snprintf(rateFixStatus, sizeof(rateFixStatus), "Off");
        }

        char msg[1408];
        if (stSet >= 0) {
            std::snprintf(
                msg, sizeof(msg),
                "[srcds_timer_unlock] Loaded OK (%s) | PID=%lu | Desired=%.4fms | Actual=%.4fms (Range %.4f..%.4fms) | IgnoreTimerThrottle=%s | ExecSpeedThrottle=%s | HighPrio=%d | HighResSleep1=%s(%ldus,mods=%d) | MaxDirectPacket=%s | DisableSplitQueue=%s | FixEntityListeners=%s | FixPackedEntityPool=%s | FixMaxUpdateRate=%s\n",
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
                netPatchStatus,
                splitQueueStatus,
                entFixStatus,
                poolFixStatus,
                rateFixStatus);
        } else {
            std::snprintf(
                msg, sizeof(msg),
                "[srcds_timer_unlock] Loaded with warning (%s): NtSetTimerResolution failed (status=0x%08lX) | HighResSleep1=%s(%ldus,mods=%d) | MaxDirectPacket=%s | DisableSplitQueue=%s | FixEntityListeners=%s | FixPackedEntityPool=%s | FixMaxUpdateRate=%s\n",
                ifaceTag ? ifaceTag : "VSP",
                static_cast<unsigned long>(stSet),
                m_highResSleep1 ? "On" : "Off",
                g_sleep1TargetUs,
                m_hookedModules,
                netPatchStatus,
                splitQueueStatus,
                entFixStatus,
                poolFixStatus,
                rateFixStatus);
        }

        LogMessage(msg, true);
        return true;
    }

    void Unload() {
        RemoveMaxUpdateRateClampFix();
        RemovePackedEntityPoolFix();
        RemoveNetDirectPatch();
        RemoveDisableSplitQueuePatch();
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
        return "SRCDS Per-Process Timer Unlock v1.7 (Zero-Driver, VSP002/003)";
    }

    void LogExternal(const char* text) {
        LogMessage(text, false);
    }

    void OnMapHook(const char* phase) {
        ReassertTimer(true);
        if (m_fixEntityListeners != 0 && !g_entListenersMigrated) {
            char status[160];
            if (FixAsrdEntityListeners(status, sizeof(status))) {
                char msg[256];
                std::snprintf(msg, sizeof(msg),
                    "[srcds_timer_unlock] %s FixEntityListeners=%s\n",
                    phase ? phase : "Map", status);
                LogMessage(msg, false);
            }
        }
        if (m_fixMaxUpdateRateClamp != 0 && !g_maxUpdateRatePatched && GetModuleHandleA("consistency.dll") != nullptr) {
            char status[128];
            if (InstallMaxUpdateRateClampFix(status, sizeof(status))) {
                char msg[256];
                std::snprintf(msg, sizeof(msg),
                    "[srcds_timer_unlock] %s FixMaxUpdateRate=%s\n",
                    phase ? phase : "Map", status);
                LogMessage(msg, false);
            }
        }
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
        m_disableSplitQueue = GetPrivateProfileIntA("TimerUnlock", "DisableSplitQueue", 0, m_iniPath);
        m_adaptiveSplitFallback = GetPrivateProfileIntA("TimerUnlock", "AdaptiveSplitFallback", 0, m_iniPath);
        m_adaptiveFallbackMarginTicks = static_cast<int>(GetPrivateProfileIntA("TimerUnlock", "AdaptiveFallbackMarginTicks", 6, m_iniPath));
        m_logLargePacketMinBytes = static_cast<int>(GetPrivateProfileIntA("TimerUnlock", "LogLargePacketMinBytes", 0, m_iniPath));
        m_fixEntityListeners = GetPrivateProfileIntA("TimerUnlock", "FixSdkHooksEntityListeners", 0, m_iniPath);
        m_fixPackedEntityPool = GetPrivateProfileIntA("TimerUnlock", "FixPackedEntityPoolClear", 0, m_iniPath);
        m_fixMaxUpdateRateClamp = GetPrivateProfileIntA("TimerUnlock", "FixMaxUpdateRateClamp", 0, m_iniPath);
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
    int m_disableSplitQueue;
    int m_adaptiveSplitFallback;
    int m_adaptiveFallbackMarginTicks;
    int m_logLargePacketMinBytes;
    int m_fixEntityListeners;
    int m_fixPackedEntityPool;
    int m_fixMaxUpdateRateClamp;
    int m_logToConsole;
    int m_logToFile;
    volatile LONG m_active;
    volatile LONG m_loaded;
    char m_dirPath[MAX_PATH];
    char m_iniPath[MAX_PATH];
    char m_logPath[MAX_PATH];
};

static CTimerUnlockCore g_Core;

static void LogPoolOverflowPrevented(size_t totalSlots, int liveBlocks, int peakAlloc) {
    char msg[256];
    std::snprintf(msg, sizeof(msg),
        "[srcds_timer_unlock] FixPackedEntityPool prevented CUtlRBTree overflow! (slots=%lu, live=%d, peak=%d, prevented=%ld)\n",
        static_cast<unsigned long>(totalSlots),
        liveBlocks,
        peakAlloc,
        g_poolClearPrevented);
    g_Core.LogExternal(msg);
}

static void LogAdaptiveFallbackEvent(int wireLen, int chunks, int unacked, int threshold, int outSeq, int outSeqAck, int latMs, LONG total) {
    char msg[256];
    std::snprintf(msg, sizeof(msg),
        "[srcds_timer_unlock] AdaptiveSplitFallback: wire=%dB chunks=%d unacked=%d/%d (out=%d ack=%d lat=%dms) total=%ld -> NET_SendLong\n",
        wireLen, chunks, unacked, threshold, outSeq, outSeqAck, latMs, total);
    g_Core.LogExternal(msg);
}

static void LogLargePacketEvent(int wireLen, int outSeq, int outSeqAck, int unacked, int latMs, bool isPeak) {
    char msg[256];
    std::snprintf(msg, sizeof(msg),
        "[srcds_timer_unlock] LargeWirePacket%s: wire=%dB unacked=%d (out=%d ack=%d lat=%dms)\n",
        isPeak ? "(PEAK)" : "", wireLen, unacked, outSeq, outSeqAck, latMs);
    g_Core.LogExternal(msg);
}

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
    void LevelInit(char const*) override { g_Core.OnMapHook("LevelInit"); }
    void ServerActivate(edict_t*, int, int) override { g_Core.OnMapHook("ServerActivate"); }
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
    void LevelInit(char const*) override { g_Core.OnMapHook("LevelInit"); }
    void ServerActivate(edict_t*, int, int) override { g_Core.OnMapHook("ServerActivate"); }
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
            RemoveMaxUpdateRateClampFix();
            RemovePackedEntityPoolFix();
            RemoveNetDirectPatch();
            RemoveDisableSplitQueuePatch();
            RemoveSleepHooks();
            g_Core.ReleaseTimer("DLL_PROCESS_DETACH");
            if (g_fallbackLockInit) {
                DeleteCriticalSection(&g_fallbackLock);
                g_fallbackLockInit = false;
            }
        }
        if (g_tlsTimerSlot != TLS_OUT_OF_INDEXES) {
            TlsFree(g_tlsTimerSlot);
            g_tlsTimerSlot = TLS_OUT_OF_INDEXES;
        }
    }
    return TRUE;
}
