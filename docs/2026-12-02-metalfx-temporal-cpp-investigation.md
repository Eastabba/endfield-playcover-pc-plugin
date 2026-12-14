# Endfield iOS 1.7.2 原生 TAAU 与 MetalFX Temporal 调查

## 决策

当前 C++ Deferred 场景入口直接构造原生 TAAU 的 Dilation、Mask Dilation 和 Resolve Pass。MetalFX Temporal 的 scaler 工厂和 GPU 编码器也在包内，已确认的调用者来自托管 RenderGraph 及 Unity 通用命令执行器。C++ 场景请求有 `enableTAAU` 和 `enableDLSS`，没有对应的 MetalFX Temporal 字段。现有证据不足以支持 3A 的单字段解锁。关闭 C++ 会切换整条渲染路径，涉及 RenderGraph、相机历史、着色器和合成行为。

3B Phase 1A 已经在 Apple M4 Pro 真 GPU 上完成离线契约验证。Phase 1B 已经确认默认 C++ Deferred 没有走游戏自有 Temporal 工厂和编码器。要把验证推进到游戏内 graft，仍需在同一相机、同一 command buffer 中证明低分辨率场景颜色、运动矢量、深度和实际投影 jitter 的语义与生命周期，并把 Temporal 输出接回原有消费方。现有 Spatial 和帧插值代码提供部分资源管理与采集基础。

## 输入与覆盖

- iOS `UnityFramework` SHA-256 为 `eb5c92fa5f638e63d37295d08a0583f32d6c29d50172574de786160edcea806c`。metadata SHA-256 为 `3de06a6ee4f48cd920f2dd617f6a7ebb4755ba5308d9ad592b328a06c52def44`，与[原审计](2026-12-02-aa-and-renderpath-temporal-audit.md#审计输入)一致。
- 使用只读 Mach-O 文件映射、`LC_FUNCTION_STARTS`、IL2CPP 模块方法表、字段偏移表及 Capstone。下文地址为镜像相对虚拟地址。对 `__text` 中的 ARM64 直接 `B/BL` 解析目标地址，并按函数边界建立调用图。原生 `0x10a36178` 直接可达 4,422 个函数起点。另手工解开三条 icall 注册、C++ render handle 和 ObjC selector。
- PC 侧沿用[原审计](2026-12-02-aa-and-renderpath-temporal-audit.md#路径选择与-pc-对照)的 PE 证据。独立复扫 `0x18c04f844..0x18c051458` 得到 138 条 call，其中 134 条直接、4 条间接。直接目标命中 `0x18c04feeb → 0x18c00ed18` 的 TAAU，未命中 Temporal、Spatial 或 `BlitMotionVector`。
- 独立复核使用 `dyld_info -fixups` 核实指针。`0x14b7c7e0 → 0xb32cd1c` 指向托管 Temporal 回调，`0x147f5320 → 0xffc07c8` 指向 Metal 命令后端处理函数。REA metadata 提供方拒绝该扩展 v29 布局，原因是 string literals 从 272 字节开始，提供方预期 256 字节。iOS 返回的失败记录为 `ev_55887f270fe049d8f485e61f066fd61ad453fbd4e71e5d3445cf9b7257bf2f15`。
- 直接调用图没有覆盖所有虚调用、命令回放、运行期补丁或可写函数指针。测试期间仅只读读取现有状态文件，GPU 行为不以反汇编推定。

## C++ 分流与原生请求

| 地址 | 观察 |
|---|---|
| `0xb294244 → 0xe8aace8` | `HGRenderPipeline.Render` 调用 `HGGraphicsUtils.get_enableCppRenderPath`，在 `0xb294248` 把结果写到 `m_RenderGraph+0xf0`。字段表确认 `HGRenderPipeline+0x150=m_RenderGraph`、`HGRenderGraph+0xf0=<enableCppRenderPath>k__BackingField`。 |
| `0xfb28768 → 0xfb1f610 → 0x1054c020` | 上述 icall 的原生注册和 getter，最终由 `0x1054c024` 读取 `0x1562b369`。包内初值为 1。 |
| `0x1054c084–0x1054c15c` | 初始化器解析启动键 `cppRenderPath`（字符串 `0x1368894f`）；存在时比较值与 `0`（`0x135a96f3`），在 `0x1054c15c` 写回同一个原生字节。 |
| `0xb294274–0xb294298` | 资源字段 `HGRenderPipelineAsset+0x93=enableSimpleUIRenderPath` 参与另一位 `m_RenderGraph+0xf1`，负责 SimpleUI，Deferred 分流检查的是 `+0xf0`。 |
| `0xb295bf4 → 0xb29ceb8` | `Render` 调用 `ExecuteRenderRequest`。后者在 `0xb29cf14–0xb29cf1c` 检查图对象 `+0xf0 == 1`。命中后 `0xb29cf4c` 尾调用 `ExecuteRenderRequestCPP 0xb29d2e4`，否则继续托管调度。 |
| `0xb2a4440 → 0xe8a4ed4` | C++ 分支把 `HGRenderPathParamsCPP*`、before-culling 结构及 Unity 指针交给 `HGRenderGraphCPP.HGRenderPath_Render`。注册常量位于 `0x13628fcb`，`0xfb490e4` 注册原生目标 `0xfb48fb0`。 |
| `0xfb48fb0 → 0x10a359ec` | 原生包装从 handle 的 `+0x10` 取渲染函数指针。Deferred 类型 3 的创建函数 `0x10a358b0` 在 `0x10a359a4` 写入 `0x10a36178`，后者在 `0x10a36508` 调用原生场景实现 `0x10a16050`。 |

`HGRenderPathParamsCPP` 的值类型字段表偏移含 `0x10` IL2CPP 装箱头。在裸指针结构中，`enableTAAU` 是 `+0x38`，`enableDLSS` 是 `+0x3a`，`sceneRTSize`、`taauRTSize` 和 `finalRTSize` 分别是 `+0xd8/+0xe8/+0xf0`。`0xb29f0b8` 调用 `HGCamera.get_enableTAAU`，紧接的 `0xb29f0bc` 写入 `+0x38`。`0xb29d980` 的 `AA==2` 比较参与另一组 TAAU 相关数据，后面还有帧设置和相机类型条件。现有字段和本分支都没有将 `AA=8` 传给原生 Temporal 构造器的选择位。

## 原生 TAAU 的低分辨率输入

1. `HGCamera.SetRenderingScale 0xb2d0e98` 经 `0xb2d0f00` 把参数传给当前管线的 `settings+0x440` 参数容器，随后调用 `SettingParameterBase.MarkFeatureDirty`。 `HGUtils.GetRenderingScale 0xb393160` 在 `0xb393208–0xb393218` 从同一容器读回。其基于系统高和方向的重映射在大于 1080 时返回原比例。1080 高度下的线性部分等价于 `1080 × scale`，随后做偶数像素对齐。
2. `HGUtilsCpp.ConvertSettingParamsToCpp` 在 `0xb395e8c–0xb395e90` 将解析比例写入 C++ 设置块 `+0x1ac`。原生 render request 同时携带独立的场景、TAAU 和最终尺寸。`0x10a2fdbc` 读取 `enableTAAU` 并经过场景条件，在 `0x10a2fde8–0x10a2fdf4` 传入独立的场景与 TAAU 尺寸，`0x10a2fe34` 调 `0x109bec14`。
3. `0x109bec50–0x109bec70` 计算两轴输入与输出尺寸比，`0x109bed34` 测试 TAAU 启用标志，`0x109bed54` 调原生构造函数 `0x109beb24`。后者从 `0x109bebbc/+0x20/+0x40` 分别调用 `0x109bd4e0`、`0x109bdd08`、`0x109be158`，其原生标签分别是 `TAAU Dilation Pass CPP`、`TAAU Mask Dilation Pass CPP`、`TAAU Resolve Pass CPP`。托管分支独立走 `0xb3826d0 → 0xb33e0dc → 0xb33e1f4`，后者读参数偏移 `+0x60` 并调用 `set_taauScaleFactor`。
4. C++ 准备请求期间在 `0xb29d924` 调用 `HGCamera.UpdateShaderVariablesGlobalCB 0xb2d7614`。这个调用点覆盖当前 C++ 路径，插件可在原函数生成常量前写入完整 `log2(scale)`。请求的其他参数也有引擎自己的 bias 计算，不能以插件写入的 CB 值替代对各个实际 GPU 消费方的观测。

这些路径证明该包体的 TAAU 构造允许不同输入和输出尺寸，且 AA 2 会传入正确选择位。当前 PID 67977 的存量状态仍是旧版本插件，读到 AA 2、设置比例 1.2、Scene/TAAU/Final 三个尺寸均为 `3024×1898`。75% 以下的当前游戏画面、GPU 资源大小和跨屏操作仍需在授权的运行时窗口验收。

## MetalFX Temporal 创建与编码

**工厂。** 托管 `0xb38026c` 在 `0xb3804e8` 直接调用 Phase2。Phase2 在 `0xb3827b0` 生成 Temporal 所需的运动矢量纹理，在 `0xb38292c` 调 Temporal 构造器 `0xb32c588`。构造器在 `0xb32c7d0/0xb32c814` 调工厂 `0xe8ab264`。工厂经 icall 注册 `0xfb28858` 进入 `0xfb1f82c → 0x106aa1a8`。唯一识别出的直接分支 `0x106aa260` 进入 `0x10bb0184`。其中 `0x10bb01e8` 开始加载描述符的类引用并初始化描述符，`0x10bb028c` 经 ObjC stub `0x118ef3e0` 发送 `newTemporalScalerWithDevice:`。selector ref `0x14907780` 解码到该选择器，随后 `0x10bb0298/0x10bb02a4` 写运动矢量分量比例。

**命令录制。** 托管 Temporal Pass 的渲染回调 `0xb32cd1c` 在 `0xb32ce20` 调 `0xe8866b4`。它与 `0xe886764` 的 Injected 包装共享 icall 指针槽 `0x156a4d68` 和名称 `0x13572219`。`0xfac6dc8` 将该名称注册到 `0xfab65e0`，后者在 `0xfab66b4` 调 `0xfcab810`，录制类型 `0x20`，载荷含 scaler handle、四个纹理标识、布尔标志和两个 float。

字段表与调用寄存器一致。`MetalFXTemporalPassData+0x10/+0x14` 是 handle 和 reset，分别传入 `w1/w2`。四个纹理字段在 `+0x18/+0x28/+0x38/+0x48`，经 TextureHandle 转换后以引用传入 `x3–x6`。`+0x58` 是反向深度标志，传入 `w7`；`+0x5c/+0x60` 的 jitter 传入 `s0/s1`。`x0` 是 CommandBuffer 实例。编码接口没有单独的历史纹理参数，reset 针对持久 scaler 内部的历史。

**GPU 编码。** Metal 后端的 `0xffc07c8` 解析四个纹理，直接提交分支在 `0xffc08cc` 尾调用 `0x10bb03bc`，另一处分发 thunk `0xffe64a4` 的尾调用位于 `0xffe64d4`。`0x10bb03bc` 从 scaler handle 取实例，`0x10bb0428` 发送 `setReset:`，`0x10bb0434/0440/044c/0458` 依次绑定颜色、深度、运动矢量、输出，`0x10bb0464` 发送 `setDepthReversed:`，`0x10bb0470/047c` 下发 jitter，`0x10bb0488` 调 `encodeToCommandBuffer:`。创建和编码函数都先调用同一个平台可用性检查，分别在 `0x10bb01dc` 和 `0x10bb0410`。这些检查发生在已有调用链到达后端之后。

C++ Deferred 的直接调用图没有到达 `0xfb1f82c`、`0x106aa1a8`、`0x10bb0184`、`0xfab65e0` 或 `0xfcab810`。通用命令执行器可以回放已录制的 Temporal 命令，不能因此推导 C++ 场景构造器会录制该命令。PID 65306 提供的条件是 AA 8、Temporal capability 为 1、scale 0.75，但工厂和编码计数为 0，符合目前观察到的分流和字段布局。未发现可仅改 AA 比较、GPU capability 或现成请求位就接通这条链的证据。

## 深度、运动矢量和 jitter

| 输入 | 静态及历史证据 | 当前 PID 的证据边界 |
|---|---|---|
| 深度 | C++ 请求有 `sceneRTDepthFormat`，原生 TAAU 的 Dilation 与 Resolve 链存在。仓库 11 月帧插值捕获记录证明当时的场景 pass 有 `2268×1418`、格式 260 的实际深度纹理。 | PID 67977 的已有捕获 `ufr-cpp-color-settings-3-67977-765.json` 的 pass 8 在外接屏记录了 `1920×1080` 格式 260 的深度，store action 为 1，命令缓冲区 GPU 完成。较晚的内建屏捕获 `ufr-cpp-color-settings-6-67977-1532.json` 的 pass 3 记录了 `3024×1898` 格式 260 的深度，store action 为 0，不能把该 pass 的深度直接交给后续 scaler。 |
| 运动矢量 | 托管 Phase2 明确调用 `BlitMotionVector`，这条调用不在 C++ 的直接调用图内。C++ shader 常量注册可见 `_SSRMotionVectorTexture` 与 `_GTAOMotionVectorRT`。11 月桥接按同一 command buffer、相机矩阵、帧编号关联格式 90 的运动附件与格式 260 的深度。 | 上述外接屏 pass 8 同时写入 `1920×1080` 的颜色附件 1（格式 90，store action 为 1），符合现有桥接的运动附件形状。捕获未读纹理内容，未证明同一时段所有相机或 AA 8 的 motion 语义；较晚的内建屏样本未捕到这组附件。 |
| Jitter | `RequiresCameraJitter 0xb2d2574` 对 AA 位 1 或 MetalFX Temporal 返回真。`UpdateAllViewConstants 0xb2d5b80` 在 `0xb2d5bb0` 调用它。`GetJitteredProjectionMatrix 0xb2d8cc0` 在 `0xb2d8d94/0xb2d8db0` 调 Halton 序列，`0xb2d8e58` 写相机 `+0x68/+0x6c`，`0xb29d9cc–0xb29d9d0` 把该段数据复制到 C++ 侧参数。托管 Temporal 构造在 `0xb32c8c4/0xb32c8cc` 读两轴，`0xb32c8d0` 对 Y 取负后写入 pass 数据。 | 当前日志没有每帧真值。帧插值桥接在 `tools/UFRGameFrameBridge.hpp` 中显式写零 jitter，历史 JSON 的零值不能证明游戏投影采样为零。 |

历史比对见[帧插值状态快照](evidence/game-fg-low-pc-20261111/ufr-game-fg.status.json)与[采集桥接](../tools/UFRGameFrameBridge.hpp)。进程 67977 的存量分辨率状态还确认 `resolutionPolicy=true`，已安装插件的现有路径可以调用分辨率策略入口。

## 3B 的验证范围

| 环节 | 可复用基础 | 需要证明或补齐 |
|---|---|---|
| 输入资源与绑定 | `UFRCPPSpatial.hpp` 有制品纹理、encoder 生命周期和最终合成的严格匹配。帧插值桥接能按相机、帧编号、command buffer 采集深度和打包运动矢量。 | 为 1.7.2 找到 **原生 TAAU Resolve 和后处理前** 的低分辨率 scene color，以及该帧 depth/motion 的 producer 与 store 时点。帧插值目前消费的是 Spatial 放大后的颜色。核对 texture usage、采样数、格式、颜色域、alpha 和 pool 生命周期。 |
| Motion、depth 与 jitter | Stream 内已有 90 格式运动纹理解包到 `RG16Float` 及把深度提取到 `Depth32Float` 的 GPU 实现。桥接可读 basic/global 常量块。 | 对比已解码的前后向、Y 符号和输入像素单位，明确 motion scale。逐帧从 C++ 请求/投影常量提取真实 jitter，对照 jittered 与 unjittered 投影，验证反向 Z、静态抖动和相机切帧。Temporal API 接受纹理、jitter 和 motion scale，矩阵用于采集核验。 |
| 编码与接回 | Spatial 的 command buffer、纹理生命周期和合成验证可复用。 | 每相机及尺寸/格式组合保持自己的 scaler 历史，在同一 GPU 顺序中编码，重建后交给期望同等颜色域与尺寸的消费方。保持 UI 后合成。需要验证原生 TAAU 不先消费同一场景，处理 resize、跨屏、镜头切换、序号跳变及失效回退。 |
| 验收 | 现有 GPU fixture 可承载独立工厂和编码测试。 | 先用合成纹理验证深度、运动矢量、静态 jitter、GPU completion 及结果像素，再做授权的捕获与合成 A/B。历史帧插值使用的输出纹理和零 jitter 无法直接满足此门槛。 |

以能够取得授权的 GPU 证据为前提，初估原生输入取证与相机配对需 1–2 个工程日，合成输入 GPU fixture 需 1 个工程日，场景接回与状态转移需 2–4 个工程日。接回工期取决于现有颜色合成槽能否使用 Temporal 输出，以及能否在同一相机上避开重复 TAAU。Apple 的时域 scaler 资源和编码契约见 [MTLFXTemporalScaler](https://developer.apple.com/documentation/metalfx/mtlfxtemporalscaler) 与 [WWDC22 MetalFX Upscaling](https://developer.apple.com/videos/play/wwdc2022/10103/)。

## Path 3B Phase 1A 真实 GPU fixture

新增 `tests/metalfx_temporal_fixture.mm` 与 `tests/metalfx-temporal.sh`。fixture 使用本机系统 MetalFX，而非 stub 或模拟器，运行结果如下。

```text
GPU=Apple M4 Pro
descriptor=96x64->144x96 usages=color:1 depth:1 motion:1 output:7
temporal_history_mean_abs_difference=0.054507081
motion_scale_mean_abs_difference=0.012741573
reset_history_mean_abs_difference=0.033345836
resolution_rebuild=ok output=168x112
PASS: real MetalFX Temporal descriptor, usage, multi-frame history, motion scale, reversed-Z depth, jitter, readback, and resize fixture
```

fixture 的 descriptor 使用 `RGBA16Float` color、`Depth32Float` depth、`RG16Float` motion 和 `RGBA16Float` output，显式设置输入/输出尺寸、关闭自动曝光并要求同步初始化。factory 返回的 scaler 逐字段回读并核对 descriptor。四类纹理都按 scaler 暴露的 usage 位创建，输出使用 private storage，再经 blit 拷贝到 shared readback 纹理。

每一帧提交真实 command buffer 并等待完成，检查 status 为 `MTLCommandBufferStatusCompleted` 且 `error == nil`。第 0 帧设置 `reset=YES`，之后四帧设置 `reset=NO`，输入颜色是非零的合成条纹，深度是范围 `(0,1)` 内的变化值并设置 `depthReversed=YES`，motion 是非零的 `RG16Float`，jitter 使用 Halton 2/3 序列的像素偏移。输出逐像素回读并检查有限值和非零值。连续历史相对单帧 reset 的平均绝对差为 `0.054507081`，在相同历史与 `reset=NO` 下改变 `motionVectorScaleX/Y`（1x 与 2x）的平均绝对差为 `0.012741573`，同一帧比较 `reset=NO` 与 `reset=YES` 的历史差为 `0.033345836`，因此 history、reset 和 motion scale 三个业务分支在真实 GPU 上均有可测效果。改变输入和输出尺寸后销毁旧配置并重新创建 scaler，首帧完成并成功回读 `168×112`。

Apple 的 API 契约说明 motion 数据位于 render-resolution pixel space，并且方向从当前帧位置指向上一帧位置。`motionVectorScaleX/Y` 把 motion 纹理中的值转换为像素坐标。fixture 使用输入宽高作为基准，并用两倍宽高作为对照，结果与这一契约一致。[MTLFXTemporalScaler](https://developer.apple.com/documentation/metalfx/mtlfxtemporalscaler) 与 [WWDC22 MetalFX Upscaling](https://developer.apple.com/videos/play/wwdc2022/10103/) 是本 fixture 参数含义的依据。

## Path 3B Phase 1B C++ Deferred 输入契约

### 原生 C++ 是否调用 Temporal

`HGRenderPipeline.Render 0xb2940c0` 读取 `HGGraphicsUtils.get_enableCppRenderPath 0xe8aace8`，在 `HGRenderGraph+0xf0` 保存该结果。初始化器 `0x1054c084–0x1054c15c` 读取启动键 `cppRenderPath`，只有字符串值等于 `"0"` 时写入 0，否则保留包内初值 1。`HGRenderPipeline.ExecuteRenderRequest 0xb29ceb8` 在 `0xb29cf14–0xb29cf4c` 对该位做选择，值为 1 时尾调用 `ExecuteRenderRequestCPP 0xb29d2e4`，值为 0 才进入托管 RenderGraph。

CPP 链为 `0xb29d2e4 → 0xb2a4440 → 0xe8a4ed4 → 0xfb48fb0 → 0x10a359ec → 0x10a36178 → 0x10a16050`。`0x10a16050` 的 Deferred 实现继续到 `0x10a2fdbc`，由 `enableTAAU` 条件进入 `0x109bec14`，再构造 `0x109bd4e0`、`0x109bdd08`、`0x109be158` 三个 TAAU Dilation、Mask Dilation、Resolve pass。直接 ARM64 B/BL 可达图从 `0x10a36178` 覆盖 4,422 个函数起点，但没有到达 `0xe8ab264`、`0xfb1f82c`、`0x106aa1a8`、`0x10bb0184`、`0xe8866b4` 或 `0xfcab810`。因此现有 1.7.2 C++ Deferred 路径没有静态证据会创建或编码 MetalFX Temporal。

`HGRenderPathParamsCPP` 裸结构中已确认 `enableTAAU +0x38`、`enableDLSS +0x3a`、`sceneRTSize +0xd8`、`taauRTSize +0xe8`、`finalRTSize +0xf0`。字段表和 `0x10a2fdbc` 均没有 `enableMetalFXTemporal` 或 `upscalerType` 字段。AA 位定义为 `enableTAAU=(AA>>1)&1`、`enableMetalFXTemporalScaler=(AA>>3)&1`，所以 AA8 的 Temporal 位为 1，但 TAAU 位为 0。C++ 请求复制点只读取 `get_enableTAAU` 和 `get_enableDLSS`，没有复制 Temporal getter。AA8 的 `RequiresCameraJitter` 会影响相机常量，但没有被发现转换成 C++ Temporal 命令的请求位。PID 65306 在 AA=8、Temporal capability 开启、scale 0.75 下 factory/encode 计数为零，与此静态分流结论一致。不能通过改 AA 比较、GPU capability 或填入现有请求字段安全接通原生 Temporal。

### motion、depth、scene color 与 store action

托管 Phase2 的反汇编给出完整的独立链。`0xb3826f8` 读取 `get_enableMetalFXTemporalScaler`，创建 motion texture 后在 `0xb3827b0` 调 `CopyTexturePass.BlitMotionVector`。随后在 `0xb382830` 再次读取开关，`0xb38292c` 调 `MetalFXTemporalPassConstructor.ConstructPass 0xb32c588`。构造器在 `0xb32c7d0/0xb32c814` 调 `HGGraphicsUtils.CreateMetalFXTemporalScaler 0xe8ab264`，并把四个 TextureHandle 和 reset、reverse-depth、jitter 组成 Temporal pass data。

两个只读存量捕获只能证明附件拓扑和生命周期，不能把文件序号当作 AA 证据。

| 捕获 | 关键 pass | 观察 |
|---|---|---|
| `ufr-cpp-color-settings-3-67977-765.json` | pass 8 | `1920×1080` color0 format 92 / RGBA16Float Store，color1 format 90 / RG16Float Store，depth format 260 / Depth32Float Store，GPU completed。文件 SHA-256 为 `c97bdb3c9e46da0f1959e3878000d63a499167df17f2ca3c39aef01af3ab4064` |
| `ufr-cpp-color-settings-6-67977-1532.json` | pass 3 | `3024×1898` color0 format 92 / RGBA16Float Store，depth format 260 / Depth32Float DontCare，GPU completed，未记录 color1。文件 SHA-256 为 `afefc1b28e230437cc926091bf104350ee6ffef4e2ef30ee4be0146fda2e521d` |

外接屏 pass 8 的 color0 和 color1 是可作为 pre-TAAU 候选的低分辨率场景附件形状，且 color1 与仓库桥接的 motion 选择条件 `format==90`、depth `format==260` 一致。进一步的存量捕获 `ufr-cpp-color-settings-1-67977-1.json` 与 `ufr-cpp-color-settings-2-67977-394.json` 在 3024×1898 的场景 producer 也记录了同构的 color0 f92、color1 f90、depth f260 三输入，随后各有四输入全屏 pass。它们说明 3024 C++ Deferred 拓扑具备同类资源，但文件名、pass label 和 AA 状态仍不足以完成 Temporal 语义证明。由于捕获没有纹理内容、shader identity、render graph resource name 或 AA 字段，只能说它具备形状与 Store 条件，不能证明 color1 已经是满足 MetalFX 方向约定的相机 motion，也不能证明内建屏 pass 3 的 depth 可被后续 scaler 使用。

`settings-3` 的 ordinal 18 是更高可信度的 pre-TAAU Resolve 候选。它把 ordinal 8 的 scene color、depth、motion 和 history candidate 绑定到同一全屏 3-vertex draw，输出随后被 ordinal 19 消费。两份 3024 辅助捕获的 ordinal 12 具有同构四输入全屏 pass。由于 pipeline identity 为 unknown，仍称为候选，不能把寄存器顺序直接当作 shader 绑定证明。`settings-6` 的 ordinal 3 则绑定 UI/背景资源，没有 f90 motion，深度为 DontCare，不能用来否定其他 3024 C++ 场景捕获。

`DontCare → Store` 在 Metal encoder 建立前修改 `MTLRenderPassDepthAttachmentDescriptor.storeAction` 是 ABI 上可行的局部 hook。它只有在原 encoder 尚未创建、原 depth texture 仍然是 scene depth、且同一 command buffer 后续消费依赖该资源时才有意义。它不会恢复已经被 tile memory 丢弃的 depth，也不能推导 pre-TAAU color 的确切 producer。挂接还必须捕获同一 pass 的 color0、color1、depth，确认尺寸、sample count、storage mode、usage 和 command-buffer 顺序，并避开 UI、阴影、GTAO、后处理及最终 drawable。当前内建屏样本缺少 motion 附件且深度为 DontCare，所以本阶段没有生产 hook 或把该字段强行改写。

### jitter 与 motion 参数映射

相机 `GetJitteredProjectionMatrix 0xb2d8cc0` 在 `0xb2d8d94/0xb2d8db0` 生成 Halton 值，写入 `HGCamera+0x68/+0x6c` 的位置是像素偏移还是 NDC 偏移，需要用同帧投影矩阵和 render target 尺寸做运行时配对，单靠字段名不能臆断。托管 Temporal 构造在 `0xb32c8c4` 原样读取 `+0x68` 作为 X，在 `0xb32c8cc–0xb32c8d0` 对 `+0x6c` 取负作为 Y，最终写入 `MetalFXTemporalPassData+0x5c/+0x60`。因此插件侧应使用游戏实际提交给相机的单位，保留 X 符号，并对 Y 只应用一次这条精确的负号约定。

MetalFX API 要求 motion 在输入 render-pixel space，方向为 current→previous。已有 `UFRGameFrameInterpolationStream.hpp` 的 RGB10A2 解包使用 `(-0.5*fieldWidth, -0.5*fieldHeight)` 得到 `RG16Float` 输入像素空间，再将 API scale 设为 `(1,1)`。这条公式适用于该桥接的 RGB10A2 packed source。对于 C++ 捕获中的 format 90（RG16Float），已有存量捕获没有原始 shader 写入公式，因此不能把 RGB10A2 解包比例直接套到 format 90。3B 实施前必须在同一帧拿到 format 90 的纹理内容或 producer shader 常量，确认其是否已是归一化 current→previous，再选择 `(1,1)` 或输入尺寸比例。

## Path 3A 托管 RenderGraph 完整性审计

`HGRenderPathScene.RenderInternal 0xb38026c` 在 `0xb3804e8` 调 `RenderPostProcessPhase2 0xb382200`。Phase2 的静态实现包含 TAAU 分支、Temporal motion texture 创建、`BlitMotionVector`、Temporal `ConstructPass`、后续 RT extraction、Spatial 分支、UI pass 和最终输出。Temporal 构造器是完整的 0x4f4 字节函数，不是空壳或被裁剪 stub。它在 `0xb32c748` 根据 scaler 是否存在处理历史，`0xb32c7d0/0xb32c814` 创建或重建 scaler，`0xb32c83c–0xb32c8ac` 填充四纹理和 pass data，`0xb32c8b8–0xb32c8d4` 写 reverse-depth、jitter X 和负号后的 jitter Y。

当前静态证据能确认 C# 调度、构造器、命令编码 icall 和 pass data 均编译进包。它不能确认运行时所有 shader/material asset 都被正确装载，也不能由函数存在性替代同场景 GPU completion。`cppRenderPath=0` 的最小 A/B 入口是只读复制或受控启动配置中的 `cppRenderPath=0`，让 `0xb294248` 写入 false 并走托管分支，同时固定分辨率、AA、render scale、场景、GPU 和日志窗口。风险包括整条 RenderGraph 的资源别名、相机历史、motion/depth 资源生命周期、UI 合成、shader 变体和与 C++ 默认路径不同的尺寸舍入。该开关本轮没有启用，默认仍是 OnePassDeferred。

## Phase 1 结论与后续边界

Phase 1A 证明 Apple Silicon GPU 的 Temporal API 和输入契约可独立落地，包含真实 history、motion scale、reverse-Z、jitter、读回和 resize。Phase 1B 证明当前默认 C++ Deferred 没有到达游戏自有 Temporal 工厂或 encode，外接屏样本和两份 3024 辅助样本均提供了可保存 depth/motion 附件，其中 UI/背景样本仍需按拓扑排除。Path 3A 的托管链完整编译，但需要单独的受控 A/B 才能证明运行时可用。因此本轮不修改生产渲染路径，不把 `DontCare` 强改为 `Store`，不启用 `cppRenderPath=0`，也不声称已经完成游戏内 3B graft。

## 本轮构建与回归证据

真实工作区执行了 `./build.sh` 和 `bash build-resolution-guard.sh`。两个输出均完成 ad-hoc 签名，并通过 `codesign --verify --strict`。

| 输出 | SHA-256 | source SHA-256 |
|---|---|---|
| `libUnityFPSResolutionUnlocker.dylib` | `87e54546cd68c3b04cea9eeaebe9dcbf03c1df639cb14d683f158be1c301cfed` | `e05ad2a4153940a06e7b56c8ec0f47e4c45ccab4640247afe972fd1e9e57df56` |
| `libUFRResolutionGuard.dylib` | `cebc4b90884bd401689b20e665b19163fff6aaaf1826eddb49507bab2e0169c4` | `33819bf4384da52d6cdd0ade275674a2e9c76a36bc2ff8fa68a1bb33e98693ad` |

`tests/metalfx-temporal.sh`、`tests/cpp-fx-scale.sh`、`tests/pc-settings.sh`、`tests/pc-texture-control.sh`、`tests/run.sh`、`PYTHONDONTWRITEBYTECODE=1 python3 tests/test_build_source_hash.py` 和 `git diff --check` 均退出成功。Lua 设置回归使用临时 Lua 5.4.8 构建完成，临时构建目录已清理。上一轮 `/tmp/ufr-temporal-audit.cZuh4C` 已在关键证据归档后清理。本轮未启动游戏、未执行 `install.sh`、未附加调试器。

## 路线 A 受控托管 RenderGraph 开关

### 第二个原生调用点

对 iOS 1.7.2 `UnityFramework` 的只读 ARM64 反汇编确认，`native_get_cppRenderPath 0x1054c020` 的第二个直接调用点位于 `0x1083b36c`。调用点所在函数从 `0x1582da40` 指向的配置键值对读取开关，读取失败时检查 `0x1582da50` 的缓存字节。配置命中或缓存字节为 1 时调用 `0x1054c020`，然后把结果写入 `0x1582da58`。

关键指令关系如下。

```text
0x1083b314  -> 解析配置键值对
0x1083b350  -> 命中配置时跳到 0x1083b36c
0x1083b35c  -> 读取 [0x1582da50]
0x1083b36c  -> bl 0x1054c020
0x1083b370  -> strb w0, [0x1582da58]
```

`0x1582da58` 是该原生配置解析器的缓存结果字节。`HGRenderPipeline.Render` 使用的托管 getter `0xe8aace8` 只有 `0xb294244` 一个直接调用点，并将返回值写入 `HGRenderGraph+0xf0`，之后 `0xb29cf14–0xb29cf4c` 决定进入 `ExecuteRenderRequestCPP` 还是托管 RenderGraph。两条路径的职责边界不同，当前实验只 hook 元数据解析出的 `HGGraphicsUtils.get_enableCppRenderPath`，没有写入未校验的 `0x1582da58`，也没有硬编码第二个 RVA。

### 实装范围

新增 `UFR_CPP_RENDER_PATH` 配置。它支持已有的 `ufr-config.json` 和环境变量读取机制，取值范围是 `-1..1`。

| 值 | 行为 |
|---|---|
| `-1` | 默认值，完全保留游戏原生 OnePassDeferred C++ 路径 |
| `0` | 返回托管 RenderGraph 选择值 `false`，并清理 CPP Spatial 研究状态 |
| `1` | 返回原生 C++ 路径选择值 `true` |

hook 始终记录原始 getter 返回值。只有非 observe 模式且明确设置 `0` 或 `1` 时覆盖返回值。`0` 分支只记录一次 `[PRECISION] experimental cppRenderPath override active -> 0 (managed RenderGraph)`，并调用现有 Spatial、evidence、native-pixel 三类 arm 的取消入口。

`ufr-render-precision.status.json` 新增 `cppRenderPathOverride`、`cppRenderPathHookInstalled`、`cppRenderPathCalls`、`cppRenderPathForcedFalse`、`lastObservedCppRenderPath`、`metalfxTemporalFactoryCalls` 和 `metalfxTemporalCreated`。现有 `hgTemporalScalerCreateCalls`、`hgTemporalScalerCreateNonzero`、`metalfxTemporalEncodeCalls` 继续保留。

### Temporal scale 与 descriptor 修复

`metalfxMode=2` 现在使用 `cfg_metalfx_input_scale()`。运行时渲染倍率映射为 100% 到 `1.0`、75% 到 `0.75`、67% 到 `2/3`、59% 到 `1/1.7`、50% 到 `0.5`。没有运行时覆盖时读取 `UFR_METALFX_INPUT_SCALE`，默认 `0.75`。`ufr_precision_global_mip_bias_scale()` 与 `ufr_precision_mip_bias_for_mode(scale, 8)` 使用同一个真实输入倍率，低于 100% 时下发完整 `log2(scale)`，100% 时为 0。

`ufr_metalfx_force_temporal_descriptor` 保留 `requiresSynchronousInitialization=YES`，记录四类 texture format、尺寸、自动曝光、`inputContentPropertiesEnabled` 和已有 min/max 区间。它不再强制打开 `inputContentPropertiesEnabled`，也不再重写或压低 descriptor 自带的 `inputContentMinScale` 和 `inputContentMaxScale`。因此固定低分放大 descriptor 可以保持自身的输入输出契约。新增 fixture 已经通过固定 `96×64 -> 144×96` descriptor 和同步初始化的真实 GPU 编码。
