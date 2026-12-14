# 2026-12-06 渲染正确性审计与验证

本报告记录本轮只读取证、受控诊断开关和回归验证。每条结论分为“已验证”“推断”或“待验证”。

## 证据范围

| 项目 | 证据 | 状态 |
|---|---|---|
| 工作树 | 本轮开始时 `git status --short` 显示已有未提交改动和大量带“ 2”后缀的未跟踪副本。原始文件未回滚。 | 已验证 |
| 运行进程 | PID 758，macOS 27.2.1，应用版本 1.7.2，UnityFramework 为 Catalyst arm64。 | 已验证 |
| 运行时日志 | `~/Library/Containers/com.gryphline.endfield.ios/Data/tmp/ufr.log` 与状态 JSON 只读读取。 | 已验证 |
| 静态包体 | UnityFramework、`global-metadata.dat`、字符串表和既有反汇编报告只读读取。 | 已验证 |
| 版本适用性 | 历史资源恢复基线为 1.6.3，当前运行包是 1.7.2。1.7.2 的运行时证据不能自动回溯为 1.6.3 证据。 | 已验证 |
| 运行快照纯度 | PID 758 的某份状态快照同时记录了既有 `cppRenderPathOverride=0` 与 `metalfxMode=0`，日志中还存在此前 Temporal/Spatial 往返。该快照用于取证字段，不能作为稳定基线单次 A/B。 | 已验证 |

Il2CppDumper 对当前 1.7.2 UnityFramework 和 metadata 的复跑仍在 `Macho64.Search()` 因 `MetadataRegistration : 0` 失败。该失败已写入 `analysis/il2cppdumper/endfield-current-temporal-audit/run.log`，不能据此声称完成托管方法导出。

## P0-1 Temporal Motion Vector

### 已验证

1. macOS 27.2 SDK 的 `MTLFXTemporalScalerDescriptor` 声明了 `jitteredMotionVectorsEnabled`。属性属于 descriptor，默认值为 false。MetalFX 在属性为 true 时根据每帧 `jitterOffsetX/Y` 从 motion vector 中减去 jitter。实际头文件位置是 `MacOSX27.2.sdk/System/Library/Frameworks/MetalFX.framework/Headers/MTLFXTemporalScaler.h:105-113`。Apple 文档给出了相同语义。

2. macOS 27.2 SDK 对 `motionVectorScaleX/Y` 的说明是把 motion texture 分量乘到 fragment pixel coordinates。API 示例中物体向右下移动 10 像素时，输入向量为负值，因此 API 期望的是当前像素指向上一帧位置的 current-to-previous 语义。头文件位置是 `MTLFXTemporalScaler.h:312-342`。

3. 当前 PID 758 的 MetalFX 日志记录了 `temporal descriptor input=2722x1708 output=3024x1898 formats=92/260/65/92`。其中 motion format 为 `RG16Float`，depth format 为 `Depth32Float_Stencil8`。随后三帧记录了 `motionVectorScale=(2722,1708)`、`depthRev=1`，以及 jitter `(0.1250,-0.2778)`、`(-0.1250,0.2778)`、`(0.3750,-0.0556)`。

4. 当前生产代码把游戏的 motion scale 记录为正的输入尺寸，并提供 `UFR_METALFX_MOTION_SIGN` 的显式 A/B 覆盖。默认值为 0，保持游戏原值。路径是 `UFRMetalFX.hpp:286-351` 与 `UnityFPSResolutionUnlocker.mm:324-329`。

5. 真实 MetalFX fixture 在 Apple M4 Pro 上通过了 motion scale A/B。两组相同输入只改变 scaler 的 scale，像素读回的平均绝对差为 `0.012741573`。该结果证明 MetalFX 消费了 scale，不能单独证明终末地的上游 shader 输出单位或方向。

6. macOS 27.2 实机 fixture 通过 runtime selector 检查，输出 `jittered_motion_vectors_descriptor=available default=0`。本轮在 `UFRMetalFX.hpp:174-190` 增加 descriptor selector 的支持性与实际值回读，并提供 `UFR_METALFX_JITTERED_MOTION_VECTORS=-1|0|1` 的显式实验覆盖。默认值为 -1，保留游戏 descriptor 值。状态字段为 `metalfxTemporalJitteredMotionVectorsSupported` 和 `metalfxTemporalJitteredMotionVectorsEnabled`。

### 推断

1. 若终末地 `RG16Float` shader 输出的是归一化 current-to-previous UV 或 NDC 差，当前的 `+W/+H` 只在正方向映射正确时成立。API 头文件本身支持的方向约定是负向 current-to-previous，因而正负号仍需结合游戏 shader 的实际写入公式判断。

2. 终末地托管 Temporal 构造器把 jitter X 原样写入 pass data，并对 Y 应用一次负号的既有反汇编记录与当前日志的 Y 负值/正值交替相符。当前证据支持“游戏侧已定义 Y 方向转换”的判断，尚不足以证明 MV 本身已经去除 jitter。

### 待验证

1. 当前包体字符串表能确认 `CopyTexturePass.BlitMotionVector`、`MotionVectors`、`_NonJitteredVP`、`_PrevNonJitteredViewProjMatrix`、`_MotionVectorTexture` 和 `HG_TAAU_PARTIAL_MV` 存在。Il2CppDumper 当前失败，仓库没有可直接读回终末地 `RG16Float` producer shader 的完整源码或 shader 常量，因此 UV 差、NDC 差、像素差和精确方向仍未实锤。

2. 本轮只观察到前三个 jitter 样本。周期数、完整 phase 序列和投影矩阵同帧配对仍待一组带相机矩阵与输入尺寸的连续帧记录。

3. Color、Depth、MV 是否来自严格同一帧仍待 command buffer 级资源身份和 producer completion 证据。当前日志只证明 scaler encode 前读取到的对象属性。

## P0-2 Mipmap Bias

### 已验证

1. 当前源码的 temporal 基线是 `log2(scale)`。`UFRRenderPrecision.hpp:555-590` 计算规则，`UFRRenderPrecision.hpp:1367-1400` 在 Global CB 更新前写入并在原始回调后读取。

2. PID 758 的状态回读为 `mipBiasSourceScale=0.899999976`、`targetHGGlobalMipBias=-0.152003124`、`liveHGGlobalCBReadback=-0.152003124`，`globalMipBiasReadbackMatches=65589`。该证据证明当前 HGCamera scalar 和 Global CB 标量已经生效。

3. Apple WWDC22 的 MetalFX upscaling 资料推荐 temporal mip bias 使用 `log2(renderWidth/targetWidth)-1`。90% 输入比例对应约 `-1.152003`。来源是 Apple 的 [Boost performance with MetalFX Upscaling](https://developer.apple.com/videos/play/wwdc2022/10103/)。

4. 本轮实现了 `UFR_METALFX_MIP_BIAS_OFFSET`。默认值为 0，temporal 仍为 `-0.152003`。设置 `-0.5` 得到中间候选，设置 `-1.0` 得到约 `-1.152003`。状态回读新增 `mipBiasOffset`、`mipBiasEffective`，规则字符串也记录 offset。实现位置是 `UnityFPSResolutionUnlocker.mm:330-341`、`UFRRenderPrecision.hpp:581-586`、`UFRRenderPrecision.hpp:1375-1380` 和 `UFRRenderPrecision.hpp:2655-2662`。

5. `tests/cpp_fx_scale_tests.mm` 已覆盖默认、`-0.5`、`-1.0` 三种 effective bias。`tests/cpp-fx-scale.sh` 通过。

### 推断

Global CB 注释和运行时读回显示 `HGCamera.globalMipBias` 被复制到 `ShaderVariablesGlobal` 的一个标量槽位。该标量很可能由终末地 shader 采样路径消费，但当前证据只能把它证明到 Global CB，不能把它等同于每个真实 `MTLSamplerDescriptor.lodAverage` 或 shader `sample(..., bias)` 的最终值。

### 待验证

1. 终末地 C# RenderGraph 与 C++ OnePassDeferred 的真实 sampler descriptor 创建、sampler LOD bias 和 shader sample bias 尚未获得 GPU capture 或 sampler state 回读。

2. 引擎内部是否在某个 sampler 或 mip selection shader 中额外叠加 `-1` 尚未由当前 Global CB 证据确认。发布默认策略保持 offset 0，候选值只用于受控 A/B。

## P0-3 Jitter、Projection、Depth 和 History

### 已验证

1. 当前 Temporal 日志首帧为 `reset=1`，后续两帧为 `reset=0`。状态 `metalfxTemporalResetCount=1`。该结果证明 scaler 初始 history reset 已发生。

2. 当前日志和状态均记录 `depthRev=1`。真实 MetalFX fixture 使用了 `Depth32Float_Stencil8` descriptor 组合、reversed-Z depth 和 GPU completion，fixture 通过。

3. 真实 fixture 的 history 对照平均绝对差为 `0.054507081`，显式 reset 对照平均绝对差为 `0.033345836`。静止收敛、镜头切换和场景切换的游戏内 reset 仍未被该 fixture 覆盖。

### 待验证

1. 完整 jitter phase 周期和 projection matrix 的同帧数值配对。

2. 场景切换、镜头切换和静止收敛阶段的 reset 触发条件。

3. 游戏 VFS 中真实 Depth attachment 的 stencil plane 使用方式和 command buffer 绑定生命周期。

## P1-1 C++ OnePassDeferred 与 C# RenderGraph 色调分叉

### 已验证

1. 既有静态报告确认 iOS `HGRenderPathScene.RenderPostProcessPhase2` 具有 TAAU、MotionVector blit、MetalFX Temporal 和 Spatial 的直接调用链，OnePassDeferred 通过该基类执行这条 Phase2 路径。相关地址与调用关系见 `docs/2026-12-02-aa-and-renderpath-temporal-audit.md:162-256`。

2. 当前 UnityFramework 字符串表包含 Bloom、VolumetricFog、Auto Exposure、Color Grading、Tone Mapping、`_ColorGradingCB`、`_BloomTexture`、`_VolumetricFogVBufferA/B` 和 `r_input_exposure` 等资源名。字符串存在只能证明包体包含这些功能。

3. 当前仓库已有 `UFRCPPNativeEvidence.hpp`、`UFRCPPColorAudit.hpp` 和 RenderGraph path override 状态。它们能记录路径、纹理身份和部分管线元数据。

### 待验证

首次色调分叉仍未定位到 HDR Color、Exposure、Bloom、VolumetricFog、Scene Features、Tone Mapping、Color Grading 或 Drawable 其中一个阶段。当前状态文件没有同一帧的逐阶段颜色读回矩阵，本轮没有擅自开启新的生产抓帧编码。

## P1-2 C++ Temporal Graft 可行性

### 推断

最小架构可以把 `MTLFXTemporalScaler` 接在 OnePassDeferred 的 Phase2 TAAU 输入边界。候选输入包括 pre-TAA HDR Color、Depth32Float_Stencil8、RG16Float Motion、同帧 jitter 和 exposure。候选输出应在 tone mapping 与 UI 合成之前回到现有后处理链，再由现有 Frame Generation bridge 使用最终真帧。

### 已验证

1. MetalFX Temporal API 的 descriptor、四张纹理、history、motion scale、jitter、depth reversed-Z 和 output texture 在独立 fixture 上可工作。

2. 当前游戏包体包含 `MetalFXTemporalPassConstructor.ConstructPass`、`CreateMetalFXTemporalScaler` 和 `EncodeMetalFXTemporalScaler`。当前运行日志也曾记录游戏自有 Temporal factory 和 encode 调用。

3. 当前工作树没有开始大规模 C++ Temporal Graft。Native 3024×1898 + Spatial 90%/75% + FG 的稳定路径未被本轮生产代码改写。

### 待验证

1. OnePassDeferred 当前可取得的 pre-TAA Color、Depth、MV、Exposure 的确切纹理对象和生命周期。

2. MetalFX 输出回接点对 Bloom、Tone Mapping、Color Grading、UI 和 Frame Generation 的资源依赖。

3. FG 共存所需的真帧/插值帧 pairing、history reset 和 command buffer completion 顺序。

进入 C++ Temporal Graft 实施前需要根据 P0-1 的 MV producer 证据和 P0-2 的 bias 实验结果确定最终方案。

## 本轮改动

- 增加 `UFR_METALFX_MIP_BIAS_OFFSET`，默认 0，支持 offset 0、-0.5、-1.0 对照和状态回读。
- 增加 macOS 27 descriptor 的 jittered motion vector selector 支持性、实际值回读和显式实验开关 `UFR_METALFX_JITTERED_MOTION_VECTORS`，默认 -1。
- 扩展 MetalFX fixture 的 runtime selector 检查。
- 更新 `cpp_fx_scale` 测试覆盖 effective mip bias。
- 未修改 Spatial 默认输入比例、RCAS 默认策略、Temporal MV 默认正 scale、C++ Temporal Graft 或游戏包内容。

## 验证命令

| 命令 | 结果 |
|---|---|
| `bash tests/cpp-fx-scale.sh` | 通过 |
| `bash tests/metalfx-temporal.sh` | 通过，Apple M4 Pro，真实 GPU fixture |
| Catalyst `clang++ -fsyntax-only` | 通过，`-Wall -Wextra -Werror` |
| Catalyst 临时 dylib 编译、签名和 `codesign --verify --strict` | 通过，输出只写入 `/tmp/ufr-build-audit.XXXXXX.dylib` |
| `git diff --check` | 通过 |
| Il2CppDumper 当前 1.7.2 包体 | 待验证，因 `MetadataRegistration : 0` 在 `Macho64.Search()` 失败 |

## 取证说明

本报告证据由主线命令、现有报告、真实 fixture、SDK 头文件和运行时只读日志完成。
