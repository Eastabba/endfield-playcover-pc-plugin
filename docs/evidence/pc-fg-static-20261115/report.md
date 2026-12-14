# 终末地 PC 包 DLSS/FSR 帧生成静态对照报告

生成时间：2026-11-15T21:00:17+08:00  
分析对象：`<ENDFIELD_PC_DIR>`  
分析方式：只读静态检查；未启动 `Endfield.exe`、任何 Windows DLL/EXE 或 GUI，也未修改 PC 包体、游戏容器或 VFS。

## 结论摘要

1. **观察**：PC 包内同时存在完整随包的 NVIDIA DLSS Frame Generation（DLSS-G）运行组件：

   - `nvngx_dlssg.dll`，版本资源为 `NVIDIA DLSS-G MFGLW - DVS PRODUCTION`，版本 `310.5.2.0`，声明 GPU 架构 `NVSDK_NGX_GPU_Arch_Ada`。
   - `sl.dlss_g.dll` 及 Streamline `2.10.3.0` 组件。
   - `nvngx_dlssg.dll` 的导出表包含 D3D11、D3D12、Vulkan 和 CUDA 的 NGX feature 初始化、创建、评估、释放接口。

2. **观察与强推断**：游戏通过 Streamline 接入 DLSS-G。`UnityPlayer.dll` 没有静态导入 `sl.interposer.dll`，但包含动态加载 API 和 DLL 名称；Streamline 侧还暴露 `slInit`、`slSetFeatureLoaded`、`slIsFeatureSupported`、`slGetFeatureFunction`、`slSetTag`、`slEvaluateFeature`，以及 DLSS-G 专用的 `slDLSSGSetOptions`、`slDLSSGGetState`。因此“包内有 DLSS-G，并由引擎层准备了一条 Streamline 接入路径”证据充分；**运行时是否加载、支持、默认开启或实际启用仍未知**。

3. **观察**：没有发现独立命名的 FSR3/FidelityFX DLL。FSR3 upscaler、optical-flow、frame-interpolation 和相关清理 pass 的标签直接出现在 `UnityPlayer.dll`；`GameAssembly.dll` 对应的 `global-metadata.dat` 中还可看到独立的 `FSR3_FEATURE_NAME`、`FSR3FI_FEATURE_NAME`、`get_enableFSR3` 和 `get_fsr3FIEnable` 名称。

4. **推断**：这是“引擎内嵌 FSR3/FI 代码路径”，而不是由包内一个独立 AMD DLL 提供。静态标签证明相关代码和设置名进入包体，不能单独证明 FSR3 放大或 FSR3 帧插值在 PC 上可用、启用或达到可发布质量。

5. **可迁移原则**：游戏的世界颜色、HUDless 颜色、UI 颜色/alpha、深度、运动向量和呈现时序被拆成显式通道；UI 在插值帧之后重新合成；插值历史在异常或状态切换时清除；播放器根据真实 present 时间和 fence 管理 pacer，并具备临时关闭路径。这些原则可直接指导 MetalFX 插件，但不能照搬 NVIDIA/AMD API。

## 包体 inventory

对包体实际执行了只读扩展名遍历，结果如下：

| 扩展名 | 数量 |
|---|---:|
| `.dll` | 217 |
| `.exe` | 7 |
| `.json` | 23 |
| `.cfg` | 0 |
| `.ini` | 0 |

现有并行工作者生成的 [files.json](./files.json) 共 247 项，正好覆盖上述文件；其 SHA-256 为 `40845af3b827cbd3394839d84181d24e33a906a6b4360dbc9f0ba8451324c3b9`。本报告没有改写该文件，并在 `manifest.json` 中另行记录本次复核的候选和哈希。

文件名中与图形或低延迟相关的候选如下：

| 相对路径 | 大小 | 角色判定 | 判定等级 |
|---|---:|---|---|
| `nvngx_dlssg.dll` | 7,518,320 | NVIDIA DLSS-G/NGX 运行组件 | 观察 |
| `sl.dlss_g.dll` | 459,392 | Streamline DLSS-G 插件 | 观察 |
| `sl.interposer.dll` | 569,472 | Streamline 拦截与 API 转发层 | 观察 |
| `sl.common.dll` | 674,432 | `sl.dlss_g` 声明的必需公共插件 | 观察 |
| `sl.reflex.dll` | 198,784 | `sl.dlss_g` 声明的必需 Reflex 插件 | 观察 |
| `sl.dlss.dll` | 240,256 | Streamline DLSS 插件，不能据此认定 FG | 推断 |
| `nvngx_dlss.dll` | 54,779,504 | NVIDIA DLSS 超分组件，不是 FG 的直接证据 | 推断 |
| `nvngx_dlssd.dll` | 28,596,848 | NVIDIA DLSS-D/Ray Reconstruction 组件，不是 FG 的直接证据 | 推断 |
| `UnityPlayer.dll` | 35,273,688 | Unity 2021.3.34f5；含 Streamline 动态引用和 FSR3/FI 静态标签 | 观察 |
| `GameAssembly.dll` | 320,415,624 | IL2CPP 运行时代码与导出 API | 观察 |
| `EndfieldBase.dll` | 39,166,352 | 有界关键字检查未发现直接 DLSS/FSR/FG 标签；其 `FSR` 字节是无关字符串/数据命中 | 观察 |
| `HGP.dll` | 7,689,176 | 有界关键字检查未发现直接 DLSS/FSR/FG 标签 | 观察 |
| `NvLowLatencyVk.dll` | 57,840 | 可视为 NVIDIA Vulkan 低延迟候选，但文件名本身不能建立 FG 用途 | 未知 |

## PE 结构与可见接口

### NVIDIA DLSS-G

`nvngx_dlssg.dll` 是 PE32+ x64 文件，导入 4 个模块、130 个函数，导出 50 个函数。导出覆盖：

- `NVSDK_NGX_D3D11_*`
- `NVSDK_NGX_D3D12_*`
- `NVSDK_NGX_VULKAN_*`
- `NVSDK_NGX_CUDA_*`
- 通用的 API、版本、GPU 架构、设备参数和回调接口

这证明随包组件具备多个图形后端的 DLSS-G 接口面。它不能证明游戏实际选择哪个 RHI、驱动是否接受它、功能是否加载。

`sl.dlss_g.dll` 只有两个导出：`DllMain` 和 `slGetPluginFunction`。它的导入表包含 `LoadLibraryExW`、`GetProcAddress`、`FreeLibrary`，但不静态导入 `nvngx_dlssg.dll`；二进制中同时存在：

- 文件偏移 `0x4ebf8`：`nvngx_dlssg.dll`
- 文件偏移 `0x4d9c8`：`Error: missing or failed to load nvngx_dlss-g snippet`

由此可强推断，Streamline 插件在运行时动态加载 NGX snippet，并在失败时走错误/回退路径。

`sl.dlss_g.dll` 内嵌 manifest 的可见字段包括：

- `"name": "sl.dlss_g"`
- `"required_plugins": ["sl.common", "sl.reflex"]`
- `"incompatible_plugins": ["sl.debug", "sl.latewarp"]`
- `"rhi": ["d3d12", "vk"]`
- DXGI `Present`、`Present1` hook
- Vulkan `Present`、swapchain 创建/销毁、image 获取和 present 相关 hook

manifest 支持 D3D12/Vulkan 是插件能力描述；游戏的实际后端和启用状态仍未知。

`sl.interposer.dll` 是 PE32+ x64，导出 262 个符号。关键导出包括：

- `slInit`、`slShutdown`
- `slSetFeatureLoaded`、`slIsFeatureLoaded`
- `slIsFeatureSupported`、`slGetFeatureRequirements`
- `slGetFeatureFunction`、`slEvaluateFeature`
- `slSetTag`、`slSetTagForFrame`、`slSetConstants`
- `CreateDXGIFactory`、`CreateDXGIFactory1`、`CreateDXGIFactory2`
- `D3D11CreateDevice`、`D3D11CreateDeviceAndSwapChain`、`D3D12CreateDevice`
- `vkCreateInstance`、`vkCreateDevice`、`vkCreateSwapchainKHR`、`vkAcquireNextImageKHR`、`vkQueuePresentKHR`

这些对象共同证明包内存在完整的 Streamline 拦截层和 DLSS-G 插件路径。

### Unity 与游戏层接口

`UnityPlayer.dll` 是 Unity `2021.3.34f5` 播放器，PE32+ x64，导出 `UnityMain`。其静态导入表有 19 个模块和 529 个函数，但没有静态导入任何 `sl.*` DLL；同时导入 `LoadLibraryA`、`LoadLibraryW`、`LoadLibraryExW`、`GetProcAddress` 和 `FreeLibrary`。

以下可见字符串把 UnityPlayer 与 Streamline/DLSS-G 连接起来：

| 文件偏移 | 字符串 | 意义 |
|---|---|---|
| `0x1a11be8` | `sl.interposer.dll` | Streamline interposer 以运行时模块名出现 |
| `0x1b3dd58` | `slDLSSGSetOptions` | 设置 DLSS-G 选项的入口名 |
| `0x1b3dd70` | `slDLSSGGetState` | 查询 DLSS-G 状态的入口名 |
| `0x1b1b3c8` | `IsStreamlineDLSSGSupported` | 支持性查询名 |
| `0x1b1b4d0` | `GetStreamlineDLSSGFrameTiming` | 帧时序查询名 |
| `0x1b1b420` | `IsStreamlineDLSSGVsyncSupported` | VSync 与 DLSS-G 交互查询名 |

这说明 Unity 播放器带有显式 DLSS-G 设置、状态和 timing API 路径。动态加载方式也意味着仅凭静态导入表无法判定模块在本次运行中是否成功加载。

`global-metadata.dat` 被 REA 识别出 metadata magic `0xFAB11BAF`、版本 `29`。REA 的完整结构化解析因 `stringLiterals starts at 272, not immediately after the 256-byte header` 失败；以下结果来自有界原始字节搜索，因此只证明字符串存在，不证明其所属 class、方法或调用链：

| 偏移 | 可见名称 |
|---|---|
| `0xd33607` | `get_dlssGMode` |
| `0xd33615` | `get_dlssGGenFrames` |
| `0x10e75f0` | `HGCPPDLSSUtil` |
| `0x10e760b` | `SetStreamlineDLSSGMode` |
| `0x10c23dd` | `HGDLSSUtil` |
| `0xd34c84` | `DLSSG_FEATURE_NAME` |
| `0xd1899c` | `ShouldDisableFrameGenTemporarily` |
| `0xd1994a` | `m_DisableFrameGenTemporarily` |

## FSR3 静态实现

包中没有文件名命中 `fsr`、`fidelityfx` 的独立 DLL。与 FSR3 相关的直接证据位于：

- `UnityPlayer.dll`
- `GameAssembly.dll`
- `global-metadata.dat`

`UnityPlayer.dll` 中可看到独立的 FSR3 upscaler、optical flow 和 frame interpolation pass，包括：

- `0x1b4eec8`：`FSR3 Upscale`
- `0x1b4eed8`：`FSR3 ComposeUI Real`
- `0x1b4eef0`：`FSR3 Compose UI Interpolate`
- `0x1ca9160`：`FSR3 OF Generate Optical Flow Input Pyramid`
- `0x1ca94b8`：`FSR3 FI frame interpolation`
- `FFX_FRAMEINTERPOLATION_OPTION_LOW_RES_MOTION_VECTORS`

metadata 中还有互相独立的名称：

- `0xd34c97`：`FSR3_FEATURE_NAME`
- `0xd34ca9`：`FSR3FI_FEATURE_NAME`
- `0xd18e53`：`get_enableFSR3`
- `0xd3373d`：`get_fsr3FIEnable`
- `0x10e6489`：`HGFSR3Util`
- `0x10e7d20`：`HGCPPFrameInterpolatorUtil`

因此，“PC 引擎代码中包含 FSR3 超分/光流/帧插值相关实现和独立开关名称”是有证据的观察。“FSR3 FI 在 PC 上已经启用”没有证据，必须留作未知。尤其不能把 `enableFSR3` 直接等同于 FSR3 帧生成，因为 metadata 同时区分 `FSR3_FEATURE_NAME` 与 `FSR3FI_FEATURE_NAME`。

## UI separation

DLSS-G 插件把世界颜色和 UI/HUD 分开描述：

- `0x4c278`：`kBufferTypeHUDLessColor`
- `0x4c530`：`kBufferTypeUIColorAndAlpha`
- `0x4d4f0`：`UI buffer extent does not match color buffer size (...) ... UI buffer will be ignored`
- `0x4d600`：`HUD-less buffer extent does not match color buffer size (...) ... UI buffer will be ignored`

FSR3 路径也有：

- `FSR3 ComposeUI Real`
- `FSR3 Compose UI Interpolate`
- `FrameInterpolationWorldUIPass`

metadata 可见 `get_hasWorldUIAfterFrameInterpolation`、`frameInterpolationPause`、`DLSSFrameInterpolationUIHintAlpha`/阈值一类设置名称。

**推断**：游戏渲染路径需要世界颜色、HUDless 颜色、UI 颜色/alpha、深度和运动信息，并将 UI 放在插帧输出之后合成。尺寸必须与目标 color buffer 一致；不一致时宁可忽略 UI mask，也不能把错误尺寸的 mask 送入插值。

对 MetalFX 插件而言，可迁移的是数据契约和生命周期：世界 pass 与 UI pass 分离、显式 mask、尺寸变化时更新资源、UI 在插值后合成。不能据此推断 MetalFX 接受与 NVIDIA/AMD 完全相同的 buffer 集合。

## Pacing 与呈现时序

`sl.dlss_g.dll` 的直接字符串显示 DLSS-G 侧具备：

- `0x4ba58`：`DLFGPresentFence`
- `0x4bb70`：`CPU pacer is skipping the frame (...) because of timeout`
- `0x4bc70`：`Pacer flush has timed out`
- `0x4d9c8` 附近：动态加载失败信息；pacer/DLFG/app thread 的帧号比较位于 `0x4bbe0` 和 `0x4da10`
- `0x4db70`：`sl.dlssg.present.real`
- `0x4db88`：`sl.dlssg.present.interpolated`
- `0x4da10` 附近：presenting thread 信息

**推断**：正确的 pacing 依据应是实际 present/drawable 时间、真实与插值帧计数以及 GPU/呈现 fence；不能用固定 2x/3x 倍率假设输出始终按时。超时、队列排空失败或应用线程与生成线程跨帧过多时，需要跳过工作并可观测地降级。

MetalFX 对接应至少记录：

- 输入帧 ID 和实际 presented time
- 真实帧、插值帧、丢弃帧计数
- 相机/场景历史 token
- drawable 获取、命令提交和 present 的 fence 关系
- 超时、丢帧和设备重建后的恢复路径

## History reset、菜单与临时关闭

DLSS-G 侧存在显式 reset/菜单状态：

- `0x50c88`：`DLSSG.NotRenderingGameFrames`
- `0x50ca8`：`DLSSG.MenuDetectionEnabled`
- `0x50cc8`：`DLSSG.Reset`
- `0x50d48`：`DLSSG.AutomodeOverrideReset`

FSR3 侧存在多类历史清理 pass/标签：

- `FSR3 clear Prev Luminance`
- `FSR3 clear Prev Accumulation`
- `FSR3 clear Temporal Luma`
- `FSR3 clear reconstructed previous nearest depth`
- optical-flow 侧的 input/SCD/history clear

metadata 中还有 `RequestDisableFrameGenTemporarily`、`ShouldDisableFrameGenTemporarily` 和 `m_DisableFrameGenTemporarily`。这把“菜单、非游戏帧、瞬时状态切换、分辨率或历史失效”作为需要停用或清历史的场景纳入了设计线索。

**推断**：MetalFX 插件需要把历史有效性与场景/相机/分辨率/drawable 连续性绑定。一旦出现 UI-only 菜单、加载、过场、瞬移、相机切换、历史 buffer 丢失或提交失败，应暂停插值或清空历史；恢复时必须等待有效的新输入，而不是继续使用旧帧。

## PC 配置可见性

`Endfield_Data/boot_hgjs.json` 中的帧生成相关内容是 Android 条件配置：

- 第 20-27 行：`FramePacing_Bugfix`，`Platform: Android`
- 第 37-45 行：`android_framegen_bugfix`
- 第 46-54 行：Qualcomm AFME 初始化
- 第 55-62 行：MediaTek MFRC 初始化

这些配置不能推出 PC 已启用移动 GPU 帧生成。`Endfield_Data/ScriptingAssemblies.json` 包含 `UnityEngine.StreamLineModule.dll`，支持 Streamline 模块存在于 Unity 程序集清单中，但也不是“本次运行已加载”的证明。

对包内全部 23 个 JSON 做了有界关键字搜索；除上述 Android 配置、程序集清单和单行编码式 `index_main.json` 的不可解释误命中外，没有发现可直接证明 PC DLSS-G 或 FSR3 FI 默认开启的明文配置。

## 可迁移到当前 MetalFX 插件的集成原则

1. 把世界渲染与 UI 明确分层。为插件维护 HUDless/world color、depth、motion vectors、UI color/alpha 或 mask，并在插值输出后重新合成 UI。

2. 把 extent、格式、颜色空间和 drawable 代次作为每帧契约验证。尺寸不一致的 UI/HUDless 输入应被明确拒绝或降级，不能静默混用。

3. 使用真实 drawable/present 时序驱动 pacing。把输入 ID、相机历史、真实/插值帧计数和 fence 记录在同一帧上下文，便于定位卡顿、重复帧和延迟增长。

4. 把“支持”“已加载”“已启用”“本帧提交成功”分成独立状态。UI 存在不能证明默认开启；API 调用成功也不能证明用户看到了有效插值帧。

5. 在菜单、过场、加载、UI-only 帧、相机跳变、分辨率/drawable 变化、设备丢失和动作/过场切换时暂停或清历史。

6. 设计显式临时关闭和故障回退路径。生成 DLL 缺失、snippet 加载失败、输入无效、pacer 超时或 present fence 异常时，应回退到真实帧链路并保留诊断计数。

7. 分别建模 upscaler 与 frame interpolation 开关。PC 包中的 FSR3 名称已经区分 `FSR3_FEATURE_NAME` 和 `FSR3FI_FEATURE_NAME`，不能用一个布尔值混同超分与插帧。

## 仍需的运行证据

以下问题只能通过用户授权的运行时观测回答，本次没有启动 Windows 二进制：

- PC 实际使用 D3D11、D3D12 还是 Vulkan；Streamline interposer 是否成功加载。
- `nvngx_dlssg.dll` 和 `sl.dlss_g.dll` 是否实际加载，版本检查是否通过。
- DLSS-G 的模式、质量、1x/2x/3x、默认值和菜单可见性；FSR3 upscaler 与 FSR3 FI 是否分别启用。
- HUDless、UI color/alpha、depth、motion 的格式、尺寸、数值范围、颜色空间和有效帧比例。
- 实际 present time、真实/插值帧计数、pacer 超时、丢弃帧、输入延迟和 VRR/VSync 行为。
- 菜单、过场、加载、UI-only 帧、分辨率变化、动态分辨率、窗口变化、设备恢复时的 reset 与暂停路径。
- DLSS-G/FSR3 FI 的输出质量、UI 鬼影、边缘破损、闪烁、颜色/alpha 错误和失败回退。
- 游戏设置变化是否持久化，且是否在后续启动中真正改变运行时 feature state。

## 证据索引与限制

- 机器可读候选清单：[manifest.json](./manifest.json)
- 逐项 offset、PE 和配置证据：[evidence.json](./evidence.json)
- 原始扩展名清单：[files.json](./files.json)

所有二进制 offset 均为**文件内从 0 开始的字节偏移**，不是虚拟地址。字符串存在只证明对应字节进入该版本文件；没有控制流证据时，不把字符串扩展为“本运行时已执行”。PE 导出/导入表也不证明 DLL 在本会话中实际加载。

REA 已返回并保留的关键 Evidence ID：

| 对象 | 操作 | Evidence ID |
|---|---|---|
| `nvngx_dlssg.dll` | exports | `ev_ab442ee7f416a03dfb27f01189e55cee414cb8d9c834f152ea8d4849e0f8dab5` |
| `nvngx_dlssg.dll` | imports | `ev_8bbd1f787a7ee66a6919a2c03ae5c8150f3111a445406e6193e11b4fd567e2ea` |
| `sl.dlss_g.dll` | exports | `ev_e6a5447a315c46919b454ebc79c9953564107598325c270e21f70d2fbd2206fd` |
| `sl.dlss_g.dll` | imports | `ev_ba3b1ff2dc83b26943542e5089134e2fa600bb6d915394efdab175c21d895688` |
| `sl.interposer.dll` | exports | `ev_c4c1c6856a50070feab41b0bc217953d70f9d7af4942a138af0b55a7afd0e70e` |
| `GameAssembly.dll` | exports | `ev_928e110cf6ef9fd29d19e967b387d884338e792784b3e954d92d3d55bdec56d1` |
| `global-metadata.dat` | metadata 解析尝试 | `ev_1e9bcde371c0fda038e9520d3e52bfe260887620a9104254fd9637c9ee21b292`（失败） |

