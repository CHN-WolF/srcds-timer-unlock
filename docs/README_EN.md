[中文](README.md) | **English** · [User Guide](USER_GUIDE.md)

# Windows SRCDS Timer Unlock & ASRD Packet Optimization Plugin (`srcds-timer-unlock`)

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows)
![Language](https://img.shields.io/badge/Language-C%2B%2B%20(x86)-00599C?style=flat-square&logo=cplusplus)
![Engine](https://img.shields.io/badge/Source%20Engine-VSP002%20%2F%20VSP003-E34F26?style=flat-square)
![Driver](https://img.shields.io/badge/Kernel%20Driver-None-2E8B57?style=flat-square)

A zero-driver, zero-registry native Valve Server Plugin (`v1.6`, 32-bit Windows) for Source Engine SRCDS. It runs purely in `srcds.exe` memory without modifying game files on disk or requiring any client-side changes (100% VAC-safe). It unlocks Windows 10/11 server FPS (`SV`) capped at `64 / 512 / 667`, and includes built-in fixes for **Alien Swarm: Reactive Drop (ASRD)**: 100-tick direct large-packet delivery with adaptive split-packet recovery, a SourceMod `sdkhooks` cross-heap crash fix, and a mapchange `CUtlRBTree overflow!` crash fix. Pair with [`配置srcds免电源节流.bat`](../配置srcds免电源节流.bat) to prevent Windows from throttling minimized server consoles.

---

## Key Features

- **Per-Process Only & Automatic Cleanup**: Requests `0.5 ms` timer resolution and disables power throttling strictly inside `srcds.exe`—no kernel drivers or global OS tweaks; Windows returns to normal power-saving defaults when the server exits.
- **Breaks the `Sleep(1)` Precision Cap**: Replaces coarse `Sleep(1)` calls in core SRCDS modules with a high-resolution waitable timer or thread yield to sustain **900–1000 SV**.
- **Single Binary for Multiple Source Games**: Exports both `VSP002` (L4D1 / L4D2 / OrangeBox / Source 2013) and `VSP003` (ASRD / Portal 2 / CS:GO); works standalone or alongside Metamod/SourceMod.
- **ASRD 100-Tick Packet Optimization & Adaptive Recovery (off by default, recommended for ASRD)**:
  - **Direct Large-Packet Delivery**: Raises the in-memory direct-send limit for connected players up to `60 KB`, bypassing stock `1200 B` splitting, the `net_splitrate 2` queueing bottleneck (packets >`2400 B`), and the client 1-chunk-per-frame bug—while keeping connectionless server-browser queries (A2S) at standard `1200 B` splitting.
  - **Queue-Free Splitting + Adaptive Fallback (v1.6)**: Removes split-packet queue deferral so 100-tick chunks never overwrite each other, and monitors each player's unacknowledged packet count—if an external ISP/router drops an oversized direct packet, only that player automatically receives a queue-free `1200 B` recovery burst.
- **ASRD `sdkhooks` Cross-Heap Crash Fix (off by default, recommended for ASRD)**: Supports both stock `server.dll` and proxied `_server_asrd.dll`, pre-allocating 512 slots for the entity listener list inside the engine's own `tier0` allocator to stop `0xC0000005` crashes when the 9th listener (such as a Laser Mine) spawns.
- **ASRD Mapchange `CUtlRBTree overflow!` Fix (off by default, recommended for ASRD)**: Replaces the snapshot pool cleanup path on mapchange to lift the 16-bit RBTree `65,534`-node cap that crashes 100-tick multi-player horde servers.
- **Zero External Runtime Dependencies**: Statically compiled against native Windows libraries only; includes full C++ source code and the `SleepTest.exe` timer accuracy checker.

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

For full configuration tables, ASRD networking principles & benchmarks, the client multithreaded rendering crash workaround, and troubleshooting, see the **[User Guide](USER_GUIDE.md)**.

---

## Directory Layout

```text
srcds-timer-unlock/
├── 配置srcds免电源节流.bat                        # Windows native powercfg throttling exemption helper
├── docs/                                         # Bilingual documentation (README & User Guide)
├── presets/                                      # Ready-to-drop game presets
│   ├── left4dead2/addons/                        # L4D2 preset (VSP002, ASRD-only fixes off)
│   │   ├── srcds_timer_unlock.vdf
│   │   └── srcds_timer_unlock/
│   │       ├── srcds_timer_unlock.dll
│   │       └── srcds_timer_unlock.ini
│   └── reactivedrop/                             # ASRD preset (VSP003, direct-UDP & crash fixes)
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
    ├── srcds_timer_unlock.cpp                    # VSP002/003 plugin source (v1.6)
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
