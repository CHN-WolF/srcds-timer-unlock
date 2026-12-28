[中文](README.md) | **English** · [User Guide](USER_GUIDE.md)

# Windows SRCDS Timer Unlock & ASRD Packet Optimization Plugin (`srcds-timer-unlock`)

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows)
![Language](https://img.shields.io/badge/Language-C%2B%2B%20(x86)-00599C?style=flat-square&logo=cplusplus)
![Engine](https://img.shields.io/badge/Source%20Engine-VSP002%20%2F%20VSP003-E34F26?style=flat-square)
![Driver](https://img.shields.io/badge/Kernel%20Driver-None-2E8B57?style=flat-square)

A zero-driver, zero-OS-modification native Valve Server Plugin (`v1.6`) for **32-bit Windows Source Engine SRCDS** (runs strictly in server memory without touching game disk files or clients; 100% VAC-safe). Drop a game preset into your server's `addons/` folder to unlock server FPS (`SV`) and stabilize 100-tick **Alien Swarm: Reactive Drop (ASRD)** horde play, paired with [配置srcds免电源节流.bat](../配置srcds免电源节流.bat) to prevent background throttling.

---

## Problems Solved

| Audience/Scenario | Common Pain Point | How This Tool Solves It |
| :--- | :--- | :--- |
| **Win10 / Win11 Source Admins** | Windows timer limits cap `srcds.exe` at `64 / 512 / 667 SV`, yet editing BCD, disabling HVCI, or installing legacy kernel drivers is undesirable | **In-Process Zero-Driver Unlock**: Requests `0.5 ms` timer resolution strictly inside `srcds.exe` and replaces core `Sleep(1)` waits to sustain **900–1000 SV**, reverting cleanly on exit |
| **Win11 Background Hosting** | Minimizing or backgrounding the `srcds.exe` console causes Windows power throttling to revoke high-resolution timing and drop `SV` to `64` | **Process Exemption + Helper Script**: Disables per-process timer throttling inside the plugin and ships [配置srcds免电源节流.bat](../配置srcds免电源节流.bat) to exempt `srcds.exe` via `powercfg` |
| **ASRD 100-Tick Horde Admins** | Packets above `2400 B` trigger split queueing, 100-tick chunk collisions, and the client 1-chunk-per-frame bug (ping spikes & loss), while some external NATs drop oversized direct UDP | **Direct Large Packets + v1.6 Adaptive Fallback**: Raises connected-player direct sends up to `60 KB` (keeping A2S at `1200 B`), removes split queueing, and auto-switches only affected external players to a queue-free `1200 B` recovery burst |
| **ASRD + SourceMod Admins** | Placing a Laser Mine or spawning the 9th entity listener with `sdkhooks` loaded triggers a cross-heap `0xC0000005` server crash | **`sdkhooks` Cross-Heap Fix**: Pre-allocates 512 slots for the entity listener list inside the engine's `tier0` allocator, supporting both stock `server.dll` and proxied `_server_asrd.dll` |
| **ASRD 100-Tick Multi-Player Admins** | Exceeding `65,534` peak snapshot allocations during heavy hordes crashes the server on mapchange with `CUtlRBTree overflow!` | **Mapchange Pool Overflow Fix**: Replaces the snapshot memory pool cleanup path on mapchange to lift the 16-bit red-black tree `65,534`-node cap |

---

## Key Features

### Per-Process Timer Unlock: Zero-Driver Multi-Game Support
- **Process-Scoped & Self-Cleaning**: Requests `0.5 ms` timer resolution strictly inside `srcds.exe` with periodic re-assertion—zero kernel drivers, BCD edits, or global registry changes; Windows restores normal power saving when the server closes.
- **Breaks the `Sleep(1)` Alignment Cap**: Replaces coarse `Sleep(1)` calls in core SRCDS modules with either a high-resolution waitable timer (lower CPU) or thread yield (`Sleep1TargetUs=0`, sustaining **900–1000 SV**).
- **Single Binary for Multiple Games**: One statically linked DLL exports both `VSP002` (L4D1 / L4D2 / OrangeBox / Source 2013) and `VSP003` (ASRD / Portal 2 / CS:GO), working standalone or alongside Metamod/SourceMod.

### ASRD 100-Tick Networking: Direct Large Packets & Adaptive Recovery (v1.6)
- **Direct Large-Packet Delivery (`MaxDirectPacketSize`)**: Raises the in-memory direct-send threshold for connected players up to `60 KB` (or a `1440 B` zero-IPv4-fragmentation MTU tier), bypassing `1200 B` splitting, `net_splitrate 2` queueing, and the client 1-chunk-per-frame bug while preserving standard `1200 B` A2S server queries.
- **Queue-Free Splitting (`DisableSplitQueue`)**: Removes deferred split-packet queueing so all `1200 B` chunks transmit immediately in strict FIFO order, preventing 100-tick split collisions.
- **Per-Player Adaptive Recovery (`AdaptiveSplitFallback`)**: Tracks each player's unacknowledged packet count in real time—healthy links stay on direct large packets while any external route dropping oversized datagrams triggers a single queue-free `1200 B` recovery burst for that player alone.

### ASRD Crash Fixes & Self-Test / Build Kit
- **Two Dedicated ASRD Stability Fixes**: Ships `FixSdkHooksEntityListeners` (eliminating `0xC0000005` cross-heap crashes on the 9th entity listener such as Laser Mines) and `FixPackedEntityPoolClear` (preventing mapchange `CUtlRBTree overflow!` crashes), both safely disabled by default for L4D2 and other games.
- **Throttling Helper & Timer Verifier**: Includes [配置srcds免电源节流.bat](../配置srcds免电源节流.bat), the offline `程序\SleepTest.exe` timer accuracy tester, and a reference 100-tick ASRD bandwidth & AI config.
- **Full C++ Source & Standalone Test Pack**: Zero external runtime dependencies, complete C++ source with one-click MSVC build script `src\build.bat`, plus a standalone `v1.6/` test bundle with all v1.6 ASRD features pre-enabled.

---

## Requirements

| Component | Requirement |
| :--- | :--- |
| OS | Windows 10 (2004+) / Windows 11 |
| Server | 32-bit Source Engine SRCDS (vanilla or Metamod / SourceMod) |
| Admin Privileges | **Not required** to load the plugin; only needed for `配置srcds免电源节流.bat` |
| Client Changes | **None** (100% VAC-safe) |
| Rebuilding (Optional) | Visual Studio 2019/2022 with Desktop development with C++ (x86) |

---

## Quick Start

1. **Copy a preset into your server**:
   - **L4D2**: Merge `presets/left4dead2/addons/` into your server's `left4dead2/addons/`.
   - **ASRD (100-tick horde)**: Merge `v1.6/presets/reactivedrop/addons/` (pre-enabled with v1.6 queue-free splitting and adaptive recovery) or `presets/reactivedrop/addons/` into `reactivedrop/addons/`, and apply reference CVars from `presets/reactivedrop/cfg/asrd_100tick_horde_sample.cfg` to your `server.cfg`.
2. **(Recommended) Exempt from background throttling**: Run [配置srcds免电源节流.bat](../配置srcds免电源节流.bat) as Administrator, choose `1`, and drop in `srcds.exe` or your server root folder.
3. **Start & verify**: Launch `srcds.exe` and run `plugin_print` in console (or inspect `addons/srcds_timer_unlock/srcds_timer_unlock.log`) to confirm `Loaded OK`.

> For complete INI configuration tables, ASRD networking principles & benchmarks, crash-fix internals, the client multithreaded rendering crash workaround, and troubleshooting, see the **[User Guide](USER_GUIDE.md)**.

---

## Directory Layout

```text
srcds-timer-unlock/
├── docs/                                         # Bilingual documentation (README & User Guide)
│   ├── README.md                                 # Chinese overview (auto-rendered on GitHub home)
│   ├── README_EN.md                              # English README
│   ├── 使用教程.md                                # Detailed User Guide & Troubleshooting (ZH)
│   └── USER_GUIDE.md                             # Detailed User Guide & Troubleshooting (EN)
├── 配置srcds免电源节流.bat                        # Windows native powercfg throttling exemption helper
├── presets/                                      # Ready-to-drop standard presets (v1.6 DLL)
│   ├── left4dead2/addons/                        # L4D2 preset (VSP002, ASRD-only fixes off)
│   │   ├── srcds_timer_unlock.vdf
│   │   └── srcds_timer_unlock/
│   │       ├── srcds_timer_unlock.dll
│   │       └── srcds_timer_unlock.ini
│   └── reactivedrop/                             # Standard ASRD preset (VSP003, direct-UDP & crash fixes)
│       ├── addons/
│       │   ├── srcds_timer_unlock.vdf
│       │   └── srcds_timer_unlock/
│       │       ├── srcds_timer_unlock.dll
│       │       └── srcds_timer_unlock.ini
│       └── cfg/
│           └── asrd_100tick_horde_sample.cfg     # Reference 100-tick bandwidth & horde AI CVars
├── v1.6/                                         # Standalone v1.6 test bundle (ASRD preset enables v1.6 adaptive opts)
│   ├── presets/                                  # Standalone left4dead2 / reactivedrop preset copies
│   ├── src/                                      # Standalone source & build.bat (outputs to v1.6/presets/ only)
│   └── v1.6_测试说明.md                           # Standalone v1.6 testing notes (ZH)
├── 程序/
│   └── SleepTest.exe                             # Sleep(1) timer accuracy self-test (x86)
└── src/                                          # Full C++ sources & build script
    ├── srcds_timer_unlock.cpp                    # VSP002/003 plugin source (v1.6)
    ├── SleepTest.cpp                             # Self-test utility source
    └── build.bat                                 # One-click MSVC x86 build script
```

---

## CLI & Shortcut Usage

```bat
:: Test baseline Sleep(1) precision and 0.5 ms boost without starting a server
程序\SleepTest.exe --no-pause

:: Rebuild plugin DLL and SleepTest.exe with MSVC x86 (outputs directly to presets\ and 程序\)
src\build.bat

:: Rebuild standalone v1.6 test bundle only (outputs to v1.6\presets\ without touching root presets\)
v1.6\src\build.bat
```
