**中文** | [English](README_EN.md) · [使用教程](使用教程.md)

# Windows SRCDS 高精度时钟解锁与 ASRD 解除分包插件 (`srcds-timer-unlock`)

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows)
![Language](https://img.shields.io/badge/Language-C%2B%2B%20(x86)-00599C?style=flat-square&logo=cplusplus)
![Engine](https://img.shields.io/badge/Source%20Engine-VSP002%20%2F%20VSP003-E34F26?style=flat-square)
![Driver](https://img.shields.io/badge/Kernel%20Driver-None-2E8B57?style=flat-square)

零内核驱动、零 BCD 修改、零注册表修改的 Windows 32 位起源引擎 SRCDS 原生服务端插件（VSP `v1.5`）。专治 Windows 10/11 开服 `SV` 被锁在 `64 / 512 / 667` 的问题，并内置《异形丛生：虫启天降》（ASRD）100 tick 大尸潮解除分包补丁、SourceMod `sdkhooks` 跨堆崩溃修复与切图 `CUtlRBTree overflow!` 溢出修复；后台最小化掉精度可配合根目录的 [`配置srcds免电源节流.bat`](../配置srcds免电源节流.bat) 一键放行。

---

## 核心特性

- **严格进程内生效、关服自动还原**：仅在 `srcds.exe` 进程内申请 `0.5ms` 时钟精度并关闭进程电源节流，不装驱动、不禁用 HPET，关闭服务端后系统自动回到默认节能状态。
- **突破 `Sleep(1)` 对齐瓶颈**：可选将 `engine.dll` / `dedicated.dll` / `tier0.dll` 中的 `Sleep(1)` 替换为高精度等待定时器（`CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`）或 `SwitchToThread()`，稳定跑满 **900~1000 SV**。
- **双接口兼容多款起源服务端**：同一份 DLL 同时导出 `ISERVERPLUGINCALLBACKS002`（L4D1 / L4D2 / OrangeBox / Source 2013）与 `ISERVERPLUGINCALLBACKS003`（ASRD / Portal 2 / CS:GO），无需 SourceMod 即可独立运行。
- **ASRD 100 tick 大尸潮解除分包补丁（`MaxDirectPacketSize`，默认 `0` 关闭）**：纯内存特征码改写 `NET_SendPacket` 单包直发上限，**仅对已连接玩家通道（`INetChannel* != NULL`）生效，无连接 `A2S_INFO` / `A2S_RULES` / Steam 主服查询 100% 保持原版 `1200B` `-2` 分片**（不改 `engine.dll` 磁盘文件、不改客户端、VAC 完全安全、卸载自动还原），一刀绕开服务端分包队列 `choke` 与客户端每帧仅读 1 个分片的原版引擎 Bug。
- **ASRD SourceMod `sdkhooks` 跨堆崩溃自愈（`FixSdkHooksEntityListeners`，默认 `0` 关闭）**：自动识别原版 `server.dll` 或 Sim100 代理下的 `_server_asrd.dll`，将 `gEntList.m_entityListeners` 预分配/迁移至 `tier0.dll` 正规小块堆（512 槽），根治安装 `sdkhooks.ext.2.swarm.dll` 后第 9 个监听器（如放置激光地雷）触发 `tier0.dll!Realloc` `0xC0000005` 闪退的问题。
- **ASRD 切图 `CUtlRBTree overflow!` 溢出修复（`FixPackedEntityPoolClear`，默认 `0` 关闭）**：接管 `engine.dll` 中 `CFrameSnapshotManager::LevelChanged()` 对 `CClassMemoryPool<PackedEntity>::Clear()` 的调用，活跃块为 `0` 时直调 `CUtlMemoryPool::Clear()`、有残留时改用 32 位数组排序析构，彻底解除 100 tick 多人大尸潮下 `PackedEntity` 峰值超 `65,534` 导致切图必崩的原版引擎限制（卸载自动还原）。
- **零运行库依赖**：全静态编译，仅依赖 Windows 原生 `KERNEL32` / `ADVAPI32`，附完整 C++ 源码与 `SleepTest.exe` 精度自检工具。

---

## 环境要求

| 项目 | 要求 |
|---|---|
| 操作系统 | Windows 10 (2004+) / Windows 11 |
| 服务端类型 | 32 位起源引擎 SRCDS（原版或 Metamod / SourceMod 均可） |
| 管理员权限 | 插件运行**不需要**；仅运行 `配置srcds免电源节流.bat` 时需要 |
| 客户端改动 | **无需任何改动**（VAC 安全） |
| 重新编译（可选） | Visual Studio 2019/2022（含 “使用 C++ 的桌面开发” x86 工具集） |

---

## 快速开始

1. **放进游戏目录**（按游戏二选一）：
   - **L4D2**：将 `presets/left4dead2/addons/` 合并到服务端的 `left4dead2/addons/`。
   - **ASRD（100 tick 大尸潮）**：将 `presets/reactivedrop/addons/` 合并到服务端的 `reactivedrop/addons/`，并参考 `presets/reactivedrop/cfg/asrd_100tick_horde_sample.cfg` 调整 `server.cfg`。
2. **（推荐）防后台节流**：以管理员身份运行根目录的 [`配置srcds免电源节流.bat`](../配置srcds免电源节流.bat)，选 `1` 并拖入 `srcds.exe` 或开服根目录。
3. **启动并核验**：正常启动 `srcds.exe`，在控制台输入 `plugin_print` 或查看 `addons/srcds_timer_unlock/srcds_timer_unlock.log` 确认 `Loaded OK`。

完整参数说明、ASRD 解除分包原理与实测数据、客户端多线程（`mat_queue_mode 2`）+ `net_graph` 闪退规避及故障排查，请阅读 **[使用教程](使用教程.md)**。

---

## 目录结构

```text
srcds-timer-unlock/
├── 配置srcds免电源节流.bat                        # Windows 原生 powercfg 免电源/时钟节流工具
├── docs/                                         # 中英文双语文档（首页 + 使用教程）
├── presets/                                      # 开箱即用预设包
│   ├── left4dead2/addons/                        # L4D2 预设（VSP002，MaxDirectPacketSize=0）
│   │   ├── srcds_timer_unlock.vdf
│   │   └── srcds_timer_unlock/
│   │       ├── srcds_timer_unlock.dll
│   │       └── srcds_timer_unlock.ini
│   └── reactivedrop/                             # ASRD 预设（VSP003，MaxDirectPacketSize=60000）
│       ├── addons/
│       │   ├── srcds_timer_unlock.vdf
│       │   └── srcds_timer_unlock/
│       │       ├── srcds_timer_unlock.dll
│       │       └── srcds_timer_unlock.ini
│       └── cfg/
│           └── asrd_100tick_horde_sample.cfg     # ASRD 100 tick 带宽与大尸潮 AI 参考配置
├── 程序/
│   └── SleepTest.exe                             # Sleep(1) 时钟精度自检工具（x86）
└── src/                                          # 完整 C++ 源码与编译脚本
    ├── srcds_timer_unlock.cpp                    # VSP002/003 插件源码（v1.5）
    ├── SleepTest.cpp                             # 自检工具源码
    └── build.bat                                 # MSVC 一键编译脚本
```

---

## 命令行与编译用法

```bat
:: 不开服直接自检当前系统 Sleep(1) 精度与 0.5ms 提权效果
程序\SleepTest.exe --no-pause

:: 使用 Visual Studio x86 工具链重新编译插件与自检工具（自动输出到 presets\ 与 程序\）
src\build.bat
```
