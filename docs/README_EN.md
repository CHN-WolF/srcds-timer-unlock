[中文](README.md) | **English** · [User Guide](USER_GUIDE.md)

# Windows SRCDS Timer Unlock & ASRD Direct-UDP Patch (`srcds-timer-unlock`)

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows)
![Language](https://img.shields.io/badge/Language-C%2B%2B%20(x86)-00599C?style=flat-square&logo=cplusplus)
![Engine](https://img.shields.io/badge/Source%20Engine-VSP002%20%2F%20VSP003-E34F26?style=flat-square)
![Driver](https://img.shields.io/badge/Kernel%20Driver-None-2E8B57?style=flat-square)

A zero-driver, zero-BCD, zero-registry native Valve Server Plugin (`v1.5`, 32-bit Windows) for Source Engine SRCDS. It unlocks Windows 10/11 server FPS (`SV`) stuck at `64 / 512 / 667` strictly inside `srcds.exe`, and includes optional in-memory fixes for **Alien Swarm: Reactive Drop (ASRD)**: 100-tick unsplit direct-UDP transmission, a SourceMod `sdkhooks` cross-heap crash fix, and a mapchange `CUtlRBTree overflow!` crash fix. Pair with [`配置srcds免电源节流.bat`](../配置srcds免电源节流.bat) to stop Windows from throttling minimized server consoles.

---

## Key Features

- **Per-Process Only & Auto-Cleanup**: Requests `0.5 ms` timer resolution and disables process power throttling inside `srcds.exe` only—no kernel drivers, no HPET disabling; the OS returns to power-saving defaults when the server exits.
- **Breaks the `Sleep(1)` Quantization Ceiling**: Optionally hooks `Sleep(1)` in `engine.dll` / `dedicated.dll` / `tier0.dll` via `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` (or `SwitchToThread()`) to reach **900–1000 SV**.
- **Dual VSP Interface Compatibility**: One binary exports both `ISERVERPLUGINCALLBACKS002` (L4D1 / L4D2 / OrangeBox / Source 2013) and `ISERVERPLUGINCALLBACKS003` (ASRD / Portal 2 / CS:GO); works standalone or alongside Metamod/SourceMod.
- **Optional ASRD Unsplit Direct-UDP Patch (`MaxDirectPacketSize`, off by default)**: Signature-scanned in-memory override of `NET_SendPacket` that **applies strictly to connected player channels (`INetChannel* != NULL`) while keeping connectionless `A2S_INFO` / `A2S_RULES` / Steam Master queries at stock `1200 B` `-2` splitting** (never modifies `engine.dll` on disk, zero client edits, VAC-safe, restored on unload), eliminating both server split-packet queue `choke` and the stock client 1-chunk-per-render-frame bug.
- **Optional ASRD `sdkhooks` Cross-Heap Crash Fix (`FixSdkHooksEntityListeners`, off by default)**: Automatically detects stock `server.dll` or proxied `_server_asrd.dll` (e.g. Sim100) and pre-allocates/migrates `gEntList.m_entityListeners` into `tier0.dll`'s Small Block Heap (512 slots), eliminating the `0xC0000005` `tier0!Realloc` crash triggered by `sdkhooks.ext.2.swarm.dll` on the 9th `IEntityListener` (e.g. placing Laser Mines).
- **Optional ASRD Mapchange `CUtlRBTree overflow!` Fix (`FixPackedEntityPoolClear`, off by default)**: Hooks the sole call to `CClassMemoryPool<PackedEntity>::Clear()` inside `CFrameSnapshotManager::LevelChanged()` in `engine.dll`, bypassing the 16-bit `CUtlRBTree` (`65,534` cap) with an O(blobs) direct clear when `m_BlocksAllocated == 0` and a 32-bit sorted-array sweep otherwise (restored cleanly on unload).
- **Zero External Runtime Dependencies**: Statically linked against `KERNEL32` / `ADVAPI32` only; ships with full C++ sources and the `SleepTest.exe` timer accuracy utility.

---

## Requirements

| Item | Requirement |
|---|---|
| OS | Windows 10 (2004+) / Windows 11 |
| Server | 32-bit Source Engine SRCDS (vanilla or Metamod / SourceMod) |
| Admin Privileges | **Not required** to load the plugin; only needed for `配置srcds免电源节流.bat` |
| Client Changes | **None** (100% VAC-safe) |
| Rebuilding (Optional) | Visual Studio 2019/2022 with Desktop development with C++ (x86) |

---

## Quick Start

1. **Copy a preset into your server**:
   - **L4D2**: Merge `presets/left4dead2/addons/` into your server's `left4dead2/addons/`.
   - **ASRD (100-tick horde)**: Merge `presets/reactivedrop/addons/` into your server's `reactivedrop/addons/` and apply the reference CVars from `presets/reactivedrop/cfg/asrd_100tick_horde_sample.cfg` to your `server.cfg`.
2. **(Recommended) Disable background throttling**: Run [`配置srcds免电源节流.bat`](../配置srcds免电源节流.bat) as Administrator, choose `1`, and drop in `srcds.exe` or your server root directory.
3. **Start & verify**: Launch `srcds.exe` and run `plugin_print` in console (or check `addons/srcds_timer_unlock/srcds_timer_unlock.log`) for `Loaded OK`.

For full configuration tables, ASRD split-packet root-cause analysis & benchmarks, the `mat_queue_mode 2` + `net_graph` client crash workaround, and troubleshooting, see the **[User Guide](USER_GUIDE.md)**.

---

## Directory Layout

```text
srcds-timer-unlock/
├── 配置srcds免电源节流.bat                        # Windows native powercfg throttling exemption helper
├── docs/                                         # Bilingual documentation (README & User Guide)
├── presets/                                      # Ready-to-drop game presets
│   ├── left4dead2/addons/                        # L4D2 preset (VSP002, MaxDirectPacketSize=0)
│   │   ├── srcds_timer_unlock.vdf
│   │   └── srcds_timer_unlock/
│   │       ├── srcds_timer_unlock.dll
│   │       └── srcds_timer_unlock.ini
│   └── reactivedrop/                             # ASRD preset (VSP003, MaxDirectPacketSize=60000)
│       ├── addons/
│       │   ├── srcds_timer_unlock.vdf
│       │   └── srcds_timer_unlock/
│       │       ├── srcds_timer_unlock.dll
│       │       └── srcds_timer_unlock.ini
│       └── cfg/
│           └── asrd_100tick_horde_sample.cfg     # Reference 100-tick bandwidth & horde AI CVars
├── 程序/
│   └── SleepTest.exe                             # Sleep(1) timer accuracy self-test (x86)
└── src/                                          # Full C++ sources & build script
    ├── srcds_timer_unlock.cpp                    # VSP002/003 plugin source (v1.5)
    ├── SleepTest.cpp                             # Self-test utility source
    └── build.bat                                 # One-click MSVC x86 build script
```

---

## CLI & Build Usage

```bat
:: Test baseline Sleep(1) precision and 0.5 ms boost without starting a server
程序\SleepTest.exe --no-pause

:: Rebuild plugin DLL and SleepTest.exe with MSVC x86 (outputs directly to presets\ and 程序\)
src\build.bat
```
