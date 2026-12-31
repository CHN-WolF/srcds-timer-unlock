[中文](README.md) | **English** · [User Guide](USER_GUIDE.md)

# Windows SRCDS Timer Unlock & ASRD Packet Optimization Plugin (`srcds-timer-unlock`)

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows)
![Language](https://img.shields.io/badge/Language-C%2B%2B%20(x86)-00599C?style=flat-square&logo=cplusplus)
![Engine](https://img.shields.io/badge/Source%20Engine-VSP002%20%2F%20VSP003-E34F26?style=flat-square)
![Driver](https://img.shields.io/badge/Kernel%20Driver-None-2E8B57?style=flat-square)

A zero-driver, zero-OS-modification native Valve Server Plugin (`v1.8`) for **32-bit Windows Source Engine SRCDS**, built to solve these common pain points:

- **Source server SV cap**: Windows 10 / 11 timer limits cap `srcds.exe` at `64 / 512 / 667 SV` and background power throttling drops minimized consoles back to `64`, while many admins prefer not to edit BCD, disable Windows 11 Memory Integrity, or install legacy kernel drivers.
- **ASRD 100-tick horde networking bottlenecks & rate truncation**: In **Alien Swarm: Reactive Drop (ASRD)**, packets over `2400 B` trigger split queueing, 100-tick chunk collisions, and the client 1-chunk-per-frame receive bug (ping spikes and packet loss), while a few external NATs drop oversized direct UDP packets; meanwhile, stock `consistency.dll` forces `sv_maxupdaterate 100` down to `99.900002` (truncated to integer `99/s`, dropping 1 snapshot every second).
- **Frequent ASRD server crashes & VScript freezes**: Placing a Laser Mine or spawning the 9th entity listener with SourceMod `sdkhooks` triggers a cross-heap `0xC0000005` crash; exceeding `65,534` peak snapshot allocations during 100-tick multi-player hordes crashes mapchanges with `CUtlRBTree overflow!`; and running workshop RNG challenges on zero-`info_node` parkour/race maps or small maps can trap VScript in an infinite loop, freezing `srcds.exe` indefinitely without generating a crash dump.

Drop a game preset into your server's `addons/` folder to apply fixes strictly in `srcds.exe` memory (no game disk or client changes; 100% VAC-safe), and pair with [配置srcds免电源节流.bat](../配置srcds免电源节流.bat) to prevent background throttling.

---

## Key Features

### Per-Process Timer Unlock: Zero-Driver Multi-Game Support
- **Process-Scoped & Self-Cleaning**: Requests `0.5 ms` timer resolution strictly inside `srcds.exe` with periodic re-assertion—zero kernel drivers, BCD edits, or global registry changes; Windows restores normal power saving when the server closes.
- **Breaks the `Sleep(1)` Alignment Cap**: Replaces coarse `Sleep(1)` calls in core SRCDS modules with either a high-resolution waitable timer (lower CPU) or thread yield (`Sleep1TargetUs=0`, sustaining **900–1000 SV**).
- **Single Binary for Multiple Games**: One statically linked DLL exports both `VSP002` (L4D1 / L4D2 / OrangeBox / Source 2013) and `VSP003` (ASRD / Portal 2 / CS:GO), working standalone or alongside Metamod/SourceMod.

### ASRD 100-Tick Networking: Direct Large Packets, Full Update Rate & Adaptive Recovery
- **Direct Large-Packet Delivery (`MaxDirectPacketSize`)**: Raises the in-memory direct-send threshold for connected players up to `60 KB` (or a `1440 B` zero-IPv4-fragmentation MTU tier), bypassing `1200 B` splitting, `net_splitrate 2` queueing, and the client 1-chunk-per-frame bug while preserving standard `1200 B` A2S server queries.
- **Queue-Free Splitting (`DisableSplitQueue`)**: Removes deferred split-packet queueing so all `1200 B` chunks transmit immediately in strict FIFO order, preventing 100-tick split collisions.
- **Per-Player Adaptive Recovery (`AdaptiveSplitFallback`)**: Tracks each player's unacknowledged packet count in real time—healthy links stay on direct large packets while any external route dropping oversized datagrams triggers a single queue-free `1200 B` recovery burst for that player alone.
- **`sv_maxupdaterate 100` Truncation Fix (`FixMaxUpdateRateClamp`)**: Stops stock `consistency.dll`'s global callback from multiplying `sv_maxupdaterate` by `0.999` (`100` → `99.900002`, truncated by the engine to integer `99/s` while also clamping `sv_minupdaterate`), restoring full **100 snapshots/s**.

### ASRD Crash Fixes & Self-Test / Build Kit
- **Three Dedicated ASRD Stability & Anti-Freeze Protections**: Ships `FixSdkHooksEntityListeners` (pre-allocates 512 slots in the engine's `tier0` memory pool across stock `server.dll`, proxied `_server_asrd.dll`, and custom-compiled `server.dll` builds to eliminate 9th-listener `0xC0000005` crashes), `FixPackedEntityPoolClear` (lifts the 16-bit red-black tree `65,534`-node cap to stop mapchange `CUtlRBTree overflow!`), and `VScriptTimeoutMs` (an in-memory VScript infinite-loop watchdog that aborts hung Squirrel scripts after `3000 ms`, logs the exact `.nut` file and line number, and cleanly unwinds the VM call stack so all parkour/race maps and RNG challenges can stay enabled without freezing `srcds.exe`), all safely disabled by default for L4D2 and other games.
- **Throttling Helper, Timer Verifier & Bandwidth Presets**: Includes [配置srcds免电源节流.bat](../配置srcds免电源节流.bat), the offline `程序\SleepTest.exe` timer accuracy tester, 9 ready-to-use `8M–20M` (`60/100 tick`, `8–16 players`) zero-loss vanilla-gameplay presets (`presets/reactivedrop/cfg/bandwidth_presets/`), and a `>=30M` high-bandwidth 100-tick reference config.
- **Full C++ Source & One-Click Build**: Zero external runtime dependencies, complete C++ source with one-click MSVC build script `src\build.bat`, and ready-to-drop prebuilt binaries in `presets/`.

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
   - **ASRD (60 / 100-tick horde)**: Merge `presets/reactivedrop/addons/` (pre-enabled with direct large-packet sending, queue-free splitting, adaptive recovery, full 100/s update rate fix, crash fixes, and the VScript infinite-loop watchdog) into `reactivedrop/addons/`; for `8M–20M` capped-bandwidth servers, `exec` the matching preset from `presets/reactivedrop/cfg/bandwidth_presets/` at the bottom of `server.cfg` (or use `presets/reactivedrop/cfg/asrd_100tick_horde_sample.cfg` for `>=30M` high-bandwidth servers).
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
├── presets/                                      # Ready-to-drop standard presets (v1.8 DLL)
│   ├── left4dead2/addons/                        # L4D2 preset (VSP002, ASRD-only fixes off)
│   │   ├── srcds_timer_unlock.vdf
│   │   └── srcds_timer_unlock/
│   │       ├── srcds_timer_unlock.dll
│   │       └── srcds_timer_unlock.ini
│   └── reactivedrop/                             # Standard ASRD preset (VSP003, networking & crash fixes on)
│       ├── addons/
│       │   ├── srcds_timer_unlock.vdf
│       │   └── srcds_timer_unlock/
│       │       ├── srcds_timer_unlock.dll
│       │       └── srcds_timer_unlock.ini
│       └── cfg/
│           ├── bandwidth_presets/                # 8M–20M (60/100 tick, 8–16p) bandwidth-matched presets
│           └── asrd_100tick_horde_sample.cfg     # >=30M high-bandwidth 100-tick horde reference CVars
├── 程序/
│   └── SleepTest.exe                             # Sleep(1) timer accuracy self-test (x86)
└── src/                                          # Full C++ sources & build script
    ├── srcds_timer_unlock.cpp                    # VSP002/003 plugin source (v1.8)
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
```
