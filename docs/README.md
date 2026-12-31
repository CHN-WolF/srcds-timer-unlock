**中文** | [English](README_EN.md) · [使用教程](使用教程.md)

# Windows SRCDS 高精度时钟解锁与 ASRD 封包优化插件 (`srcds-timer-unlock`)

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows)
![Language](https://img.shields.io/badge/Language-C%2B%2B%20(x86)-00599C?style=flat-square&logo=cplusplus)
![Engine](https://img.shields.io/badge/Source%20Engine-VSP002%20%2F%20VSP003-E34F26?style=flat-square)
![Driver](https://img.shields.io/badge/Kernel%20Driver-None-2E8B57?style=flat-square)

面向 **Windows 10 / 11 起源引擎 32 位专用服务器（SRCDS）** 的零内核驱动、零系统配置修改的原生服务端插件（VSP `v1.8`），专为解决以下常见痛点而设计：

- **通用起源开服锁 SV**：Windows 10 / 11 下 `srcds.exe` 常被系统时钟精度锁死在 `64 / 512 / 667 SV`，控制台最小化还会被电源节流压回 `64`，而很多服主不愿修改 BCD、关闭 Win11 内存完整性或安装老旧内核驱动。
- **ASRD 100 tick 大尸潮网络瓶颈与速率截断**：《异形丛生：虫启天降》（ASRD）单包超过 `2400B` 后会触发原版分片排队、100 tick 新旧分片互毁与客户端每帧仅收 1 片缺陷导致爆 ping 掉包，极少数外网 NAT 还会拦截超大直发封包；同时官方 `consistency.dll` 会把 `sv_maxupdaterate 100` 强改为 `99.900002`（被引擎取整截断为 `99/s`，每秒固定漏发 1 次快照）。
- **ASRD 高发服务端崩溃与 VScript 死循环卡死**：安装 SourceMod `sdkhooks` 后放置激光地雷等第 9 个实体监听器会触发跨堆 `0xC0000005` 闪退；100 tick 多人大尸潮单局快照数超过 `65,534` 后，切图则会触发 `CUtlRBTree overflow!` 炸服；而在无 `info_node` 跑酷/竞速图或小地图上开启创意工坊随机刷怪（RNG）挑战时，VScript 脚本死循环还会导致 `srcds.exe` 主线程永久卡死且不生成崩溃转储。

将对应游戏预设放入服务端 `addons/` 目录即可在 `srcds.exe` 内存内生效（不改游戏磁盘文件与客户端，VAC 安全），搭配根目录的 [配置srcds免电源节流.bat](../配置srcds免电源节流.bat) 可一键防止控制台后台降频。

---

## 核心功能

### 通用时钟解锁：零驱动全起源引擎兼容
- **仅对服务端进程生效**：只为 `srcds.exe` 申请 `0.5ms` 高精度时钟并定期重申防重置，不安装内核驱动、不修改 BCD 或全局注册表，关服即恢复系统默认节能状态。
- **突破 `Sleep(1)` 对齐上限**：可将核心模块中的 `Sleep(1)` 替换为高精度等待定时器（低 CPU 占用）或线程让出（`Sleep1TargetUs=0`，稳跑 **900–1000 SV**）。
- **单文件多引擎支持**：同一份静态编译 DLL 同时导出 `VSP002`（L4D1 / L4D2 / OrangeBox / Source 2013）与 `VSP003`（ASRD / Portal 2 / CS:GO），原版服务端及 Metamod / SourceMod 均可直接使用。

### ASRD 100 tick 网络优化：大封包直发、满速率修复与自适应兜底
- **大封包直发（`MaxDirectPacketSize`）**：在服务端内存将已连接玩家的直发封包上限放宽至 `60KB`（也支持 `1440B` 零 IPv4 分片安全 MTU 档位），彻底绕开原版 `1200B` 分片、`net_splitrate 2` 排队门槛与客户端每帧 1 片缺陷，同时保持 A2S 刷服查询走原版 `1200B` 分片。
- **解除分片排队（`DisableSplitQueue`）**：移除原版分片发送队列的延迟排队，需要分片时所有 `1200B` 分片按顺序连续发出，避免 100 tick 新旧分片互毁。
- **按玩家自适应兜底（`AdaptiveSplitFallback`）**：实时监测每位玩家的未确认封包数，链路正常时全员直发大包；一旦个别外网线路丢弃超大直发包，立刻仅对该玩家发送一次无排队 `1200B` 安全分片突发包快速恢复。
- **`sv_maxupdaterate 100` 截断修复（`FixMaxUpdateRateClamp`）**：解除官方 `consistency.dll` 全局回调将 `sv_maxupdaterate` 强乘 `0.999`（`100` 变成 `99.900002`、被引擎截断为 `99` 包/秒并连带压低 `sv_minupdaterate`）的限制，恢复满 **100 快照/秒**。

### ASRD 稳定性修复与自检编译套件
- **三项高发炸服与假死保护**：内置 `FixSdkHooksEntityListeners`（提前在引擎 `tier0` 内存池为实体监听列表预分配 512 槽位，同时兼容官方原版 `server.dll`、代理 `_server_asrd.dll` 与自编译 `server.dll`，根治第 9 个监听器 `0xC0000005` 闪退）、`FixPackedEntityPoolClear`（解除 16 位红黑树 `65,534` 节点上限，根治大尸潮切图 `CUtlRBTree overflow!`）与 `VScriptTimeoutMs`（VScript 死循环超时看门狗，默认 `3000ms` 自动熔断超时 Squirrel 脚本、精确输出卡死 `.nut` 文件名与行号并安全回滚虚拟机调用栈，保留全部跑酷图与 RNG 挑战也不再卡死 `srcds.exe`），在 L4D2 等其他游戏中默认关闭、互不干扰。
- **免节流工具、时钟自检与分级带宽预设**：附带 [配置srcds免电源节流.bat](../配置srcds免电源节流.bat)、`程序\SleepTest.exe` 不开服时钟精度自检工具，以及针对 `8M~20M`（`60/100 tick`、`8~16 人`）测算的 9 份防丢包原汁原味预设（`presets/reactivedrop/cfg/bandwidth_presets/`）和 `>=30M` 宽裕带宽参考配置。
- **完整源码与一键编译**：零外部运行库依赖，附带完整 C++ 源码与 MSVC 一键编译脚本 `src\build.bat`，开箱即用预设包已集成编译好的最新二进制。

---

## 环境要求

| 项目 | 要求 |
| :--- | :--- |
| 操作系统 | Windows 10 (2004+) / Windows 11 |
| 服务端类型 | 32 位起源引擎 SRCDS（原版或 Metamod / SourceMod 均可） |
| 管理员权限 | 插件运行**不需要**；仅运行 `配置srcds免电源节流.bat` 时需要 |
| 客户端改动 | **无需任何改动**（VAC 安全） |
| 重新编译（可选） | Visual Studio 2019/2022（含「使用 C++ 的桌面开发」x86 工具集） |

---

## 快速开始

1. **按游戏放入预设目录**：
   - **L4D2**：将 `presets/left4dead2/addons/` 合并到服务端的 `left4dead2/addons/`。
   - **ASRD（60 / 100 tick 大尸潮）**：将 `presets/reactivedrop/addons/`（已预开启大封包直发、无排队分片、自适应兜底、满速率修复、崩溃修复与 VScript 死循环看门狗）合并到服务端的 `reactivedrop/addons/`；`8M~20M` 固定带宽服务器可从 `presets/reactivedrop/cfg/bandwidth_presets/` 选择匹配带宽与人数的 `.cfg` 在 `server.cfg` 底部 `exec` 加载，`>=30M` 宽裕带宽服务器可参考 `presets/reactivedrop/cfg/asrd_100tick_horde_sample.cfg`。
2. **（推荐）配置防后台节流**：以管理员身份运行根目录的 [配置srcds免电源节流.bat](../配置srcds免电源节流.bat)，选 `1` 并拖入 `srcds.exe` 或开服根目录。
3. **启动并核验**：正常启动 `srcds.exe`，在控制台输入 `plugin_print` 或查看 `addons/srcds_timer_unlock/srcds_timer_unlock.log` 确认 `Loaded OK`。

> 完整 INI 参数表、ASRD 封包优化原理与实测对比、崩溃修复机制、客户端多线程渲染闪退规避及故障排查，请查看 **[使用教程](使用教程.md)**。

---

## 目录结构

```text
srcds-timer-unlock/
├── docs/                                         # 中英文双语文档（首页 + 使用教程）
│   ├── README.md                                 # 中文首页（GitHub 仓库主页自动渲染）
│   ├── README_EN.md                              # English README
│   ├── 使用教程.md                                # 详细配置、实现原理与故障排查（中文）
│   └── USER_GUIDE.md                             # Detailed User Guide & Troubleshooting (EN)
├── 配置srcds免电源节流.bat                        # Windows 原生 powercfg 免电源/时钟节流工具
├── presets/                                      # 开箱即用标准预设包（v1.8 DLL）
│   ├── left4dead2/addons/                        # L4D2 预设（VSP002，ASRD 专属补丁默认关闭）
│   │   ├── srcds_timer_unlock.vdf
│   │   └── srcds_timer_unlock/
│   │       ├── srcds_timer_unlock.dll
│   │       └── srcds_timer_unlock.ini
│   └── reactivedrop/                             # ASRD 标准预设（VSP003，网络优化与崩溃修复默认开启）
│       ├── addons/
│       │   ├── srcds_timer_unlock.vdf
│       │   └── srcds_timer_unlock/
│       │       ├── srcds_timer_unlock.dll
│       │       └── srcds_timer_unlock.ini
│       └── cfg/
│           ├── bandwidth_presets/                # 8M~20M (60/100 tick, 8~16人) 按带宽分级防丢包预设
│           └── asrd_100tick_horde_sample.cfg     # >=30M 宽裕带宽 100 tick 大尸潮参考配置
├── 程序/
│   └── SleepTest.exe                             # Sleep(1) 时钟精度自检工具（x86）
└── src/                                          # 完整 C++ 源码与编译脚本
    ├── srcds_timer_unlock.cpp                    # VSP002/003 插件源码（v1.8）
    ├── SleepTest.cpp                             # 自检工具源码
    └── build.bat                                 # MSVC 一键编译脚本
```

---

## 命令行 / 快捷用法

```bat
:: 不开服直接自检当前系统 Sleep(1) 精度与 0.5ms 提权效果
程序\SleepTest.exe --no-pause

:: 使用 Visual Studio x86 工具链重新编译插件与自检工具（自动输出到 presets\ 与 程序\）
src\build.bat
```
