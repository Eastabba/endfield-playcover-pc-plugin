# 2026-12-02 抗锯齿与 HGRenderPathScene / MetalFX Temporal 审计

## 结论摘要

1. iOS 1.7.2 的 `AntialiasingMode` 位掩码已由 `HGCamera.Toggle*` 与
   `HGCamera.UpdateAntialiasing` 的真实指令证实：

   | 值 | 枚举 | 实际效果 |
   |---:|---|---|
   | 0 | `None` | 无抗锯齿 |
   | 1 | `FastApproximateAntialiasing` | FXAA |
   | 2 | `TemporalAntialiasing` | TAAU |
   | 4 | `MetalFXSpatial` | 纯 MetalFX Spatial |
   | 6 | `TemporalAntialiasingWithMetalFXSpatial` | TAAU 与 MetalFX Spatial 两个 Pass 同时执行 |
   | 8 | `MetalFXTemporal` | MetalFX Temporal |
   | 12 | `MetalFXTemporalWithMetalFXSpatial` | MetalFX Temporal 与 Spatial 同时执行 |

2. `HGCamera.set_antialiasing` 不只写 `HGCamera+0x96c`，还会把同一值镜像到
   `HGAdditionalCameraData+0x48`。`HGCamera.UpdateAntialiasing` 下一帧从
   `HGAdditionalCameraData+0x48` 重算并再次调用 setter。因此通过 setter 写入后，
   目标 AA 不会被下一帧冲回；仅直接改 `+0x96c` 才会被覆盖。

3. `renderPath=3` 是公共枚举 `HGRenderPath.Deferred`，不能证明内部类型为
   `HGRenderPathOnePassDeferred`。内部枚举是 `HGRenderPathInternal`，其中
   `DefaultDeferred=3`、`OnePassDeferredSubpass=4`。

4. `HGRenderPathScene` 不是可选路径枚举，而是所有 Deferred 路径的公共基类：

   ```text
   HGRenderPathBase
     -> HGRenderPathScene
          -> HGRenderPathDeferred
               -> HGRenderPathDefaultDeferred
               -> HGRenderPathOnePassDeferred
   ```

   因而“切换到 HGRenderPathScene”不是一个新的运行路径；iOS 默认的
   OnePassDeferred 已经通过该基类执行 `RenderInternal` 和
   `RenderPostProcessPhase2`。本次没有添加无效或危险的
   `UFR_EXPERIMENTAL_SCENE_RENDER_PATH` 开关。

5. iOS 1.7.2 内保留了 Scene 路径所需的 MotionVector、Depth、Color、
   TAAU/MetalFX Temporary/ Spatial Pass、MotionVector blit 和
   `CreateMetalFXTemporalScaler` / `EncodeMetalFXTemporalScaler` 绑定。
   未发现 IL2CPP 代码级硬缺失。但静态检查不能证明 Catalyst 上每个 Metal
   Shader 变体和原生 scaler 都可在实机成功执行，本次遵守约束未启动游戏，
   因此不宣称实机 Temporal 成功。

6. `AA=6` 会同时构造 TAAU 和 MetalFX Spatial。插件已有独立的
   `UFRCPPSpatial` graft，静态证据不足以证明 `AA=6` 的双级放大与 graft
   兼容。修复后：

   - `metalfxMode=0`：`AA=2`，完整 `log2(scale)` mip bias；
   - `metalfxMode=1`：`AA=4`，`0.5 * log2(scale)` mip bias；
   - `metalfxMode=2`：`AA=8`，完整 `log2(scale)` mip bias。

   75% 场景比例下，纯 Spatial 的目标 bias 为
   `0.5 * log2(0.75) = -0.2075187...`。

## 审计输入

只读输入：

| 平台 | 文件 | 大小 | SHA-256 |
|---|---|---:|---|
| iOS 1.7.2 | `Frameworks/UnityFramework.framework/UnityFramework` | 363,913,088 | `eb5c92fa5f638e63d37295d08a0583f32d6c29d50172574de786160edcea806c` |
| PC | `GameAssembly.dll` | 320,415,624 | `9ca15bbe89549eeb4efd1b83b02cc65ea9e7987323b8f2cc8877ee75fdd6595b` |

对应 `global-metadata.dat` SHA-256：

| 平台 | SHA-256 |
|---|---|
| iOS | `3de06a6ee4f48cd920f2dd617f6a7ebb4755ba5308d9ad592b328a06c52def44` |
| PC | `461321d9dca6a832bce3bd2390402efc7c83c145554e97a8058bb68fbec1c8ca` |

分析仅使用只读文件映射、IL2CPP metadata 和 Capstone 反汇编。未 attach
Frida/LLDB，未启动或终止游戏，未修改游戏容器或 VFS。

## 抗锯齿枚举与 Toggle 证据

iOS 地址均为 `UnityFramework` 虚拟地址/文件偏移相同的代码地址。

| 函数 | 地址 | 关键指令/结果 |
|---|---:|---|
| `HGCamera.get_antialiasing` | `0xb2d07ac` | 读取 `HGCamera+0x96c` |
| `HGCamera.set_antialiasing` | `0xb2d07e0` | `str w1,[x0,#0x96c]`；`str w1,[x8,#0x48]` |
| `HGCamera.ToggleTAAU` | `0xb2d13d4` | 比较当前值是否为 2，写入 2 或 0 |
| `HGCamera.ToggleMetalFXSpatial` | `0xb2d1464` | 比较当前值是否为 4，写入 4 或 0 |
| `HGCamera.ToggleMetalFXTemporal` | `0xb2d14f4` | 比较当前值是否为 8，写入 8 或 0 |
| `HGCamera.ToggleTAAUWithMetalFXSpatial` | `0xb2d1584` | 比较当前值是否为 6，写入 6 或 0 |
| `HGCamera.ToggleMetalFXTemporalWithMetalFXSpatial` | `0xb2d1614` | 比较当前值是否为 12，写入 12 或 0 |

各 getter 的位定义：

| getter | 地址 | 取值 |
|---|---:|---|
| `get_enableTAAU` | `0xb2d0cbc` | `(AA >> 1) & 1` |
| `get_enableMetalFXSpatialScaler` | `0xb2d0cf4` | `(AA >> 2) & 1` |
| `get_enableMetalFXTemporalScaler` | `0xb2d0d58` | `(AA >> 3) & 1` |

因此 `AA=6 = 2 | 4` 同时打开 TAAU 和 MetalFX Spatial，不是“TAAU 仅作为
MetalFX Spatial 的前置”这种可由代码保证的单级缩放等价物。

## UpdateAntialiasing 回写语义

iOS：

- `HGCamera.Update` 入口：`0xb2d416c`
- `UpdateAntialiasing` 调用点：`0xb2d4498`
- `HGCamera.UpdateAntialiasing` 入口：`0xb2d533c`

关键路径：

```text
0xb2d5368  mov  w21,[x19,#0x96c]        ; 记录旧 AA
0xb2d53bc  ldr  x20,[x19,#0xaf0]        ; HGAdditionalCameraData
0xb2d53f4  ldr  w1,[x8,#0x48]           ; 从附加数据重读 AA
0xb2d5408  bl   0xb2d07e0               ; set_antialiasing
```

`set_antialiasing` 本身：

```text
0xb2d080c  str w19,[x20,#0x96c]         ; HGCamera 当前 AA
0xb2d0844  str w19,[x8,#0x48]           ; HGAdditionalCameraData 源字段
```

PC 的同构语义：

- `HGCamera.UpdateAntialiasing`：`0x1850a2ba0`
- `HGCamera.Update` 内调用点：`0x184fa7ac8`
- `0x1850a2ca6` 从 `[camera+0xaf0]+0x48` 读取；
- `0x1850a2cc7` 写入 `HGCamera+0x96c`；
- `0x1850a2d2f` 回写 `HGAdditionalCameraData+0x48`。

结论：插件必须调用 `HGCamera.set_antialiasing`，不能只写
`HGCamera+0x96c`。修复后的周期 tick 只在读回值与目标不同时调用 setter，
不再每 4 秒重复切换或刷同一条日志。setter 已同步 `+0x48`，后续每帧
`UpdateAntialiasing` 在相机/附加数据有效的路径上读取到的就是目标值。

`UpdateAntialiasing` 并非无条件回写。iOS 在 `0xb2d5388` 调用
`FrameSettings.IsEnabled 0xb38649c`，由 `0xb2d538c` 的返回结果决定
是否走正常分支；条件不成立时会在 `0xb2d53fc` 选择 `w1=0`。正常分支在
`0xb2d53f4` 读取
`HGAdditionalCameraData+0x48`，再于 `0xb2d5408` 调用
`set_antialiasing`。因此活动相机的正常路径不会把目标 AA 冲回旧值；若相机
暂时不满足更新条件，插件会在下一次周期 apply 观察读回差异并重新同步。
PC 的 `0x1850a2ca6`、`0x1850a2d2f` 呈现同一字段语义。

## OnePassDeferred 的 AA Pass 执行

`HGRenderPathBase.CreateRenderPath`：

| 平台 | 入口 | 内部 4 的构造器 | 内部 3 的构造器 |
|---|---:|---|---|
| iOS | `0xb3575f0` | `HGRenderPathOnePassDeferred..ctor 0xb357f58` | `HGRenderPathDefaultDeferred..ctor 0xb359768` |
| PC | `0x1859f6d30` | `HGRenderPathOnePassDeferred..ctor 0x18c0354b0` | `HGRenderPathDefaultDeferred..ctor 0x185382430` |

iOS `CreateRenderPath` 在 `0xb35763c` 比较内部枚举 4，在
`0xb357644` 创建 OnePassDeferred；内部枚举 3 在 `0xb357634`
进入 DefaultDeferred 分支。

`HGRenderPathScene.RenderInternal`：

| 平台 | 地址 |
|---|---:|
| iOS | `0xb38026c` |
| PC | `0x18c04e738` |

iOS 在 `0xb380460` 通过对象虚表偏移 `0x220` 调用派生类
`RenderScene`，随后在 `0xb3804dc` 调用
`HGRenderPathScene.RenderPostProcessPhase2`。OnePassDeferred 的
`RenderScene` 入口为 `0xb361b30`，PC 为 `0x18c031804`。

`RenderPostProcessPhase2` iOS 分支：

| 功能 | iOS 地址 | 证据 |
|---|---:|---|
| Phase2 入口 | `0xb382200` | 函数入口 |
| 读取 `get_enableTAAU` | `0xb382574`, `0xb382644` | TAAU 分支 |
| `TAAUPassConstructor.ConstructPass` | `0xb33e0dc` | 调用点 `0xb3826d0` |
| 读取 `get_enableMetalFXTemporalScaler` | `0xb3826f8`, `0xb382830`, `0xb3828a0` | Temporal 分支 |
| `CopyTexturePass.BlitMotionVector` | `0xb2fecf8` | 调用点 `0xb3827b0` |
| `MetalFXTemporalPassConstructor.ConstructPass` | `0xb32c588` | Phase2 调用点 `0xb38292c` |
| 读取 `get_enableMetalFXSpatialScaler` | `0xb382bd8`, `0xb382cc8`, `0xb382ce4` | Spatial 分支 |
| `MetalFXSpatialPassConstructor.ConstructPass` | `0xb32be74` | 调用点 `0xb382cac` |

注意：`0xb38292c` 是 `RenderPostProcessPhase2` 内的 Temporal
`ConstructPass` 调用点，不是函数入口；入口是 `0xb32c588`。

### ExecuteRenderRequestCPP 的实际角色

`HGRenderPipeline.ExecuteRenderRequestCPP` 不是 AA Pass 的总分发器。iOS
入口为 `0xb29d2e4`，`LC_FUNCTION_STARTS` 给出的函数范围为
`0xb29d2e4..0xb2a6b68`（`0x9884` 字节）；PC 入口为 `0x18524f1f0`，
`.pdata` 范围为 `0x18524f1f0..0x18525c845`（`0xd655` 字节）。

iOS 在该函数内只有两处直接调用 AA getter：

| 平台 | Execute 调用点 | 目标 | 结果 |
|---|---:|---:|---|
| iOS | `0xb29da0c` | `HGCamera.get_enableTAAU 0xb2d0cbc` | 条件分支读取 TAAU 位 |
| iOS | `0xb29f0b8` | `HGCamera.get_enableTAAU 0xb2d0cbc` | 写入请求结构 `+0x38` |
| PC | `0x18524fb1e` | `HGCamera.get_enableTAAU 0x1850f66f0` | 同构条件分支 |
| PC | `0x18525255d` | `HGCamera.get_enableTAAU 0x1850f66f0` | 同构请求字段 |

iOS 还在 `0xb29d97c` 读取 `HGCamera+0x96c`，随后仅在 `0xb29d980`
比较该值是否等于 `2`；这是 TAAU 相关状态判断，不是通用枚举 switch。
两个平台的 `ExecuteRenderRequestCPP` 都没有直接调用 Spatial/Temporal
getter、MotionVector blit 或四个 AA `ConstructPass`。真正的 AA 执行分支
在 `HGRenderPathScene.RenderPostProcessPhase2`。因此不能从
`ExecuteRenderRequestCPP` 支持某次 render request 推导出 AA=6 或 AA=8
已经实际执行。

PC 对应函数定义：

| 函数 | VA | 文件偏移 |
|---|---:|---:|
| `HGRenderPipeline.ExecuteRenderRequestCPP` | `0x18524f1f0` | `0x524e5f0` |
| `HGRenderPathScene.RenderPostProcessPhase2` | `0x18c04f844` | `0xc04e044` |
| `TAAUPassConstructor.ConstructPass` | `0x18c00ed18` | `0xc00d518` |
| `MetalFXTemporalPassConstructor.ConstructPass` | `0x18c0011b8` | `0xbfff9b8` |
| `MetalFXSpatialPassConstructor.ConstructPass` | `0x18c000c04` | `0xbfff404` |
| `CopyTexturePass.BlitMotionVector` | `0x18bfc9818` | `0xbfc8018` |

`MetalFXTemporalPassConstructor.ConstructPass` 在 iOS 的
`0xb32c7d0` / `0xb32c814` 调用
`HGGraphicsUtils.CreateMetalFXTemporalScaler 0xe8ab264`。PC 对应
调用点为 `0x18c00162d` / `0x18c001698`，目标为
`HGGraphicsUtils.CreateMetalFXTemporalScaler 0x18d52343c`。

PC 的负证据需要和类型存在性分开表述。`.pdata` 给出
`HGRenderPathScene.RenderPostProcessPhase2` 的真实函数范围为
`0x18c04f844..0x18c051458`。在该范围内逐条解码 `call` 指令，只找到
`0x18c04feeb -> 0x18c00ed18` 的 TAAU `ConstructPass` 直接调用；没有发现
直接调用 `MetalFXTemporalPassConstructor.ConstructPass 0x18c0011b8`、
`MetalFXSpatialPassConstructor.ConstructPass 0x18c000c04` 或
`CopyTexturePass.BlitMotionVector 0x18bfc9818` 的 xref。

这不是“PC 缺少这些绑定”的结论。Temporal/Spatial 类型、MotionVector blit
和 scaler 工厂仍在 IL2CPP 镜像中，Temporal 工厂还能在
`0x18c00162d` / `0x18c001698` 被内部调用。它只说明：静态代码不能把这些
绑定存在性等同于 PC 当前 `RenderPostProcessPhase2` 真实执行了 MetalFX
Temporal。PC 是否通过其他入口、虚派发或未被本函数直接调用的分支执行，
需要运行时调用计数才能确认。

也就是 Temporal Pass 的真实链是：

```text
AA bit 3
  -> HGCamera.get_enableMetalFXTemporalScaler
  -> CopyTexturePass.BlitMotionVector
  -> MetalFXTemporalPassConstructor.ConstructPass
  -> HGGraphicsUtils.CreateMetalFXTemporalScaler
  -> CommandBuffer.EncodeMetalFXTemporalScaler
```

iOS 的 `CommandBuffer.EncodeMetalFXTemporalScaler` 位于 `0xe8866b4`，
PC 位于 `0x18d50e78c`，绑定没有在 metadata/IL2CPP 层被裁掉。

## 路径选择与 PC 对照

公共与内部枚举由 metadata 字段名确认：

```text
HGRenderPath:
  Forward=0, UI=1, UI3D=2, Deferred=3

HGRenderPathInternal:
  Forward=0, UI=1, UI3D=2, DefaultDeferred=3,
  OnePassDeferredSubpass=4, Count=5
```

`HGRenderCapability.GetPlatformBestMatchRenderPath`：

| 平台 | 入口 | 行为 |
|---|---:|---|
| iOS | `0xb3c2884` | 基线返回 3；GraphicsDeviceType 为 `0x15` 或 `0x10` 且 `GraphicsSettings.HasShaderDefine(0x21)` 时返回 4 |
| PC | `0x1856b7e50` | 同样检查 GraphicsDeviceType `0x15` 或 `0x10`；命中且 shader define 为真时返回 4，否则返回 3 |

这里的 `0x15`/`0x10` 是运行时 GraphicsDeviceType 数值，不需要强行绑定
平台枚举名字。结论是路径选择依赖图形后端和编译期 shader define，
不是“iOS 固定 OnePassDeferred、PC 固定某个 HGRenderPathScene 枚举值”。

PC 关键地址：

| 函数 | VA | 文件偏移 |
|---|---:|---:|
| `HGRenderCapability.GetPlatformBestMatchRenderPath` | `0x1856b7e50` | `0x56b6650` |
| `HGRenderPathBase.get_renderPathInternalEnum` | `0x1859f6d00` | `0x59f5500` |
| `HGRenderPathBase.CreateRenderPath` | `0x1859f6d30` | `0x59f5530` |
| `HGCamera.InitializeRenderPath` | `0x1859f6bc0` | `0x59f53c0` |
| `HGRenderPathScene.RenderInternal` | `0x18c04e738` | `0xc04cf38` |
| `HGRenderPathScene.RenderPostProcessPhase2` | `0x18c04f844` | `0xc04e044` |
| `HGRenderPathOnePassDeferred.RenderScene` | `0x18c031804` | `0xc030004` |
| `MetalFXTemporalPassConstructor.ConstructPass` | `0x18c0011b8` | `0xbfff9b8` |
| `HGGraphicsUtils.CreateMetalFXTemporalScaler` | `0x18d52343c` | `0xd521c3c` |
| `CommandBuffer.EncodeMetalFXTemporalScaler` | `0x18d50e78c` | `0xd50cf8c` |

PC 与 iOS 的 `HGRenderPathScene.RenderInternal`、
`RenderPostProcessPhase2`、Temporal Pass 类型和 scaler 工厂均存在。两者的
Phase2 直接调用图并不相同：iOS Phase2 有到 TAAU、MotionVector blit、
Temporal 和 Spatial `ConstructPass` 的直接调用；PC Phase2 只确认到 TAAU
的直接调用，未发现另外三者。因此不能把“类型和绑定存在”当作“两端运行时
实现相同”，也不能据 PC 包体存在这些函数就宣称 iOS-on-Mac 已执行 Temporal。

## HGRenderPathScene 完整性与风险

iOS 1.7.2 中确认保留：

- `HGRenderPathScene` 的 `sceneColor`、`sceneDepth`、`sceneMV`、
  `sceneDepthCopied`、`historySceneColor` 属性访问器；
- `PrepareKeywords` `0xb383760` 两次调用 `HGCamera.get_enableMV`
  `0xb2d0e64`，并通过 `CommandBuffer.SetKeyword` 设置两套关键字；
- `CopyTexturePass.BlitMotionVector`；
- TAAU、MetalFX Temporal、MetalFX Spatial 的 `ConstructPass`；
- `HGGraphicsUtils.Create/DestroyMetalFXTemporalScaler`；
- `CommandBuffer.EncodeMetalFXTemporalScaler` 及 `_Injected` 绑定。

PC 的 `HGRenderPathScene.PrepareKeywords` `0x18c04e4b8` 也在
`0x18c04e53c` 与 `0x18c04e56b` 两次调用
`HGCamera.get_enableMV 0x18bfb56d0`，证明 MotionVector 的 Scene 契约在
两端一致。

静态阻断/风险如下：

1. 该路径没有独立的 `renderPath` 枚举值可“切换”；`HGRenderPathScene`
   已经是 OnePassDeferred 的基类。增加一个所谓 Scene 开关会是空操作。
2. `AA=6` 同时执行 TAAU 与 MetalFX Spatial，再叠加插件
   `UFRCPPSpatial` graft，存在双级放大、MipBias、MotionVector 历史输入
   与输出尺寸冲突风险，静态链路不足以证明兼容。
3. IL2CPP 反汇编能证明代码和绑定存在，但不能替代 Catalyst 真机上的
   Metal Shader 变体、`MTLFXTemporalScaler` 能力位、资源驻留和 GPU
   编码验证。本次禁止启动游戏，故不声称原生 Temporal 已在 iOS-on-Mac
   实机跑通。

因此安全落地为：

- 不添加 `UFR_EXPERIMENTAL_SCENE_RENDER_PATH`；
- 不切 `AA=6`；
- 保留 `metalfxMode=2 -> AA=8` 这一条已存在于 OnePassDeferred 基类
  `RenderPostProcessPhase2` 的原生 Temporal 入口；
- `metalfxMode=1` 稳定使用纯 `AA=4` 和半强度 mip bias，优先保证默认
  Spatial 路径与插件 graft 的既有效果。

## 代码与状态字段

本次修改 `UFRRenderPrecision.hpp`：

- `ufr_precision_target_antialiasing` 改为只按配置模式返回 `2/4/8`；
- 删除无状态判断的 `ToggleTAAUWithMetalFXSpatial` 调用；
- 新增 `ufr_precision_sync_hg_antialiasing`，仅在读回 AA 与目标不同时
  调用 setter；
- `UpdateAntialiasing` 与目标 AA 日志只在 AA 实际变化时输出；
- `metalfxMode=1` 固定半强度 mip bias，纯 Spatial 在 75% 下约
  `-0.2075`；
- 状态 JSON 增加真实/目标 AA 的 temporal 标志、TAA 质量等级可用性；
- `aaSelectionEvidence` 改为本次反汇编证实的 `+0x96c`/`+0x48` 语义。

状态 JSON 相关字段：

```text
lastHGAntialiasing
lastHGAntialiasingName
lastHGAntialiasingIsTemporal
targetHGAntialiasing
targetHGAntialiasingName
targetHGAntialiasingIsTemporal
taaQualityLevelAvailable
taaQualityLevel
mipBiasSourceMode
mipBiasSourceScale
mipBiasSourceAntialiasing
mipBiasRule
targetHGGlobalMipBias
liveHGGlobalCBReadback
```

iOS 1.7.2 `HGCamera` 没有 `get_TAAQualityLevel` /
`get_taaQualityLevel`，也没有对应的 setter。状态中
`taaQualityLevelAvailable=false`、`taaQualityLevel=null` 是真实结果，
不是“最高安全等级”的伪造值。本次因此不添加不可用的质量等级写入。

metadata 中确实存在两个独立枚举类型：

```text
SMAAQualityLevel: Low, Medium, High
TAAQualityLevel:  Low, Medium, High
```

它们不是 `HGCamera` 属性；`HGCamera` 的方法表和字段表中都没有同名
getter/setter 或质量字段。因而只能记录枚举定义存在，不能声称某个 TAA
质量等级当前生效，也不能把 `High` 写进相机。

`AntialiasingMode.FastApproximateAntialiasing=1` 也在枚举定义中，但
`HGCamera` 没有对应 FXAA getter/toggle，`RenderPostProcessPhase2` 中也没有
发现 FXAA Pass 的直接调用。本报告只把具备直接 Pass 证据的
`0/2/4/6/8/12` 作为 OnePassDeferred 自定义后处理链的 AA 结论；FXAA 的
实际执行路径未被静态证据确认，也不应作为本插件目标。

## 验证边界

本报告中的“存在”是 IL2CPP/原生绑定层的静态存在证明；“运行成功”必须
由单独的游戏启动、Metal 纹理/编码计数和截图/像素验证确认。本次未执行
这些实机步骤，文档和状态字段不把静态证据冒充 GPU 成功。
