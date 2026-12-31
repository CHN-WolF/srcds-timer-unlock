[中文](使用教程.md) | **English** · [← Back to README](README_EN.md)

# Windows SRCDS Timer Unlock & ASRD Packet Optimization Plugin · User Guide

This guide is written for **32-bit Source Engine SRCDS admins (L4D2, ASRD, and compatible games)**, covering preset installation, Windows power-throttling exemption, the complete `srcds_timer_unlock.ini` reference, ASRD 100-tick horde packet optimization & benchmarks, server/client crash fixes, and troubleshooting.

---

## 1. Installation & First-Time Setup

### 1. Choose Your Game Preset

- **Left 4 Dead 2 (`VSP002`)**:
  Merge `presets\left4dead2\addons\` into your server's `left4dead2\addons\` folder. Resulting files:
  ```text
  left4dead2\addons\srcds_timer_unlock.vdf
  left4dead2\addons\srcds_timer_unlock\srcds_timer_unlock.dll
  left4dead2\addons\srcds_timer_unlock\srcds_timer_unlock.ini
  ```
  > [!IMPORTANT]
  > L4D2 requires the relative path `"../left4dead2/addons/srcds_timer_unlock/srcds_timer_unlock"` in `.vdf`. Always use the `.vdf` from `presets\left4dead2\` rather than the ASRD preset.

- **Alien Swarm: Reactive Drop (`VSP003`)**:
  1. Merge `presets\reactivedrop\addons\` into `reactivedrop\addons\` (its `.vdf` uses `"addons/srcds_timer_unlock/srcds_timer_unlock"`, and `.ini` ships with timer unlock, direct large-packet sending, `DisableSplitQueue=1`, `AdaptiveSplitFallback=1`, `FixMaxUpdateRateClamp=1`, both crash fixes, and the `VScriptTimeoutMs=3000` infinite-loop watchdog pre-enabled).
  2. Configure `reactivedrop\cfg\server.cfg` according to your server's upload bandwidth (back up your original `server.cfg` first):
     - **`8M–20M` capped-bandwidth cloud servers**: Copy `presets\reactivedrop\cfg\bandwidth_presets\` to `reactivedrop\cfg\bandwidth_presets\` and add `exec bandwidth_presets/<preset>.cfg` at the **very bottom** of `server.cfg` using the table in Section 2.3 below.
     - **`>=30M` high-bandwidth servers**: Merge the parameters from `presets\reactivedrop\cfg\asrd_100tick_horde_sample.cfg` into `server.cfg`.

- **Other 32-bit Source Engine Servers (L4D1 / Portal 2 / CS:GO / TF2 / CS:S)**:
  Copy `srcds_timer_unlock.dll` and `srcds_timer_unlock.ini` (keeping all ASRD-only switches at `0`) into `<game>\addons\srcds_timer_unlock\` and create `<game>\addons\srcds_timer_unlock.vdf` using that game's standard VDF path convention.

### 2. Exempt `srcds.exe` from Windows Power Throttling (Recommended)

- **Pain Point**: When a `srcds.exe` console is minimized or in the background on Windows 10/11, OS power throttling can revoke its high-resolution timer request and drop `SV` back to `64`.
- **Steps**: Run [配置srcds免电源节流.bat](../配置srcds免电源节流.bat) as Administrator:
  - `1`: Drop in `srcds.exe` **or** the server root folder (the script auto-appends `\srcds.exe`) to run `powercfg /powerthrottling disable /path "..."`.
  - `2`: Restore the default power throttling policy for a path.
  - `3`: List all currently exempted paths.

---

## 2. Configuration Reference (`srcds_timer_unlock.ini`)

### 1. Complete Parameter Table

| Key | L4D2 Recommended | ASRD Recommended | Description |
| :--- | ---: | ---: | :--- |
| `TargetResolution100ns` | `5000` | `5000` | Timer resolution in 100 ns units (`5000` = 0.5 ms, `10000` = 1.0 ms, `0` = finest hardware resolution) |
| `HighResSleep1` | `1` | `1` | `1` = replace `Sleep(1)` in core SRCDS modules to break the ~667 FPS alignment cap; `0` = off |
| `Sleep1TargetUs` | `150` | `0` | Target wait in microseconds when `HighResSleep1=1`: `1`–`1000` uses a high-resolution waitable timer (lower CPU, may align near ~667 FPS under load); `0` uses thread yield (`SwitchToThread`) to sustain **900–1000 SV** (higher CPU usage) |
| `ReassertIntervalMs` | `5000` | `5000` | Interval (ms) to re-assert timer resolution in case another component resets it back to 1 ms (`0` = off) |
| `HighPriority` | `0` | `0` | `1` = raise `srcds.exe` to high process priority. **Keep `0` if you host and play on the same PC** so the server does not starve your game client |
| `MaxDirectPacketSize` | `0` | `60000` | **ASRD-only direct-send packet ceiling** (bytes, `1200`–`65000`, `0` = off). See the 3 modes below |
| `DisableSplitQueue` | `0` | `1` | **ASRD-only**: `1` = remove split-packet queue deferral so all `1200 B` chunks send immediately in FIFO order, preventing 100-tick split collisions |
| `AdaptiveSplitFallback` | `0` | `1` | **ASRD-only**: `1` = enable per-player adaptive split recovery (best paired with `MaxDirectPacketSize > 0` and `DisableSplitQueue=1`); uses direct large packets normally and switches only affected players to a queue-free `1200 B` recovery burst on drop |
| `AdaptiveFallbackMarginTicks` | `6` | `6` | **ASRD-only**: Extra unacknowledged packet margin before triggering adaptive fallback (`3`–`64`, default `6`). Lower = faster recovery; higher = fewer false triggers on jittery links |
| `LogLargePacketMinBytes` | `0` | `0` | **ASRD-only diagnostic**: Active only when `AdaptiveSplitFallback=1`. Set to a non-zero byte threshold (e.g. `1440` or `2000`) to log large outgoing packets and new peaks; `0` = off |
| `FixSdkHooksEntityListeners` | `0` | `1` | **ASRD-only `sdkhooks` cross-heap crash fix** (`1` = on, `0` = off): pre-allocates 512 slots for the entity listener list inside the engine's `tier0` memory pool; supports stock `server.dll`, proxied `_server_asrd.dll`, and custom-compiled `server.dll` |
| `FixPackedEntityPoolClear` | `0` | `1` | **ASRD-only mapchange `CUtlRBTree overflow!` fix** (`1` = on, `0` = off): replaces snapshot pool cleanup on mapchange, lifting the 16-bit RBTree `65,534`-node cap |
| `FixMaxUpdateRateClamp` | `0` | `1` | **ASRD-only `sv_maxupdaterate` truncation fix** (`1` = on, `0` = off): stops `consistency.dll` from multiplying `sv_maxupdaterate` by `0.999` (`100` → `99.900002`, truncated to integer `99` snapshots/s), restoring full `100` (or `60`) snapshots/s |
| `VScriptTimeoutMs` | `0` | `3000` | **ASRD-only VScript infinite-loop watchdog** (ms, valid range `100`–`60000`, `0` = off): aborts any top-level VScript execution exceeding this duration, logs the exact `.nut` file and line number, and cleanly unwinds the Squirrel VM call stack to prevent freezes on parkour/small maps with RNG challenges |
| `LogToConsole` | `1` | `1` | Print load/unload and diagnostic messages to the SRCDS console |
| `LogToFile` | `1` | `1` | Write logs to `srcds_timer_unlock.log` in the plugin folder |

### 2. `MaxDirectPacketSize` Modes (ASRD Only)

Edit `srcds_timer_unlock.ini` and restart the server to apply:

| Value | Mode | Behavior & Best Fit |
| ---: | :--- | :--- |
| `60000` | **Full Direct Large-Packet UDP (ASRD Recommended)** | Sends compressed snapshots up to `60 KB` as a single UDP packet, bypassing split queueing and the client 1-chunk-per-frame bug. Pair with `DisableSplitQueue=1` + `AdaptiveSplitFallback=1` for both peak smoothness and automatic external drop recovery |
| `1440` | **Zero-IPv4-Fragmentation Safe MTU** | Sends `1201–1440 B` packets directly (within PPPoE `1464 B` payload MTU) and splits larger packets into `1200 B` chunks. Best paired with `DisableSplitQueue=1` if external routes strictly block IPv4 fragments |
| `0` | **Disabled (Stock `1200 B`)** | Leaves packet sending untouched (default for L4D2 and all other games). If using `0` on ASRD, keep `net_splitpacket_maxrate <= 144000–180000` to avoid overflowing clients' receive buffers |

### 3. ASRD Bandwidth & Player-Slot Preset Matrix (`presets/reactivedrop/cfg/bandwidth_presets/`)

- **Pain Point & Root Cause**: Applying unlimited-bandwidth settings (`sv_maxrate 786432` and `net_maxcleartime 0.001`) on `8M–20M` cloud servers causes real packet loss (`loss > 0`): because `0.001 s` (`1 ms`) is shorter than a single tick (`10 ms` / `16.7 ms`), the engine clamps rate-limiting wait time to zero after every packet, completely disabling `sv_maxrate` pacing and bursting past cloud NIC token-bucket policers during hordes. Leaving `sv_minrate 0` also traps unconfigured stock clients at their default `10000–30000` rate.
- **How the Presets Work**: Each preset reserves ~`14%` wire/header burst headroom (~`107.5 KB/s` safe payload per `1 Mbps`), tunes `net_maxcleartime` (`0.03–0.065`) to `peak_packet / sv_maxrate` so `sv_maxrate` converts NIC packet drops into lossless server-side delta merging (`loss = 0`), sets `sv_minrate` to lift stock clients automatically, and leaves all VScript/alien AI timing CVars untouched (**100% vanilla gameplay**). Combinations where bandwidth cannot sustain horde snapshots are omitted:

| Tickrate | Upload BW | Safe Payload | 8–16 Player Viability & Recommendation | Preset File (`bandwidth_presets/`) | `sv_maxrate` | `net_maxcleartime` |
| :---: | :---: | :---: | :--- | :--- | :---: | :---: |
| **60 tick** | **8M** | `~860 KB/s` | **Up to 8 players only** (`9–16p` insufficient) | `asrd_60tick_8m_max8p.cfg` | `105000` | `0.065` |
| **60 tick** | **10M** | `~1075 KB/s` | **8–10 players** (`134000` if locked to 8p) | `asrd_60tick_10m_max10p.cfg` | `108000` | `0.065` |
| **60 tick** | **12M** | `~1290 KB/s` | **8–12 players** (`160000` if locked to 8p) | `asrd_60tick_12m_max12p.cfg` | `108000` | `0.065` |
| **60 tick** | **15M** | `~1610 KB/s` | **8–14 players** (use 20M for full 16p hordes) | `asrd_60tick_15m_max14p.cfg` | `115000` | `0.060` |
| **60 tick** | **20M** | `~2150 KB/s` | **Full 8–16 players** (recommended 16p config) | `asrd_60tick_20m_max16p.cfg` | `135000` | `0.050` |
| **100 tick** | **8M / 10M** | `860–1075 KB/s` | **Insufficient for 8–16p** → use `60 tick` above | *Omitted (causes heavy choke or loss)* | — | — |
| **100 tick** | **12M** | `~1290 KB/s` | **8 players max (entry-level minimum)** | `asrd_100tick_12m_max8p.cfg` | `160000` | `0.050` |
| **100 tick** | **15M** | `~1610 KB/s` | **8 players recommended** (up to 10p; see comments) | `asrd_100tick_15m_8p.cfg` | `200000` | `0.040` |
| **100 tick** | **20M** | `~2150 KB/s` | **8p zero-choke / up to 12p** (16p requires `>=30M`) | `asrd_100tick_20m_8p.cfg`<br>`asrd_100tick_20m_max12p.cfg` | `260000`<br>`175000` | `0.030`<br>`0.050` |

---

## 3. ASRD 100-Tick Horde Packet Optimization & Benchmarks

Loaded as a standard Valve Server Plugin (VSP), `srcds_timer_unlock` applies its adjustments strictly inside `srcds.exe` memory: **no disk files are modified, no kernel driver is installed, and no client-side modifications are needed** (100% VAC-safe). Everything reverts automatically on unload or exit.

### 1. Pain Point & Root Cause: Why Packets Over `2400 B` Spike Ping & Lag

- **Pain Point**: On 100-tick ASRD horde servers, even with network CVars maxed out, the moment the single-packet size shown first on the `in:` line of `net_graph 4` exceeds **`~2400` bytes**, players suffer sudden `choke` spikes, surging ping, packet loss, and sluggish input.
- **Root Cause**: Stock ASRD requires splitting any snapshot larger than `1200` bytes and locks `net_splitrate` to `2`—sending at most the first 2 chunks (`~2400` bytes) immediately. Once a snapshot needs 3+ chunks, three stock engine flaws collide:
  1. **Chunk 3+ Is Forced Into the Deferred Send Queue**: Extra chunks are delayed in the server's queued packet sender. At high `sv` (~990), any pending chunk in that queue repeatedly increments `choke` and stalls snapshot completion. (Also keep `net_maxcleartime` at `0.001`, not `0`, which skips the clear-time clamp.)
  2. **100-Tick Split-Packet Self-Destruction**: Clients keep only **one** split-packet reassembly slot per server. At 100 tick (10 ms per tick), tick `T+1`'s immediate chunks 0–1 arrive before tick `T`'s queued chunk 2, overwriting the incomplete packet and discarding both frames.
  3. **Client 1-Chunk-Per-Frame Receive Bug**: When receiving split chunks, the client exits its socket-read loop whenever a packet is not yet complete—draining at most 1 split chunk per render frame. If combat drops client FPS to `106–152`, split intake caps at `~145 chunks/s` (only `60 chunks/s` at 60 FPS). With Windows' default `64 KB` socket receive buffer (~54 chunks), even pure localhost overflows in under 2 seconds, breaking delta compression and ballooning packets to `7600–8500 B`.

### 2. How It Works: Fixing Both Local and External Links Without Client Edits

1. **Direct Large-Packet Delivery (`MaxDirectPacketSize=60000`)**:
   Stock clients already allocate a **`96 KB`** receive buffer for complete compressed UDP packets and process them directly—**never entering the split-packet code path**. By raising the in-memory direct-send threshold for connected players to `60 KB`, horde snapshots arrive as a single compressed packet, bypassing `1200 B` splitting, the `2400 B` queue bottleneck, and the client 1-chunk-per-frame bug—staying smooth with zero `choke` even at `5000 B+` packets. Connectionless server-browser queries (A2S / Steam Master) stay on standard `1200 B` splitting.
2. **Queue-Free Splitting + Adaptive External Drop Recovery (`DisableSplitQueue=1` + `AdaptiveSplitFallback=1`)**:
   A few restrictive ISPs, routers, or carrier NATs drop oversized IPv4-fragmented UDP packets (such as during mission completion or extreme horde spikes), causing ~`1.5 s` stalls. The plugin resolves this in two coordinated steps:
   - **Remove Split-Packet Queue Deferral**: All `1200 B` chunks fire back-to-back in strict FIFO order whenever splitting is used, eliminating 100-tick chunk collisions.
   - **Per-Player Adaptive Fallback**: Continuously tracks each player's unacknowledged packet count and average latency. **On healthy connections, everyone stays on full direct large packets; if one player's unacknowledged packets suddenly spike (indicating a dropped large packet), only that player receives a queue-free `1200 B` split burst** (with a brief per-client cooldown to protect reassembly), cutting `~1.5 s` stalls down to `~0.1 s`.

### 3. Benchmark Summary (100-Tick, 8 Marines, Heavy Workshop Horde)

| Test Round | Key Settings | Route | `sv` | Avg Rate | Peak Packet | `ping` | `loss` | `choke` | Result |
| :--- | :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: | :--- |
| Baseline v1 | `split_maxrate 144000` / `updaterate 100` | Public | `961–971` | `153–159 k/s` | `5274 B` | `30–35 ms` | `0` | `9 → 92` | Heavy choke |
| Control v5 | `split_maxrate 180000` / `updaterate 66` | Public | `950–990` | `75–138 k/s` | `3824 B` | `11–33 ms` | `0` | `8 → 82` | `64.3/66` arrived, inflated choke |
| Stress v6 | `split_maxrate 260000` / `updaterate 60` | Public | `943–990` | `97–112 k/s` | `7630 B` | `14 → 502 ms` | `0 → 20` | `0 → 68` | Loss spiral & ping explosion |
| Localhost v7 | Same as v6, direct localhost connect | **Localhost** | `934–990` | `97.77 k/s` | `8519 B` | `20 → 133 ms` | `0 → 16` | `2 → 41` | Confirmed client 1-chunk bug |
| **Optimized** | **`MaxDirectPacketSize=60000` + `100/s` + AI CVars** | **Local + Public** | **`943–990`** | **`187–222 k/s`** | **`5389 B`** | **`13–24 ms`** | **`0`** | **`0`** | **Smooth, zero loss/choke** |

> Paired with the 8 AI think CVars in `presets/reactivedrop/cfg/asrd_100tick_horde_sample.cfg`, an isolated 100-drone benchmark cut average server frame time by **20%** and peak frame time by **62%** (`2.120 ms → 0.805 ms`).

---

## 4. Verification, Crash Fixes & Troubleshooting

### 1. Verify Plugin & Patch Status

- Run `plugin_print` in the SRCDS console and confirm:
  `SRCDS Per-Process Timer Unlock v1.8 (Zero-Driver, VSP002/003)`
- Check `addons\srcds_timer_unlock\srcds_timer_unlock.log`:
  - L4D2: `Loaded OK (VSP002) | ... | HighResSleep1=On(150us,mods=3) | MaxDirectPacket=Off | DisableSplitQueue=Off | FixEntityListeners=Off | FixPackedEntityPool=Off | FixMaxUpdateRate=Off | VScriptWatchdog=Off`
  - ASRD: `Loaded OK (VSP003) | ... | HighResSleep1=On(0us,mods=3) | MaxDirectPacket=60000+Adaptive(margin=6,Patched@0x...) | DisableSplitQueue=On(Patched@0x...) | FixEntityListeners=OK(...) | FixPackedEntityPool=OK(...) | FixMaxUpdateRate=OK(...) | VScriptWatchdog=3000ms(OK@0x...)`
  - Whenever adaptive recovery triggers in-game, the log records `AdaptiveSplitFallback: wire=...B chunks=... unacked=.../... -> NET_SendLong`; whenever the VScript watchdog aborts a hung script, it records `VScriptWatchdog: Aborted script infinite loop after ... ms (limit=... ms) at <script>:<line>`.
- Run `程序\SleepTest.exe` offline: Phase 1 should report ~`15.6 ms` (Windows default) and Phase 2 should drop to ~`1.0 ms` under `0.5 ms` timer resolution.

### 2. ASRD Server Crash When Placing Laser Mines With SourceMod `sdkhooks`

- **Symptom**: On ASRD servers running SourceMod `sdkhooks`, placing a Laser Mine or spawning the 9th entity listener crashes the server immediately (`0xC0000005`).
- **Root Cause**: SourceMod's `sdkhooks.ext.2.swarm.dll` initializes the entity listener list with 8 slots from the default CRT heap instead of the engine's `tier0` allocator. When the 9th entity listener triggers growth, the server attempts to reallocate that foreign heap block through `tier0`, causing an immediate cross-heap crash.
- **How the Fix Works**: Enable `FixSdkHooksEntityListeners=1` in `srcds_timer_unlock.ini` (enabled by default in the ASRD preset). Whether `sdkhooks` loads before or after `srcds_timer_unlock`, the list is pre-allocated/migrated to **512 slots** inside the engine's `tier0` allocator.
- **Outcome**: All subsequent list growth stays inside the engine's own allocator, preventing cross-heap crashes across stock `server.dll`, proxied `_server_asrd.dll`, and custom-compiled `server.dll` builds.

### 3. ASRD Mapchange Crash on 100-Tick Horde Servers (`CUtlRBTree overflow!`)

- **Symptom**: After a heavy 100-tick multi-player horde round, changing maps crashes the server with `CUtlRBTree overflow!`.
- **Root Cause**: When clearing the `PackedEntity` snapshot memory pool on mapchange, the stock engine inserts every free block into a temporary 16-bit red-black tree (hard cap `65,534` nodes), even when zero active entities remain. Exceeding `65,534` peak allocations guarantees an overflow on the next mapchange (`sm-stringpool-fix` only covers the entity string pool and does not prevent this crash).
- **How the Fix Works**: Enable `FixPackedEntityPoolClear=1` in `srcds_timer_unlock.ini` (enabled by default in the ASRD preset). When zero active objects remain it clears the pool directly without building the tree; otherwise it uses a 32-bit sorted array with no `65,534` cap.
- **Outcome**: Logs `FixPackedEntityPool prevented CUtlRBTree overflow!` whenever an overflow is avoided and keeps mapchanges crash-free.

### 4. ASRD Client Crash During Extreme Hordes (`mat_queue_mode 2` + `net_graph >= 2`)

- **Symptom**: During extreme hordes, individual clients crash abruptly with `0xC0000005` even while process RAM usage is only `~1.4 GB`.
- **Root Cause**: Unrelated to server-side networking—two stock client rendering bugs combine:
  1. **Multithreaded `16 MB` per-frame vertex queue cap & missing null check**: With `mat_queue_mode 2`, all dynamic geometry submitted in a frame (aliens, fire/acid/muzzle particles, beams, decals, UI) accumulates inside a fixed **`16 MB`** queued vertex buffer that does not flush mid-frame. Exhausting `16 MB` returns a null pointer without a null check, crashing with `0xC0000005`. Single-threaded mode (`mat_queue_mode 0`) streams directly to the GPU ring buffer without the `16 MB` queue and handles allocation failures safely.
  2. **`net_graph >= 2` end-of-frame over-allocation**: With `net_graph 2–5` and `net_graphshowlatency 1`, drawing more than `5000` latency graph segments at the end of a frame redundantly requests the full vertex count on each batch (`~1 MB` extra), frequently tipping the `16 MB` vertex queue over the edge.
- **Workarounds (clients are VAC-protected—never patch client DLLs)**:
  - **Most reliable (100% immune)**: Set **`mat_queue_mode 0`** (single-threaded rendering) to bypass the `16 MB` queued vertex pool completely.
  - **If keeping `mat_queue_mode 2` for higher FPS**: Set **`net_graph 0` or `1`** (or `net_graphshowlatency 0`) to eliminate the end-of-frame over-allocation, and reduce particle/decal density (note that if raw 3D horde geometry alone exceeds `16 MB` in a single frame, `mat_queue_mode 2` can still crash in other effect draw calls).

### 5. Plugin Missing From `plugin_print`?

- **Root Cause**: Typically caused by placing `.vdf` inside the wrong folder depth or mixing L4D2 and ASRD `.vdf` path formats.
- **Solution**:
  1. Verify `.vdf` is placed directly inside `<game>\addons\` (not inside `addons\srcds_timer_unlock\`).
  2. Verify the `.vdf` path matches the game (`../left4dead2/addons/...` for L4D2; `addons/srcds_timer_unlock/...` for ASRD).
  3. Search console output for `Failed to load plugin`.

### 6. `SV` Still Stuck at `64` or `~667`?

- **Root Cause**: An explicit `fps_max` cap, Windows background power throttling, or waitable-timer tick alignment from a non-zero `Sleep1TargetUs`.
- **Solution**:
  - Make sure `fps_max` is not capped (`fps_max 0` or `999`; also set `rd_override_fps_max 999` on ASRD).
  - Drops to `64` when minimized: run [配置srcds免电源节流.bat](../配置srcds免电源节流.bat) as Administrator and choose `1`.
  - Plateaus around `~667` under load: set `Sleep1TargetUs=0` in `srcds_timer_unlock.ini`.

### 7. Isolated External Players Report Stalls or Loss During Hordes / Mission End?

- **Root Cause**: A small number of residential routers, ONTs, or carrier NATs drop IPv4-fragmented UDP packets exceeding standard MTU (~`1500 B`).
- **Solution**:
  - Confirm `DisableSplitQueue=1` and `AdaptiveSplitFallback=1` (default `AdaptiveFallbackMarginTicks=6`, pre-enabled in `presets\reactivedrop\addons\`) are active in `srcds_timer_unlock.ini`—this recovers dropped packets within ~`0.1 s`.
  - If you prefer zero IPv4 fragmentation server-wide, set `MaxDirectPacketSize=1440` with `DisableSplitQueue=1` and restart.

### 8. ASRD `sv_maxupdaterate 100` Turns Into `99.900002` (Client Intake Capped at `99/s`)?

- **Symptom**: After setting `sv_maxupdaterate 100` in `server.cfg`, console, or `sm_cvar`, querying the CVar always reports `"99.900002"`, `sv_minupdaterate 100` is simultaneously pushed down to `"99"`, and client `net_graph` `in` snapshot rate caps at `99/s`, skipping one snapshot every second.
- **Root Cause**: ASRD's built-in `bin\consistency.dll` module installs a global `ConVar` change callback that intercepts rate changes whenever server `-tickrate` is between `60` and `100`, overwriting `sv_maxupdaterate` with `tickrate * 0.999` (`99.900002` in single-precision float at 100 tick). Because the engine reads the truncated integer value (`99`) when assigning each client's snapshot rate, the send interval becomes `10.101 ms` instead of `10.000 ms` (`consistency.dll` is a required `server.dll` dependency, so deleting it prevents server startup).
- **How the Fix Works**: Enable `FixMaxUpdateRateClamp=1` in ASRD's `srcds_timer_unlock.ini` (enabled by default in the ASRD preset). The plugin adjusts `consistency.dll`'s ceiling multiplier in memory to the full `tickrate` without modifying disk files while keeping values above `tickrate` safely clamped.
- **Outcome**: `sv_maxupdaterate 100` and `sv_minupdaterate 100` remain exact integer `100`, allowing clients to receive the full `100/s` snapshot rate.

### 9. ASRD Server Freezes Indefinitely Without Crashing on Mission Start (VScript Infinite Loop)

- **Symptom**: Right after players finish briefing and start the mission, console output stops at `Updating save game summary ...` (never reaching `Selected spawn set:` or `==STARTMISSION==`), `srcds.exe` pegs one CPU core at 100%, and all connected players eventually time out—yet the server process never crashes or writes a `.dmp` file.
- **Root Cause**: Two defects combine:
  1. **Unbounded `while` loops in workshop challenge scripts**: Several workshop RNG challenge scripts pick random ground spawn points from map AI navigation nodes (`info_node`) without checking `InfoNodes.GetNumNodes() <= 0` or by incrementing their retry counter after `continue`. On zero-node parkour/race maps or compact maps smaller than the script's minimum spawn distance check, the loop condition can never succeed and spins forever.
  2. **Stock `vscript.dll`'s built-in timeout is cleared by nested script calls**: Although `vscript.dll` includes a `30 ms` script execution timeout, every nested `DoIncludeScript` call (or scripted entity spawn) unconditionally resets the VM's start timestamp to zero upon return instead of restoring the outer timestamp, completely disabling timeout protection for the remainder of the outer challenge script (`try/catch` blocks and tail-recursive loops also bypass the stock check).
- **How the Fix Works**: Set `VScriptTimeoutMs=3000` in ASRD's `srcds_timer_unlock.ini` (enabled by default in the ASRD preset, i.e., `3000 ms`). The plugin tracks a single high-resolution deadline across the entire top-level VScript call depth (shared across nested `DoIncludeScript` calls, checking elapsed time once every `4,096` bytecode instructions with negligible overhead). When total execution exceeds the limit, it logs the exact offending `.nut` script path, function name, and line number to both console and `srcds_timer_unlock.log`, raises a Squirrel runtime error, and cleanly unwinds every active call frame (penetrating nested `try/catch` blocks as well).
- **Outcome**: All parkour/race maps and RNG challenges can remain installed together—incompatible combinations abort the hung script within `3` seconds and proceed straight into the mission without disconnecting players, leaving the Squirrel VM clean for subsequent scripts.

### 10. Uninstall

1. Delete `<game>\addons\srcds_timer_unlock.vdf` and `<game>\addons\srcds_timer_unlock\`.
2. If you applied power-throttling exemption, run [配置srcds免电源节流.bat](../配置srcds免电源节流.bat) as Administrator and choose `2`.
