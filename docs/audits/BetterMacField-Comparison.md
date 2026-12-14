# BetterMacField 源码对标

审计基线取自 2026-11-18（上海时间）的 `dev` 工作树。HEAD 为 `a8f83fe`，工作树另有 51 个修改文件和 123 个未跟踪文件。构建和测试使用该工作树的临时副本，历史提交仅作定位。

参考基线是 [BetterMacField main / 00458882728eaad2e3b6e0cec082deaa9039c493](https://github.com/Shalistera/BetterMacField/tree/00458882728eaad2e3b6e0cec082deaa9039c493)，2026-11-18 拉取并与远端 HEAD 对账。审查范围包含公开源码、启动器、配置、架构、使用说明、资源边界、验证记录和全部公开自动化测试。查询时有 0 个开放 Issue 和 1 个 [已关闭的源码发布 Issue](https://github.com/Shalistera/BetterMacField/issues/1)。维护者私有构建输入没有发布，完整光影与植被功能的运行证据来自 [上游验证记录](https://github.com/Shalistera/BetterMacField/blob/00458882728eaad2e3b6e0cec082deaa9039c493/docs/validation.md)。上游 14 项公开 Python 检查在本机通过。

本项目结构以 [主插件入口](../../UnityFPSResolutionUnlocker.mm)、[分辨率与 LOD 守卫](../../UFRResolutionGuard.mm)、`UFR*.hpp` 功能模块、`configs/` 配置、`tools/` 证据与部署工具和 `tests/` 夹具为主。PlayCover 加载独立 Catalyst 插件，游戏设置页通过已有 Lua 状态接入 FX 与 FG。国际服安装以 `com.gryphline.endfield.ios` 为目标。现装包只读核验为 1.6.3，UnityFramework ARM64 UUID 为 `40B9C954-0207-3FD5-9E81-E387D087D480`。

状态中的“历史实机”表示相应版本或运行 PID 已留档。当前工程的构建、CPU、GPU 夹具和实际游戏证据分别记录。

| 功能/模块 | BetterMacField 证据 | 本项目证据 | 当前状态 | 差距与风险 | 优先级 | 处理方案 |
|---|---|---|---|---|---|---|
| 1. 输出分辨率与渲染比例 | `src/display.inc:54,104,235,249` 的输出档与真实分辨率请求 | `UFRRenderPrecision.hpp` 的原生尺寸请求及 `UFRNativeResolutionGuard.hpp` 的版本守卫。历史 3024×1890 是具体 PID 证据 | 已实现，部分历史实机 | 原生 surface 切换曾影响生命周期。缺跨场景和尺寸矩阵 | P1 | 保留现行默认及守卫，回归尺寸、退出和重启 |
| 2. Spatial、Temporal、TAAU | `src/native_spatial.inc`、`src/native_taau_metalfx.inc`、`src/display.inc:262` | `UFRCPPSpatial.hpp` 的 MetalFX 编码和末端纹理替换，`UFRMetalFX.hpp` 的 Temporal 工厂与探针，`UFRRenderPrecision.hpp` 的 TAAU/比例控制 | 已实现，Spatial 有历史 GPU 证据 | 当前 Spatial 像素、模式往返与 Temporal 垃圾回收需分开验收 | P1 | 用现有 GPU 夹具验证，保留当前渲染入口 |
| 3. 运动矢量、深度、jitter 与资源生命周期 | `src/native_temporal_size.inc:45` 和 `temporal_alignment.inc`，上游记录早期异步断言及 scaler 复用 | `tools/UFRGameFrameInterpolationStream.hpp`、`UFRFrameInputPolicy.hpp` 和 `tests/fi_stream_lifetime_tests.mm` | 已实现，部分验证 | 游戏视角、运动矢量符号、动态尺寸与重建需同条件视觉回归 | P1 | 独立生命周期和数值回归，禁止移植历史偏移 |
| 4. 锐化、抗锯齿、拖影与对比往返 | `src/display.inc:375`、`src/menu.inc:33`，上游记录 ⌘G 往返及 Spatial 拖影限制 | `UFRFXSettings.hpp:71`、`UFRCPPSpatial.hpp`、`tests/cpp_spatial_pixel_verification_tests.py` | 部分实现 | FX 切换有控制入口，公开基线缺同镜头多档锐化和完整 A/B 交互证据 | P2 | 以固定相机和同负载核对，确认收益后再扩展控制 |
| 5. 角色自阴影、光照与阴影滤波 | `src/graphics_mode.inc:320,334` 的自阴影控制与 Volume | `UFRLightingQuality.hpp:1009,1345`、`UFRCSMQuality.hpp`、`tests/csm-quality.sh` | 已实现部分路径 | 现有 AB 接口参数及 CSM 策略有夹具，角色自阴影和高光缺场景级对照 | P2 | 按游戏支持参数和 GPU 实证分项采样 |
| 6. GTAO、接触阴影、SSR、角色高光 | `src/official_gtao_runtime.inc:87`、`official_contact_runtime.inc:42`、`metal_ssr_history.inc`、`character_skin.inc` | `UnityFPSResolutionUnlocker.mm:217`、`UFRLightingQuality.hpp:1009`、`UFRMetalProbe.hpp` | 部分实现 | 参考使用独立着色程序和场景输入，当前激活游戏原生设置不保证等同的 pass、输入或画质 | P2 | 复用已授权且本机已有路径，先取得逐项 GPU 证据 |
| 7. 移动端与 PC 画质、LOD 与流送 | `src/scene_lod.inc:5,20,40,48` 及 archive/运行记录 | `UFRQuality.hpp`、`UFRHGLODBias.hpp`、`UFRNativeSceneStreamingGuard.hpp:139` | 已实现，需长测 | 游戏驻留、释放和换图行为需要观测，数值一致仍可能产生不同场景输出 | P1 | 保留当前原生请求回读和版本门禁，复测地形与换图 |
| 8. 草密度和缺失植被 | `src/menu.inc` 的 Grass 参数，`src/scene_vegetation.inc:164` 的事务路由，上游记录 51,563 实例、1,054 分块 | `UFRNativeSceneStreamingGuard.hpp` 提高流送范围。项目树无等效静态实例恢复入口 | 实例恢复缺失 | 提高流送半径无法恢复未纳入场景的数据。完整复建需要每版本的合法输入、布局和恢复证据 | P2 | 保留已装原始场景资源，待具备输入和事务夹具再实施 |
| 9. Unity 原生 FPS 和刷新请求 | `src/background_perf.inc:8,14,31`，上游 720p、50% 短测 ~81.2 FPS | `UnityFPSResolutionUnlocker.mm:119,811,842` 的实际目标读回，`tools/UFRFramePresent.hpp` 的呈现策略 | Unity 已实现，原生刷新对标缺证 | 常规非 FG 的持续 120 Hz 实际收益未验证 | P1 | 保留目标与实际指标，先采原生渲染/呈现 A/B |
| 10. 前后台及帧时间 | `src/background_perf.inc:47` 有可选 15 FPS 限制 | `tools/UFRFramePacer.hpp`、`tools/UFRGameFrameBridge.hpp` 的 FG 定时和终止状态 | 部分实现 | FG 停等与通用后台生产限帧属于不同调用链 | P2 | 通用后台限帧需要前台恢复、暂停和供帧上限联测 |
| 11. 真帧、插值帧、GPU completion 与 drawable | 上游 `display.inc` 走超分，公开树无等效插帧提交器 | `tools/UFRGameFrameBridge.hpp`、`UFRCompletionPresent.hpp`、`UFROffscreenPresent.hpp`，另有 11-15 场景归档 | 本项目已有更完整方案，运行收益仍需核对 | 配置、编码、完成、呈现回调和同负载收益分别取证。人工夹具可证明管线 | P0 回归 | 按控制器、时序、数值、Drawable GPU 夹具逐层验收 |
| 12. 键鼠、捕获、镜头、交互与特殊场景 | `src/input_native.inc`、`input_bridge.inc`、`mouse_buttons.inc:34`，滑索修复有国际服实测 | `UFRDesktopMode.hpp:713,974,1063,1191`、`UFRDesktopInputSystem.hpp`、`tests/desktop-input.sh` | 已实现多条路径，特殊交互待验证 | 可独立运行的输入层与保留旧插件的日常档案存在重叠场景，滑索、对话及地图仍需实测 | P1 | 输入策略 fixture 加上逐场景验证，沿用单一键鼠所有者 |
| 13. 按键重映射与持久化 | `src/keyboard_settings.inc:40` 有可接入页面，国际服显示 48 项。上游尚无重启保存复核 | `UFRDesktopInput.hpp`、`UFRDesktopMode.hpp` 的输入路径，README 记录可独立保留旧插件 | 功能不完整 | 缺本项目自有的完整编辑、游戏生效和重启闭环 | P1 | 待实际工况输入和冲突测试具备后实现原生持久化 |
| 14. 原生启动器与状态一致性 | `launcher/main.m`、`launcher/features.json`、`src/settings.inc`、`src/menu.inc:236` | `install.sh`、`configs/`、`UFRFXSettings.hpp:31,50,105` 和状态文件 | 局部实现，独立启动器缺失 | 通用 JSON 为启动快照，FX/FG 单独持久化。缺统一管理与命令确认 | P1 | 先打通兼容性、部署与故障预检，再考虑新原生 UI |
| 15. 国际服、国服和版本隔离 | `launcher/main.m:81,82`，两服状态隔离与版本测试 | `install.sh:12` 的 bundle 门禁及 `UFRNativeBuildProfile.hpp:17` 的运行期 UUID 门禁 | 部分实现，国服不适用当前发布 | 标准安装路径仅检查 bundle，更新或重新打包后可能到运行期才显露问题 | P1 | 提前报告版本、二进制和 UUID，保障现用国际服路径 |
| 16. 安装完整性、备份与恢复 | `validatePackage`、`displaySettings`、`bettermacfield.py:125` 有恢复记录及测试 | `install.sh` 的签名、备份与原子替换，`tools/install_dualsense_candidate.py:51,79,91` 的校验和 VFS 证据 | 功能存在，候选安装安全门缺陷 | Python 优化模式会移除所有 `assert`。全文件读入增加大载荷的峰值内存 | P0 | 以显式运行时校验替换断言，流式摘要，使用临时游戏包夹具测试失败路径 |
| 17. 构建、签名、诊断和溯源 | `build_release.py`、`launcher/main.m:82` 组件哈希，公开树缺完整光影输入 | `build.sh`、`build-resolution-guard.sh`、`tests/run.sh` 及各功能状态 JSON | 已实现，构建身份漏项 | 主插件实际包含的 `UFRDesktopInputSystem.hpp` 未列入手工 SHA 输入，修改可得到相同来源指纹 | P1 | 纳入真实编译依赖和本地载荷，回归缺失依赖、输入覆盖和签名 |
| 18. 原生生命周期、Hook 兼容性与重复初始化 | `src/core.m`、`engine.inc` 和架构文档中的签名/指令门禁 | `UnityFPSResolutionUnlocker.mm:790`、`UFRResolutionGuard.mm`、`UFRNativeTrace.hpp`、`tests/lifecycle.sh` | 已实现，部分验证 | 任一客户端更新须重新从 ABI、方法签名、运行参数收集证据。重复启动和异常退出需分开验证 | P0 回归 | 以 Catalyst 假主机和独立生命周期夹具回归 |
| 19. DualSense、纹理、RT 与 Discord | 上游公开树聚焦图形与键鼠，未见对应扩展 | `UFRDualSense.hpp`、`UFRPCTextureDraw.hpp`、`UFRRayTracing.hpp`、`UFRDiscordPresence.hpp` 和各自夹具 | 本项目范围更广，能力按子项验证 | PC 载荷的驻留成本及第三方内容边界需要独立记录 | P1 回归 | 保留各自现有开关，执行现有 CPU/GPU 测试 |
| 20. GPU 性能、内存与长期稳定性 | `src/metal_timing.inc`、上游短测与已知限制 | `UFRGPUHUD.hpp`、`UFRShaderTiming.hpp`、`UFRMemorySnapshot.hpp` 及 FG 证据 | 缺同条件验证 | 两边环境、设备、分辨率和游戏负载不同，短测无法直接量化优劣 | P1 | 报告独立 GPU fixture 结果，实机用固定视角和档位取得 CPU/GPU 分位与呈现计数 |
| 21. 素材许可与占位入口 | `NOTICE`、`docs/ios-resource-reuse.md`，PC 模型和 EFMI MOD 仍是占位 | `docs/artifacts.md` 与 `.gitignore` 定义本地载荷边界 | 占位功能不建议引入 | 完整快照含本地资源。上游 MIT 覆盖集成源码，游戏导出物按各自条件处理 | P3 | 记录来源与资源条件，沿用本地分发边界 |

## 实施门槛

- 先以临时文件和假 Catalyst 主机复现部署校验、构建溯源与运行回归。
- 修复在本仓库正常入口生效。新增测试由失败用例驱动，并在独立副本签名构建。
- 高风险图形改动需要实际输出或生命周期证据，已验证的 Spatial 和 FG 路径优先回归。
- 工作树既有改动和历史审计保留。真实游戏安装和用户数据仅用于已授权且可逆的验证，现有资源包采用只读检查。

## 第二轮进展

第 11、20 项的独立窗口已打通 Managed Drawable 的 GPU-only 复制与实际呈现，最新严格重跑仍未达到节奏门槛。第 12 项修复 Quartz 捕获重复计数及内置键鼠的失焦回收，第 10 项在现用客户端取得隐藏和恢复前台的证据。第 15、16、17 项取得真实国际服部署、编译来源核对和恢复结果。旧合成包的系统拒绝已有操作和 errno 诊断。第 19 项增加公开 Bank 合成解析回归。首轮九项的关闭情况见 [第二轮验收](Second-Round-Validation.md)。

后续逐帧 MetalFX 试验中，第 11 项通过 AppKit 定长和产品调度验收。Catalyst 曾严格通过一次，后续构建在窗口预热或成对节奏上失败。第 20 项依然缺长跑和相同游戏工况证据。

第 11、20 项的最新对照显示，独立窗口可达到接近 120 Hz，国际服标题页仍会出现候选大量丢弃或连续未呈现。夹具通过的时隙保留实验因真实客户端回归而撤回。剩余生产呈现和长跑状态见 [第二轮验收](Second-Round-Validation.md)。

第 20 项补充一项可量化的独立窗口优化。产品呈现器少持有三张闲置纹理，3024×1890 自有纹理峰值减少 68.25 MiB。尚需实机固定场景复验整体内存、帧率和运行时间。

第 10 项取得同次 Unity 调用的前后读数。国际服标题页请求 15 后仍为 120，备用渲染间隔接口在该客户端不可用。第 14 项补齐 FG 偏好保存后的 UI 回读、启动加载及构建身份，原生和 Lua 回归均执行。游戏设置页和统一启动器仍待验收。见 [第二轮验收](Second-Round-Validation.md)。

第 10 项追加了经实际 1.6.3 UUID、delegate 和声明类型校验的显示链回退。AppKit 和签名 Catalyst 独立窗口均实测 15 Hz 实际回调并恢复到 60 Hz。真实国际服的触发、呈现与前后台联合验收仍待通过。见 [第二轮验收](Second-Round-Validation.md)。

第 12 项的内置桥增加 Legacy 签名校验、输入接管就绪条件、部分 Hook 恢复和触摸回退，数字键映射按 HID、Legacy 与 Input System 的真实顺序修正。原安装仍加载独立键鼠插件，滑索、对话、地图和重新绑定仍需实际客户端取证。第 11、20 项在 3024×1890 国际服标题页取得 10,030 张源帧和 5,932 张生成帧的实际呈现，约 90.01 Hz 后发生配对时序退出。复位后的短窗口可超过 115 Hz，持续验收仍待通过。见 [第二轮验收](Second-Round-Validation.md)。

第 10 项在国际服 1.6.3 触发显示链回退，范围实际读回 `[15,15,15]`，隐藏期间插帧资源排空，回前台后重新呈现。窗口可见且失焦时的实际帧率仍待验证。见 [第二轮后台与插帧恢复实测](Second-Round-Validation.md#国际服后台显示链与插帧恢复)。

第 12 项新增独立签名 Catalyst 取证，自动点击到达 UIKit 间接指针，GameController 和 Quartz 原始按钮观测仍无读数。第 14 项复现并修复同一控制器重建开关模板时 FX、FG 保存回调失效。见 [自动输入与设置页重建](Second-Round-Validation.md#自动输入投递与设置页重建)。

第 14 项新增国际服原生启动器，共用项目已有持久化格式与客户端验真。通过隔离窗口的编辑、保存、进程状态和退出清理测试，通过现用国际服 1.6.3 的只读识别。真实游戏设置往返及 PlayCover 启动协调仍有差距。见 [启动器验收](Second-Round-Validation.md#原生启动器与配置往返)。

第 11、20 项随后定位并修复产品候选的入队时间类型错误。相同国际服标题页和分辨率的一分钟对照中，生成帧实际呈现 2,590 → 3,528，整体有效呈现 102.95 → 117.60 Hz。修复后的 159.93 秒累计含加载阶段且有 156 次配对时序偏差。存档负载和视觉稳定性继续独立验收。见 [第二轮验收](Second-Round-Validation.md)。

## 第三轮：PC 包体对齐、远景丢失修复与 BetterMacField 0.4.0 补强（2026-11-24）

本轮对标本地 PC 包体（`<ENDFIELD_PC_DIR>`）与 BetterMacField `main`（`0045888`，0.4.0），补齐了以下差距并修复远景建筑异常丢失：

| 项目 | 根因/差距 | 本轮落地改动 | 边界与说明 |
|---|---|---|---|
| 远景模型异常丢失（矩阵第 7 项） | `UFRDistanceQuality.hpp` 默认将全部 0..34 artTag bias 压至 `0.125`、强设 `lodBias=8`、`HLODUnloadDistance=10000`，且 `max-quality.json` 开启 `UFR_DISTANCE_FORCE_LOD0=1` 与激进流送半径，破坏 `Default`/`HLOD0` 切换 | 新增 `UFRSceneLOD.hpp` 移植 BetterMacField `scene_lod.inc` 官方 PC `Streaming` 四参数（`pc-medium` 128/128/384/128、`pc-high` 160/160/512/128、`restore`）与 `UpdateNeedProcessChunkGridSet()` 刷新及回读回滚；默认关闭旧激进覆写（保留 `UFR_LEGACY_AGGRESSIVE_LOD=1` 显式开关）；同步修复 `cfg_effects_force()` 与 `ufr_csm_force_enabled()` 不受连带关闭 | 需在重启加载新版 dylib 后的实机远景视角完成视觉复验 |
| PC 设置页对齐与 Apple Metal 选项（矩阵第 1、2、4、14 项） | 旧 `UFRFXSettings.hpp` / `UFRRenderPrecision.hpp` 硬编码 `3024×1890`，5K 屏幕（如 `4988×2806`）下 UI 卡 `pending=true`；仅暴露 2 个写死文案的开关 | 新增 `UFRGraphicsSettingsPreference.hpp` 与 `UFRPCSettings.hpp`，升级 `UFRFXSettings.hpp` / `UFRFXSettingsLua.hpp`：解除 `3024×1890` 硬编码动态适配真实屏幕尺寸；视频设置页接入 MetalFX 模式（关闭 TAAU / Spatial / Temporal）、渲染比例（100/75/66.7/58.8/50%）、Metal 帧生成、Metal 光追状态、帧率上限、后台限帧、场景 LOD、阴影精度、角色自阴影、GTAO、接触阴影、植被密度、锐化模式、自定义按键页与 PC 原生设置解锁；显式隐藏 `video_rendering_scale_mobile` 及非苹果项 `video_quality_dlss_mode` / `video_quality_dlssg_mode` | 不照搬 DLSS/FSR/Reflex；Catalyst 已知崩溃的 SSR 继续保持安全门控；兼容国服与国际服 bundle 校验 |
| 角色自阴影、阴影精度、植被密度、锐化（矩阵第 4、5、8 项） | 缺少全局角色自阴影 Volume、四档植被密度、锐化控制与阴影精度设置页联动 | 在 `UFRPCSettings.hpp` 接入 `HGCharacterVolume.charSelfShadowQualityMode=AlwaysOn` 可逆 Volume、`CSMTileResolution|ShadowMap` / `CharacterShadowMapResolution|ShadowMap`、`GrassGlobalSparsity|Grass` 四档（联动 `UFRDistanceQuality.hpp`）、`1K/2K/4KSharpenStrength|TAAU` 与 `SharpenEnabled|PostProcess` | 独立静态树 405 MiB 场景包（51,563 实例）涉及外部 PC 分块导出与 15 GB 体积约束，暂不合入仓库，保留参数密度控制 |
| 前台 120 FPS 解锁与后台 15 FPS（矩阵第 9、10 项） | 原实现仅在后台 15 Hz 使用 `CADisplayLink`，前台 120 FPS 未同步 `preferredFramesPerSecond` 与 `preferredFrameRateRange` | 扩展 `UFRFramePacingPolicy.hpp` 与 `UnityFPSResolutionUnlocker.mm` 统一 `CADisplayLink` 控制器，前台显式目标（30/120 Hz）同步更新 `preferredFramesPerSecond` 与 `preferredFrameRateRange`，后台自动降 15 Hz，关闭/恢复默认时仅还原自有 range | 实际帧率取决于显示器刷新率与场景 GPU 负载 |
| 键鼠滑索左右键与 `anyKey`（矩阵第 12、13 项） | `UFRDesktopMode.hpp` 未覆盖 `Input.get_anyKey`/`get_anyKeyDown` 与 `KeyCode.Mouse0..6` 到鼠标状态桥接；缺少原生 48 项按键页解锁 | `UFRDesktopInput.hpp` 与 `UFRDesktopMode.hpp` 补齐 `KeyCode.Mouse0..6` 映射及 `get_anyKey`/`get_anyKeyDown` hook，失焦统一清零；`UFRPCSettings.hpp` 移植 `gameSetting_key_hint`（48 项）前置规则校验、解锁与完整回滚 | 保持单一键鼠所有者约束；存在旧 `libUnityDesktopMode.dylib` 时不争抢输入 |

