# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](../../LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#系统要求与开发环境)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#系统要求与开发环境)

[English](../../README.md) | **简体中文** | [繁體中文](./README.zh-TW.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Português (Brasil)](./README.pt-BR.md) | [Français](./README.fr.md) | [Deutsch](./README.de.md) | [Русский](./README.ru.md) | [Italiano](./README.it.md) | [Bahasa Indonesia](./README.id.md) | [ไทย](./README.th.md) | [Tiếng Việt](./README.vi.md)

> [!WARNING]
> **不保证不会封号：** 本插件通过运行时注入并修改游戏渲染、设置与输入行为工作，**不保证不会触发反作弊、封号或任何形式的账号处罚**。使用前请充分评估风险，一切后果由使用者自行承担。

> [!NOTE]
> **项目收尾说明：** 随着官方原生 macOS 版《明日方舟：终末地》即将推出，本 PlayCover Mac Catalyst 增强插件已进入**功能完结与归档维护阶段**（最终适配并验证于终末地 iOS 1.7.2）。仓库将继续保留作为完整技术参考与 PlayCover 可用版本。

面向 Apple Silicon Mac + PlayCover 运行《明日方舟：终末地》iOS 国际服（`com.gryphline.endfield.ios`）的 Mac Catalyst 增强插件，将 **PC 级画质、C++ MetalFX Temporal / Spatial 超分、MetalFX 帧生成、硬件光线追踪与光追角色覆雪兼容、DualSense 完整震动/扳机/音频体感、原生 PC 设置菜单与桌面键鼠体验** 带到 iOS 客户端。

---

## 相比原版 iOS 带来了哪些提升

在 PlayCover 上直接运行原版 iOS 客户端时，画面分辨率、模型精度、视距阴影、帧率与手柄/键鼠支持均受限于移动端规格。本插件解锁了引擎高阶渲染路径并移植了核心 PC 特性：

| 类别 | PlayCover 原版 iOS | 安装本插件后 |
|---|---|---|
| **帧率与节拍控制** | 移动端上限（30 / 60 FPS） | **30 / 60 / 90 / 120 FPS** 档位（1–240 可调）、**ProMotion 绝对截止时刻节拍器**（消除锁 60 触发 48Hz/40Hz 掉档）、后台持续运行与失焦限帧 |
| **分辨率与渲染精度** | 移动端分辨率限制与动态降分辨率 | **原生 Retina 高分直出**（如 `3024×1898`）+ **120% 超采样**、**9 档渲染倍率（`50%–100%`）**，锁定禁止动态降分 |
| **超分与锐化** | 基础移动端路径 | **C++ MetalFX Temporal Graft**（原生 OnePassDeferred 接入 + **FidelityFX RCAS** 色调映射后锐化）与 **MetalFX Spatial** |
| **帧生成** | iOS 端不可用 | **MetalFX 帧生成（MetalFG，60→120 Hz）** — 关联 Temporal+FG Scaler、零拷贝颜色/运动矢量交接、过载保护与低延迟节拍控制（macOS 27+，终末地 1.7.2） |
| **光线追踪与覆雪** | 默认关闭且存在 MSL 2.3 报错；开光追后角色覆雪错位 | **Apple Silicon 硬件 Metal 光追**（`metal-allow-ray-tracing=1` + MSL 2.3 → 2.4 自动升级）+ **角色覆雪 V3 光追双顶点流**（零拷贝 `HGMeshSkinning.compute` Bind-Pose 桥接） |
| **模型、LOD 与体积雾** | 激进移动端降模与远景消失 | **角色/怪物 Actor LOD0**（含材质/眉部升级）、**PC Scene LOD**（最高极高档）、远景流送半径扩展（最高 512 米）、PC 体积雾与 **无损 `4×4×4` Threadgroup 优化**（`MTLB_04766`） |
| **阴影与光照效果** | 移动端短阴影距离 | **CSM 2048 / 4096 高清级联阴影**（最远 240 米）、**GTAO**、**接触阴影**、PC **角色积雪**纹理与双流 Metal 着色器 |
| **贴图与地形流送** | 移动端 Mip 限制与慢速流送 | 全 Mip 高清贴图（`masterTextureLimit=0`、2048+ MB 预算、各向异性过滤）+ **地形虚拟纹理（VT）流送加速** |
| **游戏内设置菜单** | 仅限移动端选项 | 原生注入 **Steam PC 同款画质菜单与 48 项键位绑定**，实时同步游戏内全部 **14 种语言** |
| **DualSense 手柄** | 仅基础按键与简单震动 | **PC Wwise 4 声道 USB 触觉体感**、**手柄扬声器**、**PC 自适应扳机**、灯条/指示灯、触控板、IMU 与 PS5 图标 |
| **键鼠与性能诊断** | 触控鼠标偏移与原生生态缺失 | **PC 样式自定义光标**、Catalyst 桌面键鼠桥接、输入缩放守卫、**零开销生产态探针关闭路径**、可选 **同帧管线 Timeline** 与 **逐 Pass 硬件 GPU 剖析器**、**Discord 状态** 与 **SwiftUI 启动器** |

---

## 推荐画质设置

- **MetalFX Temporal（M3/M4 Pro 及以上推荐）**：开启 **MetalFX Temporal** + **`75%`（`2268×1424 → 3024×1898`）** 或 **`67%`** 渲染倍率，同时开启硬件光追、角色覆雪 V3、完整体积雾（`4×4×4` 优化）与 PC 极高 LOD。
- **MetalFX 帧生成（可选，需 macOS 27+）**：与 MetalFX Temporal 零拷贝联动（目标 `60→120 Hz`）。在作者 M4 Pro 48 GB 测试机（`3024×1898` 原生输出、75% Temporal、完整光追+体积雾+覆雪 V3+极高 LOD）实测参考：
  - 重载体积雾与覆雪（`map02_lv009`）：**原生 ~86.6 FPS → 开启 FG ~113.1 FPS**
  - 重载光追（`indie_dg005`）：**原生 ~71.0–76.1 FPS → 开启 FG ~94.2–100.2 FPS**
- **MetalFX Spatial（轻量 / 旧版 macOS 备选）**：若追求更低 GPU 负载或未开启 macOS 27+ 帧生成，MacBook 内置屏幕下使用 **MetalFX Spatial（120% 分辨率 + 75% Spatial 档位）** 清晰度表现依然出色。

---

## 系统要求与开发环境

- **Apple Silicon Mac**（M1 / M2 / M3 / M4 系列）
- **macOS 14+**（推荐使用最新 macOS 与 Xcode SDK 以获得完整 Metal 4 / MetalFX 支持）
- **Xcode Command Line Tools**（`xcrun`、`clang++`、`codesign`）与 **Python 3**
- **PlayCover** 且已安装《明日方舟：终末地》iOS 国际服（`com.gryphline.endfield.ios`）
- **项目开发与实测环境**：本项目全程在 **MacBook Pro M4 Pro（满血版）+ 48 GB 统一内存** 环境下制作与验证；其他芯片或较小内存机型建议按需适当降低分辨率倍率、阴影档位或远景流送半径。

---

## 下载源码并编译 `.dylib`（可复制终端指令）

> **重要提示**：安装或修改配置前请**完全退出游戏**；每次启动请始终通过 **PlayCover 界面** 打开，切勿直接使用 `open` 启动 `.app` 包。

### 1. 下载原项目并编译出 `.dylib`

打开「终端」，直接复制执行以下命令即可下载源码并编译出已签名的 Mac Catalyst `.dylib`：

```bash
# 1. 安装 Xcode 命令行工具（如已安装可自动跳过）
xcode-select --install 2>/dev/null || true

# 2. 下载原项目源码
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. 编译主插件 .dylib（以及可选的伴随输入缩放守卫 .dylib）
./build.sh
./build-resolution-guard.sh

# 4. 查看根目录生成的 .dylib 产物
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **说明**：直接从 GitHub 克隆源码（不含本地 1.9 GB 可选 PC 贴图包 `UFRPCTextures.part00..07.bin`）时，`./build.sh` 会自动以标准轻量模式编译出约 55 MB、全核心功能可用的 `libUnityFPSResolutionUnlocker.dylib`。若在根目录放置了全套 8 个可选贴图分片，`./build.sh` 会自动打包进去。

### 2. 安装到 PlayCover

```bash
# 请先完全退出游戏再执行安装
./install.sh
./install-resolution-guard.sh
```

`install.sh` 会校验构建清单和代码签名，自动将旧插件备份到 `.ufr-backups/`，并原子安装 `libUnityFPSResolutionUnlocker.dylib` 到 PlayCover 的 `UserPlugins` 目录（自动保留已有的旧版 `libUnityDesktopMode.dylib`）。

### 3. 选择配置预设（可选）

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

[`configs/`](../../configs/) 中的常用预设：
- `configs/max-quality.json` — 推荐日常高画质档（120 FPS、零开销生产态 Metal Hook、C++ MetalFX Temporal Graft、体积雾 `4×4×4` 优化、角色覆雪 V3 光追双流、ProMotion 节拍器、Actor LOD0、Scene LOD、远景流送、CSM 阴影、GTAO、接触阴影、DualSense）。
- `configs/stable-core.json` — 保守高稳定基线档。
- `configs/metal-rt-performance.json` — 硬件 Metal 光追性能档。
- `configs/observe.json` — 只读诊断基线（不改写任何画面或帧率设置）。

### 4. 开启硬件 Metal 光线追踪（可选）

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# 恢复安装前的 boot.config 与光追设置：
./metal-rt.sh restore
```

### 5. 构建原生 macOS 启动器（可选）

```bash
./build-launcher.sh
```

生成本地签名的 `UFR Launcher.app`，无需手改 JSON 即可调整前台/后台帧率、MetalFX 与帧生成开关，并实时查看运行状态。

---

## 已知限制与安全提示

- **MetalFX 帧生成（MetalFG）**：依赖 macOS 27+ MetalFX 帧插值 API。在 M4 Pro 原生 `3024×1898` 下 FI 与呈现本身消耗约 6.4–6.8 ms GPU 预算，75% 倍率极端光追场景仍受 GPU 吞吐制约而低于 120 FPS。低延迟调优开关（`UFR_FG_PACER_LEAD=1.0`、`UFR_FG_INFLIGHT_MODE=1`）以及 `90 FPS` 锁帧与 ProMotion 绝对节拍器（`UFR_PACED_FPS_LIMITER=1`）均已实现并通过真机 Metal 单元测试（临近原生 macOS 版推出已收尾封板，未再继续做长周期 A/B 调参）。
- **已证伪/关闭的实验项（默认关闭）**：TLAS Refit（`UFR_RT_TLAS_REFIT=0`）与 `useResources:` 去重（`UFR_RT_USERESOURCES_DEDUP=0`）经 12.7 万帧实机诊断与 A/B/A 消融证实受 Unity Heap 复用限制或无净收益，默认关闭保留代码作研究归档。
- **内置键鼠支持（独立可用 / 自动兼容旧插件）**：`libUnityFPSResolutionUnlocker.dylib` 已完整内置 Mac Catalyst 键鼠桥接（`UFR_DESKTOP=1`，含 Unity New Input System、Legacy `Input`/`Cursor`、`GCMouse`/`GCKeyboard`、触控板与鼠标滚轮、指针锁定及 `Beyond.DeviceInfo` PC 模式切换），**无需依赖外部 `libUnityDesktopMode.dylib`**。若 `UserPlugins/` 中保留了旧版 `libUnityDesktopMode.dylib`，本插件会自动退让输入控制权避免冲突。
- **SSR（屏幕空间反射）默认关闭（`UFR_SSR=0`）**：在 Mac Catalyst 环境下开启会导致切换/退出场景时延迟闪退。
- **可选 PC 贴图包（`UFRPCTextures.part*.bin`）**：因单文件超出 GitHub 限制未纳入仓库，本地构建方式与校验和请见 [docs/artifacts.md](../artifacts.md)。
- **DualSense 音频体感与手柄扬声器**：需通过 USB 4 声道连接；蓝牙音频体感与 DualSense Edge 暂未实机验收。
- **游戏版本更新**：客户端更新可能会覆盖 `Data/boot.config`，更新后请重新执行 `./metal-rt.sh status` 核对。

---

## 文档与社区

- **[技术参考手册（英文）](../TECHNICAL_REFERENCE.md)** — 完整环境变量表、MetalFX/光追诊断、DualSense Wwise 原理、贴图 Mip 控制、GPU 抓帧与测试命令。
- **[更新日志](../../CHANGELOG.md)** — 版本与功能演进记录。
- **[贡献指南](../../CONTRIBUTING.md)** — 本地构建测试、英文注释规范与仓库安全守则。
- **[安全策略](../../SECURITY.md)** — 作用边界与漏洞反馈渠道。

---

## 开源协议与免责声明

本项目基于 **[GNU General Public License v3.0](../../LICENSE)** 开源。

本项目为非官方独立开源项目，与鹰角网络（Hypergryph）、Gryphline 或 Apple 无任何关联。**本插件不保证不会封号或引发账号处罚**，对游戏运行时的修改存在固有风险，使用风险完全由使用者自行承担。
