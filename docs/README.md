**中文** | [English](README_EN.md) · [使用教程](使用教程.md)

# Windows SRCDS 高精度时钟解锁与 ASRD 封包优化插件 (`srcds-timer-unlock`)

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows)
![Language](https://img.shields.io/badge/Language-C%2B%2B%20(x86)-00599C?style=flat-square&logo=cplusplus)
![Engine](https://img.shields.io/badge/Source%20Engine-VSP002%20%2F%20VSP003-E34F26?style=flat-square)
![Driver](https://img.shields.io/badge/Kernel%20Driver-None-2E8B57?style=flat-square)

零内核驱动、零系统配置修改的 Windows 32 位起源引擎 SRCDS 原生服务端插件（VSP `v1.6`）。插件仅在 `srcds.exe` 内存内临时生效、不修改游戏磁盘文件也无需玩家改动客户端（VAC 安全），可解决 Windows 10/11 开服 `SV` 卡在 `64 / 512 / 667` 的问题，并内置《异形丛生：虫启天降》（ASRD）100 tick 大尸潮封包直发与自适应安全分片兜底、SourceMod `sdkhooks` 跨堆崩溃修复以及切图 `CUtlRBTree overflow!` 溢出修复；后台最小化掉精度可配合根目录的 [`配置srcds免电源节流.bat`](../配置srcds免电源节流.bat) 一键放行。

---

## 核心特性

- **仅对服务端进程生效、关服自动还原**：只为 `srcds.exe` 申请 `0.5ms` 高精度时钟并关闭进程电源节流，不装驱动、不改全局系统设置，关闭服务端后自动恢复系统默认节能状态。
- **突破 `Sleep(1)` 精度上限**：可将服务端核心模块中的 `Sleep(1)` 替换为高精度短等待或让出线程，稳定跑满 **900~1000 SV**。
- **单文件兼容多款起源引擎服务端**：同一份 DLL 同时支持 `VSP002`（L4D1 / L4D2 / OrangeBox / Source 2013）与 `VSP003`（ASRD / Portal 2 / CS:GO），原版服务端与 Metamod / SourceMod 均可直接使用。
- **ASRD 100 tick 大尸潮封包直发与自适应兜底（默认关闭，ASRD 推荐开启）**：
  - **大封包直发**：在服务端内存将已连接玩家的直发封包上限放宽至 `60KB`，彻底绕开原版 `1200B` 分片、`net_splitrate 2`（单包超过 `2400B` 即排队）与客户端每帧仅收 1 个分片的缺陷，同时保持无连接服务器列表查询（A2S）走原版 `1200B` 分片。
  - **解除分片排队 + 外网丢包自动兜底（v1.6）**：移除原版分片发送队列的延迟排队避免 100 tick 新旧分片互毁，并实时监测每位玩家的封包确认进度——一旦个别外网线路拦截超大直发封包，立刻仅对该玩家切换一次无排队 `1200B` 安全分片快速拉回。
- **ASRD `sdkhooks` 跨堆崩溃修复（默认关闭，ASRD 推荐开启）**：自动兼容原版 `server.dll` 与代理模式 `_server_asrd.dll`，启动时提前使用引擎正规 `tier0` 内存管理器为实体监听列表分配 512 个槽位，根治放激光地雷等第 9 个监听器出现时的 `0xC0000005` 闪退。
- **ASRD 切图 `CUtlRBTree overflow!` 溢出修复（默认关闭，ASRD 推荐开启）**：接管切图清理帧快照内存池的流程，解除原版 16 位红黑树 `65,534` 节点上限，避免 100 tick 多人大尸潮切图炸服。
- **零运行库依赖**：全静态编译，仅依赖 Windows 原生系统库，附完整 C++ 源码与 `SleepTest.exe` 时钟精度自检工具。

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

完整配置参数、ASRD 封包优化原理与实测数据、客户端多线程渲染闪退规避及故障排查，请阅读 **[使用教程](使用教程.md)**。

---

## 目录结构

```text
srcds-timer-unlock/
├── 配置srcds免电源节流.bat                        # Windows 原生 powercfg 免电源/时钟节流工具
├── docs/                                         # 中英文双语文档（首页 + 使用教程）
├── presets/                                      # 开箱即用预设包
│   ├── left4dead2/addons/                        # L4D2 预设（VSP002，ASRD 专属补丁默认关闭）
│   │   ├── srcds_timer_unlock.vdf
│   │   └── srcds_timer_unlock/
│   │       ├── srcds_timer_unlock.dll
│   │       └── srcds_timer_unlock.ini
│   └── reactivedrop/                             # ASRD 预设（VSP003，大封包直发与崩溃修复预设）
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
    ├── srcds_timer_unlock.cpp                    # VSP002/003 插件源码（v1.6）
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
