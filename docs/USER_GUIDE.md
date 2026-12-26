[中文](使用教程.md) | **English** · [← Back to README](README_EN.md)

# User Guide & Technical Deep-Dive

## 1. Installation & First-Time Setup

### 1.1 Choose Your Game Preset

- **Left 4 Dead 2 (`VSP002`)**:
  Merge `presets\left4dead2\addons\` into your server's `left4dead2\addons\` folder. Resulting files:
  ```text
  left4dead2\addons\srcds_timer_unlock.vdf
  left4dead2\addons\srcds_timer_unlock\srcds_timer_unlock.dll
  left4dead2\addons\srcds_timer_unlock\srcds_timer_unlock.ini
  ```
  > [!IMPORTANT]
  > L4D2 requires the `../left4dead2/addons/srcds_timer_unlock/srcds_timer_unlock` path in `.vdf`. Always use the `.vdf` from `presets\left4dead2\` rather than the ASRD preset.

- **Alien Swarm: Reactive Drop (`VSP003`)**:
  1. Merge `presets\reactivedrop\addons\` into `reactivedrop\addons\` (its `.vdf` uses `"addons/srcds_timer_unlock/srcds_timer_unlock"`, and `.ini` ships with `Sleep1TargetUs=0`, `MaxDirectPacketSize=60000`, `FixSdkHooksEntityListeners=1`, and `FixPackedEntityPoolClear=1`).
  2. Merge the network and AI CVars from `presets\reactivedrop\cfg\asrd_100tick_horde_sample.cfg` into `reactivedrop\cfg\server.cfg` (back up your original `server.cfg` first).

- **Other 32-bit Source Engine Servers (L4D1 / Portal 2 / CS:GO / TF2 / CS:S)**:
  Copy `srcds_timer_unlock.dll` and `srcds_timer_unlock.ini` (keeping `MaxDirectPacketSize=0`) into `<game>\addons\srcds_timer_unlock\` and create `<game>\addons\srcds_timer_unlock.vdf` using that game's standard VDF path convention.

### 1.2 Exempt `srcds.exe` from Windows Power Throttling (Recommended)

When a `srcds.exe` console is minimized or in the background, Windows 10/11 may throttle the process and revoke its high-resolution timer request.

Run `配置srcds免电源节流.bat` as Administrator:
- `1`: Drop in `srcds.exe` **or** the server root folder (the script auto-appends `\srcds.exe`) to run `powercfg /powerthrottling disable /path "..."`.
- `2`: Restore the default power throttling policy for a path.
- `3`: List all currently exempted paths.

---

## 2. Configuration Reference (`srcds_timer_unlock.ini`)

| Key | L4D2 Preset | ASRD Preset | Description |
|---|---:|---:|---|
| `TargetResolution100ns` | `5000` | `5000` | Timer resolution in 100 ns units (`5000` = 0.5 ms, `10000` = 1.0 ms, `0` = finest hardware resolution) |
| `HighResSleep1` | `1` | `1` | `1` = hook `Sleep(1)` in `engine.dll` / `dedicated.dll` / `tier0.dll` to break the ~667 FPS alignment cap; `0` = off |
| `Sleep1TargetUs` | `150` | `0` | Target microseconds when `HighResSleep1=1`: `1`–`1000` uses a high-resolution waitable timer (lower CPU, may align near ~667 FPS under load); `0` uses `SwitchToThread()` to reach **900–1000 SV** (higher CPU usage) |
| `ReassertIntervalMs` | `5000` | `5000` | Interval (ms) during `GameFrame` to re-assert timer resolution against `winmm!timeBeginPeriod(1)` resets (`0` = off) |
| `HighPriority` | `0` | `0` | `1` = raise `srcds.exe` to `HIGH_PRIORITY_CLASS`. **Keep `0` if you host and play on the same PC** so the server does not starve your game client |
| `MaxDirectPacketSize` | `0` | `60000` | **ASRD-only in-memory patch** (bytes, `1200`–`65000`, `0` = off). See the 3 modes below |
| `FixSdkHooksEntityListeners` | `0` | `1` | **ASRD-only SourceMod `sdkhooks` cross-heap crash fix** (`1` = on, `0` = off): pre-allocates/migrates `gEntList.m_entityListeners` into `tier0.dll` SBH (512 slots); supports both stock `server.dll` and proxied `_server_asrd.dll` |
| `FixPackedEntityPoolClear` | `0` | `1` | **ASRD-only mapchange `CUtlRBTree overflow!` fix** (`1` = on, `0` = off): replaces `CClassMemoryPool<PackedEntity>::Clear()` inside `CFrameSnapshotManager::LevelChanged()`, lifting the 16-bit RBTree `65,534`-block limit |
| `LogToConsole` | `1` | `1` | Print load/unload status to the SRCDS console via `tier0.dll` `Msg()` |
| `LogToFile` | `1` | `1` | Write status log to `srcds_timer_unlock.log` in the plugin folder |

### `MaxDirectPacketSize` Modes (ASRD `engine.dll` Only)

Edit `srcds_timer_unlock.ini` and restart the server to switch modes:

| Value | Mode | Behavior & Best Fit |
|---:|---|---|
| `60000` | **Full Unsplit Direct UDP (ASRD Recommended)** | Sends LZSS-compressed snapshots up to 60 KB as a single UDP datagram, bypassing both server split-packet queueing and the client 1-chunk-per-frame bug. Best for localhost, LAN, and public broadband paths that forward IPv4 fragments |
| `1440` | **Zero-IPv4-Fragmentation Safe MTU** | Sends `1201–1440 B` packets unsplit (within PPPoE `1464 B` UDP payload MTU) while still splitting `>1440 B` at `1200 B` chunks. Switch here if external players on restrictive campus/carrier NATs drop IPv4 fragments |
| `0` | **Disabled (Stock `1200 B`)** | Leaves `engine.dll` memory untouched (default for L4D2 and all other games). If using `0` on ASRD, keep `net_splitpacket_maxrate <= 144000–180000` to avoid overflowing clients' `64 KB` receive buffers |

---

## 3. ASRD 100-Tick Horde Root-Cause Analysis & Benchmarks

### 3.1 Why ASRD Spikes Ping & Choke During Heavy Hordes

Verified via binary disassembly of ASRD's `engine.dll` (server and Steam client binaries are byte-identical, SHA256 prefix `d41abc19018d2a2e`):

1. **Stock Client Split-Packet Bug (`NET_ReceiveDatagram` @ `0x10087df0`)**:
   - Once per client render frame, `CClientState::ReadPackets` calls `NET_ProcessSocket`, which loops `while ((pkt = NET_GetPacket(...)) != NULL)`.
   - **Unsplit packets**: `NET_ReceiveDatagram` returns `true`, draining all queued datagrams in a single frame.
   - **Split packets (header `-2` / `0xFFFFFFFE`)**: Before the final chunk arrives, `NET_GetLong` returns `false`, and `NET_ReceiveDatagram` (`0x10087f87`) **returns `false` immediately instead of looping `recvfrom()`**—aborting socket reads for the rest of the render frame.
   - As a result, **the client can drain at most 1 split chunk per render frame**. When combat drops client FPS to `106–152`, max split receive throughput is hard-capped at `~145 chunks/s` (~`170 KB/s`; a 60 FPS VSync player caps at `60 chunks/s`).
   - Meanwhile, `NET_OpenSocket` never increases `SO_RCVBUF`, leaving Windows' default **`64 KB` (~54 chunks)**. Pushing `net_splitpacket_maxrate >= 260000` (`212 chunks/s`) overflows `64 KB` in under 2 seconds **even on pure localhost**, queuing `300–500 ms` of backlog and silently dropping chunks—triggering delta-compression collapse (`7600–8500 B` snapshots) and ping lockups.
2. **Server Split Queue & High-`SV` Inflated Choke**:
   - `NET_SendPacket` (`0x10088fd0`) hard-clamps direct sends to `0x4B0 (1200 B)`. Larger snapshots enter `NET_SendLong` + `CQueuedPacketSender`; while any chunk waits in the queue, `CNetChan::CanPacket()` returns `false`, and at `sv ≈ 990` `SetChoked()` increments every `1 ms`, inflating a 4–5 ms queue wait into `choke 80+`.
   - Note that `net_maxcleartime 0` skips the clear-time clamp entirely; use `0.001`.
3. **Why a Server-Only In-Memory Patch Works Without Touching Clients**:
   - Unmodified clients call `recvfrom()` with a **`96,016`-byte (`0x17710`)** buffer (`0x10087e34`) and decompress `-3` LZSS datagrams directly into `CNetChan::ProcessPacket` (no `1200 B` check), completely skipping the `-2` `NET_GetLong` path.
   - At load time, `v1.3` locates a unique 23-byte signature in `engine.dll` (`RVA 0x89061`, ASLR-safe), replaces the `cmp edi, esi` limit with `MaxDirectPacketSize` while keeping `esi=1200` intact for fallback splits, and restores the original 23 bytes on unload.

### 3.2 Benchmark Summary (100-Tick, 8 Marines, Heavy Workshop Horde)

| Test Round | Key Settings | Route | `sv` | Avg `in` | Peak Packet | `ping` | `loss` | `choke` | Result |
|---|---|---|---:|---:|---:|---:|---:|---:|---|
| Baseline v1 | `split_maxrate 144000` / `updaterate 100` | Public | `961–971` | `153–159 k/s` | `5274 B` | `30–35 ms` | `0` | `9 → 92` | Heavy choke |
| Control v5 | `split_maxrate 180000` / `updaterate 66` | Public | `950–990` | `75–138 k/s` | `3824 B` | `11–33 ms` | `0` | `8 → 82` | `64.3/66` arrived, inflated choke |
| Stress v6 | `split_maxrate 260000` / `updaterate 60` | Public | `943–990` | `97–112 k/s` | `7630 B` | `14 → 502 ms` | `0 → 20` | `0 → 68` | Loss spiral & ping explosion |
| Localhost v7 | Same as v6, direct localhost connect | **Localhost** | `934–990` | `97.77 k/s` | `8519 B` | `20 → 133 ms` | `0 → 16` | `2 → 41` | Confirmed engine bug |
| **Final v8** | **`v1.3 MaxDirectPacketSize=60000` + `100/s` + AI CVars** | **Local + Public** | **`943–990`** | **`187–222 k/s`** | **`5389 B`** | **`13–24 ms`** | **`0`** | **`0`** | **Smooth, zero loss/choke** |

> Combined with the 8 AI think optimization CVars in `presets/reactivedrop/cfg/asrd_100tick_horde_sample.cfg`, an isolated 100-drone `vprof` benchmark measured `-20%` average and `-62%` peak `_Host_RunFrame_Server` time (`2.120 ms → 0.805 ms`).

---

## 4. Verification, Removal & Troubleshooting

### 4.1 Verify Plugin & Patch Status

- Run `plugin_print` in the SRCDS console and confirm:
  `SRCDS Per-Process Timer Unlock v1.5 (Zero-Driver, VSP002/003)`
- Check `addons\srcds_timer_unlock\srcds_timer_unlock.log`:
  - L4D2: `Loaded OK (VSP002) | ... | HighResSleep1=On(150us,mods=3) | MaxDirectPacket=Off | FixEntityListeners=Off | FixPackedEntityPool=Off`
  - ASRD: `Loaded OK (VSP003) | ... | HighResSleep1=On(0us,mods=3) | MaxDirectPacket=60000(Patched@0x...) | FixEntityListeners=OK(vec=0x...,cap=0->512,cnt=0) | FixPackedEntityPool=OK(call@0x...,dtor=0x...,clear=0x...)`
- Run `程序\SleepTest.exe` offline: Phase 1 should report ~`15.6 ms` (Windows default) and Phase 2 should drop to ~`1.0 ms` under `0.5 ms` timer resolution.

### 4.2 ASRD Server Crash When Placing Laser Mines With SourceMod `sdkhooks`

- **Cause**: Upstream SourceMod's `sdkhooks.ext.2.swarm.dll` allocates `gEntList.m_entityListeners` (capacity `8`) using static CRT `malloc` (`KERNEL32!HeapAlloc`) instead of `tier0.dll!g_pMemAlloc`. When the 9th `IEntityListener` (e.g. a `CASW_Laser_Mine`) forces `server.dll`/`_server_asrd.dll` to grow the vector via `tier0!Realloc`, `dlrealloc` (`tier0.dll+0x18edc`) misinterprets the Windows LFH heap header as a `dlmalloc` chunk size and crashes with `0xC0000005`.
- **Fix**: Enable `FixSdkHooksEntityListeners=1` in `srcds_timer_unlock.ini` (enabled by default in the ASRD preset). Whether `sdkhooks` loads before or after `srcds_timer_unlock`, `m_entityListeners` is safely placed in a 512-slot `tier0.dll` Small Block Heap buffer.

### 4.3 ASRD Mapchange Crash on 100-Tick Horde Servers (`CUtlRBTree overflow!`)

- **Cause**: Stock `engine.dll` `CClassMemoryPool<PackedEntity>::Clear()` (`public/tier1/mempool.h`) inserts every block on `m_pHeadOfFreeList` into a temporary 16-bit `CUtlRBTree<void*, unsigned short>` (hard cap `65,534`) during `CFrameSnapshotManager::LevelChanged()`, even when `m_BlocksAllocated == 0`. Whenever peak `PackedEntity` allocations exceed `65,534` on a 100-tick multi-player horde map, the next mapchange crashes with `Sys_Error: CUtlRBTree overflow!` (`sm-stringpool-fix` only targets `server.dll`'s entity string pool and does not prevent this crash).
- **Fix**: Enable `FixPackedEntityPoolClear=1` in `srcds_timer_unlock.ini` (enabled by default in the ASRD preset). It calls `CUtlMemoryPool::Clear()` directly when `m_BlocksAllocated == 0` and falls back to a 32-bit sorted-array sweep otherwise, logging `FixPackedEntityPool prevented CUtlRBTree overflow!` whenever a `>= 65,534`-slot pool is cleared safely.

### 4.4 ASRD Client Crash During Extreme Hordes (`mat_queue_mode 2` 16 MB Queued Vertex Pool + `net_graph >= 2` Double Bug)

- **Cause**: Unrelated to server-side networking—this is the combined result of two stock client rendering bugs (verified across two independent dumps at `client.dll+0x633B07`, `EAX=0x00000018`, `EBX=5000`, active `m_QueuedRenderContexts[0/1]`, while total process RAM was only `1.4 GB`):
  1. **`mat_queue_mode 2` 16 MB per-frame vertex stack cap & missing `NULL` check**: In multithreaded rendering (`mat_queue_mode 2`), the main thread buffers every dynamic mesh in the entire frame (aliens, fire/acid/muzzle particles, beams, decals, HUD) into `CMatQueuedRenderContext::m_VertexMemory`, hard-capped at **`16 MB`** (`0x1000000` at `materialsystem.dll+0x20B75`) and never flushed mid-frame (48 B vertices fill 24× faster than 2 B indices). When a mega-horde frame exhausts `16 MB`, `AllocVertices()` returns `NULL`, and `CMatQueuedMesh::LockMesh` (`materialsystem.dll+0x212B9`) **never checks for `NULL`**—passing `0` into `ComputeVertexDescription()` and exposing `m_pColor = 0x00000018`, crashing with `0xC0000005`. By contrast, `mat_queue_mode 0` (single-threaded) submits directly through `CDynamicMeshDX8` via GPU ring-buffer `DISCARD` (no 16 MB per-frame accumulation) and falls back safely to `s_DummyData` on lock failure.
  2. **`net_graph >= 2` end-of-frame batch-allocation bug**: Whenever `net_graph` is `2–5` (with `net_graphshowlatency 1`), `CNetGraphPanel::DrawLineSegments` (`client.dll+0x633880`) runs at the very end of the frame after 3D horde rendering has nearly filled the 16 MB pool. Once line segments exceed `5000` (`5561` / `5589`), it computes `totalLines * 2` (`~536 KB`) outside the 5000-line batch loop: batch 1 retains `480 KB` and batch 2 requests another `536 KB` (despite only needing `~56 KB`), pushing `m_VertexMemory` past `16 MB`.
- **Workarounds (clients are VAC-protected—never patch client DLLs)**:
  - **Most reliable (100% immune)**: Set **`mat_queue_mode 0`** (single-threaded rendering) to bypass `CMatQueuedRenderContext::m_VertexMemory` and the `LockMesh` `NULL`-pointer bug completely.
  - **If keeping `mat_queue_mode 2` for higher FPS**: Set **`net_graph 0` or `1`** (or `net_graphshowlatency 0`) to skip `DrawLineSegments` and save `~1 MB` of queued vertex memory at frame end, and lower particle/decal density (note: in extreme hordes where 3D rendering alone exceeds `16 MB` in a single frame, `mat_queue_mode 2` can still hit the same `LockMesh` `NULL` bug in other particle/effect draw calls).

### 4.5 Plugin Missing From `plugin_print`

1. Verify `.vdf` is placed directly inside `<game>\addons\` (not inside `addons\srcds_timer_unlock\`).
2. Verify the `.vdf` file path matches the game (`../left4dead2/addons/...` for L4D2; `addons/srcds_timer_unlock/...` for ASRD).
3. Search console output for `Failed to load plugin`.

### 4.6 `SV` Still Stuck at 64 or ~667

- Make sure `fps_max` isn't capped (`fps_max 0` or `999`; also set `rd_override_fps_max 999` on ASRD).
- Drops to `64` when minimized: run `配置srcds免电源节流.bat` as Administrator and choose `1`.
- Plateaus around `~667` under load: set `Sleep1TargetUs=0` in `srcds_timer_unlock.ini`.

### 4.7 Isolated External Players Report Loss Under Mega Hordes

Some restrictive campus networks or carrier-grade NATs block raw IPv4 fragments exceeding MTU. Lower `MaxDirectPacketSize` from `60000` to `1440` (or `0`) in `srcds_timer_unlock.ini` and restart the server.

### 4.8 Uninstall

1. Delete `<game>\addons\srcds_timer_unlock.vdf` and `<game>\addons\srcds_timer_unlock\`.
2. If you applied power-throttling exemption, run `配置srcds免电源节流.bat` as Administrator and choose `2`.
