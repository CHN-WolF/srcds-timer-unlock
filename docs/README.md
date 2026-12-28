**中文** | [English](README_EN.md) · [使用教程](使用教程.md)

# Windows SRCDS 高精度时钟解锁与 ASRD 封包优化插件 (`srcds-timer-unlock`)

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows)
![Language](https://img.shields.io/badge/Language-C%2B%2B%20(x86)-00599C?style=flat-square&logo=cplusplus)
![Engine](https://img.shields.io/badge/Source%20Engine-VSP002%20%2F%20VSP003-E34F26?style=flat-square)
![Driver](https://img.shields.io/badge/Kernel%20Driver-None-2E8B57?style=flat-square)

面向 **Windows 10 / 11 起源引擎 32 位专用服务器（SRCDS）** 的零内核驱动、零系统配置修改的原生服务端插件（VSP `v1.6`，仅在服务端内存生效，不改游戏文件与客户端，VAC 安全）。将对应游戏预设放入服务端 `addons/` 目录即可解锁开服 SV 上限并优化《异形丛生：虫启天降》（ASRD）100 tick 大尸潮体验，搭配根目录的 [配置srcds免电源节流.bat](../配置srcds免电源节流.bat) 可一键防止控制台后台降频。

---

## 解决什么痛点

| 角色/场景 | 常见痛点 | 本工具如何解决 |
| :--- | :--- | :--- |
| **Win10 / Win11 起源服主** | `srcds.exe` 开服 `SV` 被系统时钟锁死在 `64 / 512 / 667`，又不愿修改 BCD、关闭 Win11 内存完整性或装老旧内核驱动 | **进程内零驱动解锁**：仅对 `srcds.exe` 进程申请 `0.5ms` 时钟并接管核心模块 `Sleep(1)`，稳定跑满 **900–1000 SV**，关服自动还原 |
| **Win11 后台开服** | 服务端控制台最小化或切到后台后，Windows 电源节流会撤回高精度定时器精度，导致 `SV` 突然掉回 `64` | **进程级免节流 + 辅助脚本**：插件内关闭进程定时器节流，并附带 [配置srcds免电源节流.bat](../配置srcds免电源节流.bat) 一键放行指定 `srcds.exe` |
| **ASRD 100 tick 大尸潮服主** | 单包超过 `2400B` 后触发分片排队、100 tick 新旧分片互毁与客户端每帧仅收 1 片缺陷导致爆 ping 掉包；极少数外网 NAT 还会拦截超大直发包 | **大封包直发 + v1.6 自适应兜底**：内存放宽已连接玩家直发上限至 `60KB`（保持 A2S 走 `1200B`），并移除分片队列、在检测到个别外网玩家丢大包时仅对该玩家切无排队 `1200B` 安全分片快速拉回 |
| **ASRD + SourceMod 服主** | 安装 SourceMod `sdkhooks` 后，场上放置激光地雷等第 9 个实体监听器即触发跨堆 `0xC0000005` 炸服 | **`sdkhooks` 跨堆修复**：提前在引擎 `tier0` 内存管理器中为实体监听列表预分配 512 个槽位，兼容原版 `server.dll` 与代理模式 `_server_asrd.dll` |
| **ASRD 100 tick 多人服主** | 多人大尸潮单局帧快照数超过 `65,534` 后，切换地图立即触发 `CUtlRBTree overflow!` 炸服 | **切图快照池溢出修复**：接管切图清理帧快照内存池流程，解除原版 16 位红黑树 `65,534` 节点上限 |

---

## 核心功能

### 通用时钟解锁：零驱动全起源引擎兼容
- **仅对服务端进程生效**：只为 `srcds.exe` 申请 `0.5ms` 高精度时钟并定期重申防重置，不安装内核驱动、不修改 BCD 或全局注册表，关服即恢复系统默认节能状态。
- **突破 `Sleep(1)` 对齐上限**：可将核心模块中的 `Sleep(1)` 替换为高精度等待定时器（低 CPU 占用）或线程让出（`Sleep1TargetUs=0`，稳跑 **900–1000 SV**）。
- **单文件多引擎支持**：同一份静态编译 DLL 同时导出 `VSP002`（L4D1 / L4D2 / OrangeBox / Source 2013）与 `VSP003`（ASRD / Portal 2 / CS:GO），原版服务端及 Metamod / SourceMod 均可直接使用。

### ASRD 100 tick 网络优化：大封包直发与自适应兜底（v1.6）
- **大封包直发（`MaxDirectPacketSize`）**：在服务端内存将已连接玩家的直发封包上限放宽至 `60KB`（也支持 `1440B` 零 IPv4 分片安全 MTU 档位），彻底绕开原版 `1200B` 分片、`net_splitrate 2` 排队门槛与客户端每帧 1 片缺陷，同时保持 A2S 刷服查询走原版 `1200B` 分片。
- **解除分片排队（`DisableSplitQueue`）**：移除原版分片发送队列的延迟排队，需要分片时所有 `1200B` 分片按顺序连续发出，避免 100 tick 新旧分片互毁。
- **按玩家自适应兜底（`AdaptiveSplitFallback`）**：实时监测每位玩家的未确认封包数，链路正常时全员直发大包；一旦个别外网线路丢弃超大直发包，立刻仅对该玩家发送一次无排队 `1200B` 安全分片突发包快速恢复。

### ASRD 稳定性修复与自检编译套件
- **两项高发炸服修复**：内置 `FixSdkHooksEntityListeners`（根治放激光地雷等第 9 个实体监听器时的 `0xC0000005` 跨堆闪退）与 `FixPackedEntityPoolClear`（根治 100 tick 大尸潮切图 `CUtlRBTree overflow!`），在 L4D2 等其他游戏中默认关闭、互不干扰。
- **免节流工具与时钟自检**：附带 [配置srcds免电源节流.bat](../配置srcds免电源节流.bat)、`程序\SleepTest.exe` 不开服时钟精度自检工具，以及 ASRD 100 tick 带宽与大尸潮 AI 参考配置。
- **完整源码与独立测试包**：零外部运行库依赖，附带完整 C++ 源码、MSVC 一键编译脚本 `src\build.bat` 以及预开启全部 v1.6 新特性的 `v1.6/` 独立测试包。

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
   - **ASRD（100 tick 大尸潮）**：将 `v1.6/presets/reactivedrop/addons/`（已预开启 v1.6 无排队分片与自适应兜底）或 `presets/reactivedrop/addons/` 合并到服务端的 `reactivedrop/addons/`，并参考 `presets/reactivedrop/cfg/asrd_100tick_horde_sample.cfg` 调整 `server.cfg`。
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
├── presets/                                      # 开箱即用标准预设包（v1.6 DLL）
│   ├── left4dead2/addons/                        # L4D2 预设（VSP002，ASRD 专属补丁默认关闭）
│   │   ├── srcds_timer_unlock.vdf
│   │   └── srcds_timer_unlock/
│   │       ├── srcds_timer_unlock.dll
│   │       └── srcds_timer_unlock.ini
│   └── reactivedrop/                             # ASRD 标准预设（VSP003，大封包直发与崩溃修复）
│       ├── addons/
│       │   ├── srcds_timer_unlock.vdf
│       │   └── srcds_timer_unlock/
│       │       ├── srcds_timer_unlock.dll
│       │       └── srcds_timer_unlock.ini
│       └── cfg/
│           └── asrd_100tick_horde_sample.cfg     # ASRD 100 tick 带宽与大尸潮 AI 参考配置
├── v1.6/                                         # v1.6 独立测试包（ASRD 预设默认开启无排队分片与自适应兜底）
│   ├── presets/                                  # 独立 left4dead2 / reactivedrop 预设副本
│   ├── src/                                      # 独立源码与 build.bat（仅输出至 v1.6/presets/）
│   └── v1.6_测试说明.md                           # v1.6 独立测试对照说明
├── 程序/
│   └── SleepTest.exe                             # Sleep(1) 时钟精度自检工具（x86）
└── src/                                          # 完整 C++ 源码与编译脚本
    ├── srcds_timer_unlock.cpp                    # VSP002/003 插件源码（v1.6）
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

:: 仅重新编译 v1.6 独立测试包（输出至 v1.6\presets\，不覆盖根目录 presets\）
v1.6\src\build.bat
```
