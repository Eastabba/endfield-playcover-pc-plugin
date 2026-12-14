# Mac Catalyst 画质增强与 GPU 渲染验收记录

日期：2026-10-25（Asia/Shanghai）
目标：`com.gryphline.endfield.ios`，Mac Catalyst arm64 1.6.3

## 产物与安装

- 新构建：[`libUnityFPSResolutionUnlocker.dylib`](../libUnityFPSResolutionUnlocker.dylib)，arm64 Mach-O，`LC_BUILD_VERSION platform=6`，最低 Catalyst 15.0。
- 当前安装与工作区 SHA-256：`5651fc7835a73e66965edec99ddc0a3533830ad2273eac6d8b0de68d3613c70d`。
- 构建源清单：[`build-manifest.json`](../build-manifest.json)，当前 source SHA `931ac82573b34d77aee38ccc05ce23d9d10f9b2b31c7a1b67206cd1cf331375d`。
- 已经通过 `install.sh` 原子安装到 PlayCover 的 `Frameworks/UserPlugins`，安装前目标大小/sha/hardlink 已记录，安装后目标 `nlink=1`、字节与构建产物相同；旧 `libUnityDesktopMode.dylib` 保留。
- 安装备份：`.ufr-backups/installed-20261024-150049-87438/libUnityFPSResolutionUnlocker.dylib`，SHA `8d3f9101bccaa3af204a0864736a395bc5b106ef7979131ece6cb3a4748bf2c6`。
- SSR 安全门版本的历史安装回滚副本仍保留在 `.ufr-backups/installed-20261024-191516-43721/`；`d43a376b…` 是旧运行证据，本轮最终新构建已更新为 `5651fc7835a73e66965edec99ddc0a3533830ad2273eac6d8b0de68d3613c70d`。

## 用户报告“崩溃”后的现场复核（PID 73882 / 77214）

- 先保留了 PID `73882` 的现场。它在用户报告时仍然是存活的 Endfield 进程，已经进入可交互场景；没有与该 PID/时间匹配的新 `DiagnosticReports/Endfield-*.ips`。现场状态显示 PC pack managed 上传已完成 `1,917,742,160` 字节、`materialIndexMatches=18`，但 `bindingCompleted=0`，所以没有把它报告成画质收益。
- PID `73882` 随后通过 Endfield 应用菜单退出，配置没有继续留在实验档。`validation/20261024-pc-texture-scene-fast/` 保存了精简状态快照和最后 512 KiB 日志；该实验已明确关闭 PC 纹理、SSR 和原生 1× MetalFX。
- 从 PlayCover App 库重新启动安全配置得到 PID `77214`。它已运行约 8 分钟仍存活，`targetFrameRateCurrent=120`、`vSyncCurrent=0`，Metal 受控 Spatial 路径 `encoded=completed=55,933`、`failed=false`，最近 presented-time 约 `104.1 Hz`；SSR policy 显示 `ssrRequested=false`、`ssrEnabledByPolicy=false`。状态和有界日志在 [`validation/20261024-safe-77214`](../validation/20261024-safe-77214)。这证明当前安全档没有在登录/标题阶段复现退出，但尚未替代用户最终从登录页进入场景的长时验收。
- 随后把日常档的 `UFR_PRECISION_NATIVE_RES` 从 `1` 改为 `0`，只关闭直接 Catalyst surface 重建，保留 `UFR_PRECISION=2`、HGCamera/Spatial、质量、LOD、纹理、RT、DualSense 和 120 FPS。PID `81466` 通过 PlayCover UI 重启后已进入真实可交互场景；CUA 画面显示两名角色和场景，HUD 为 `3024×1890`、瞬时约 `117 FPS`、Metal 约 `3.03 GB`。运行约 9 分钟后仍存活、没有新的 Endfield `.ips`；目标帧率读回 `120`、vSync `0`，但长窗口 presented-time 已降到最近约 `63.7 Hz`、生命周期约 `80.4 Hz`，Metal command buffers `171,139` 完成且错误 `0`。证据在 [`validation/20261024-safe-81466`](../validation/20261024-safe-81466)；该结果是当前最接近用户“登录页进场景不崩”的安全回归证据，但它也证明最高质量档不能把目标值当成实际 120 FPS，DualSense 物理手感和 RT 可见像素仍需用户验收。
- PID `81466` 使用的当前 live config SHA 为 `ef8d4103de253e85ffee5a7d9966922a3951052a86adf5e30cef1d463d73a31`；后续从 PlayCover 重启时应继续使用这一 native-surface-off 档。旧的 `8536bce6…` SHA 只代表前一轮实验结束时的安全配置快照。
- 回滚后的 PID `87723` 当前安全档已经显示真实的游戏 Spatial GPU 路径：Metal HUD 明确显示 `Scaling Input Res 2016×1260`、`Scaling Target Res 3024×1890`、`Scaling Spatial`；`ufr-fx-settings.status.json` 的 native game Spatial evidence 为 `encoded=completed=18,696`、`failed=false`、`gpuTimingValidCount=18,696`。这说明 FX 并没有全部关闭，但它是游戏自带的 2016×1260→3024×1890 重建；插件自己的 `UFR_METALFX=1` graft 仍关闭，不能把它报告成全分辨率原生渲染。当前配置 SHA 仍为 `ef8d4103…`。
- 为回应“之前 FX 更清晰”的对照，临时复现了 `UFR_METALFX=1`、`UFR_METALFX_INPUT_SCALE=0.75`、`UFR_PRECISION_NATIVE_RES=1`、PC/SSR 关闭的 PID `85348`。日志确实读到 `HGCamera 3024×1890 → 2268×1418`，但没有 `production Spatial graft armed` 或 plugin completion；随后 presented-time 降到最近约 `19.7 Hz`，进程在约 7 分钟后消失且没有匹配新的 `.ips`。这条“更清晰”路径在当前构建应标为 **BLOCKED**，不能留在日常配置。证据在 [`validation/20261024-metalfx-native075-recheck`](../validation/20261024-metalfx-native075-recheck)。实验后已恢复安全配置，并从 PlayCover UI 重启为 PID `87723`。
- 系统现有最新可对应的 Endfield `.ips` 是 `2026-10-24 17:51:46`、PID `17045`、`EXC_BAD_ACCESS`，栈顶位于 UnityFramework 的 DisplayLink 主线程；它加载的是旧插件 UUID `9ECE…`，不是本轮安装的 UUID `3F50…`。因此这份报告只能作为历史线索，不能冒充 PID 73882/77214 的精确根因。当前没有证据支持把这次报告归因给 PC pack、SSR 或 MetalFX。

## 本轮新增实现

- `UFR_EFFECTS=0` 遵循游戏；`UFR_EFFECTS=2` 在 `UFR_DISTANCE=2` 且非 observe 时，通过真实 HG `SettingParameter<T>.Override` 和 `MarkFeatureDirty` 请求 GTAO、接触阴影，并禁止 HDPLS 屏幕空间降分辨率。SSR 仍保留真实 wrapper 调查代码，但默认关闭；只有同时设置 `UFR_SSR=1` 和 `UFR_SSR_UNSAFE_EXPERIMENT=1` 才进入实验路径。
- `UFR_SSR_SAMPLES` 限制为 16–128，效果等级 2 只提高低于上限的实际包体采样值，不降低游戏更高请求。
- 这次新增的 SSR 安全门来自匹配 PID `26752` 的登录→场景运行证据：`ssrEnable.Override(true)` 后约 0.8 秒进程消失，随后没有插件栈帧；关闭 SSR 后同一高画质族配置重新进入交互场景并持续运行。旧配置中缺失 `UFR_SSR` 时的默认值也改为关闭，避免实验档泄漏到生产档。
- `ufr-lighting.status.json` 增加 `effectPolicy`，明确 CPU wrapper 证据与 GPU pass/像素证据分离。
- PC 纹理状态增加 `gpuDrawEvidence` 与 `renderedImprovementEvidence`。即使替换纹理完成 draw，也继续保留 `renderedImprovementVerified=false`，避免把绑定或上传冒充可见收益。
- 上一轮全画质实验保存在 `configs/max-quality-experimental.json`，其中的 `UFR_EFFECTS=2`、`UFR_SSR_SAMPLES=64`、MetalFX、精度和 PC pack 不再作为默认运行档；默认 `configs/max-quality.json` 与 `configs/stable-core.json` 只保留核心功能。

## 最新原生 3024×1890 A/B（PID 97089）

- 为解释“MetalFX HUD 显示了 3024×1890 但画面仍糊”，保留同一安全配置，只把应用容器的 `UnityFPSResolutionUnlocker/fx-settings.json` 从 `enabled:true` 暂时改为 `enabled:false`。这是游戏自己的 FX 偏好，不是 capability 标志；`enabled:true` 会在进入场景时调用游戏原生 `two_thirds + Spatial` 控制器。
- FX 开启对照的 PID `93056` 日志明确记录 `request=two_thirds`，随后 `HGCamera.sceneRTSize=2016×1260`，Metal 目标同时出现大量 `2016×1260` 颜色/深度纹理。它证明了真实 GPU 重建在执行，但输入只有约 2/3，不能把 HUD 的目标分辨率当作原生精度。
- 最终新 SHA 的 FX 关闭 PID `97089` 日志记录 `request=native sceneScale=1.200000048`；持续运行快照已达到 `59755` 个完成 command buffer、`errorCommandBuffers=0`、近期 CPU present 约 `117.7 Hz`。颜色与深度 render-target 只出现 `3024×1890`（另有 UI 小纹理），没有 `2016×1260`；`ufr-fx-settings.status.json` 读回 `requestedEnabled=false`、`controllerActive=false`。证据保存在 [`validation/20261025-fx-off-native-3024`](../validation/20261025-fx-off-native-3024)，其中 `*.pid97089` 是最终新构建快照。
- 结论：当前客户端上，游戏 Spatial FX 是真实路径但会牺牲输入精度；在“清晰度优先”的最高可用档，原生 3024×1890 优于 2016×1260→3024×1890 Spatial。此 A/B 没有生成新的 Endfield `.ips`，进程持续运行；FX 偏好目前保留为 OFF 以避免默认回到模糊路径。若用户明确要 Spatial，只需把该偏好改回 `true`，但验收应标为“真实重建、输入 2016×1260”。
- 同一轮还验证了 `HGResolutionSettings.UpdateMaxResolution` 的策略 hook：当前 ARM64 首指令是 `0x58000050`（LDR literal），安全入口安装器拒绝安装，运行时 `resolutionPolicy=false`。因此已撤掉 policy-only 实验开关，没有留下无效配置伪装。

## SSR 闪退修复与安全档 PID 41421

- 崩溃前配置副本和按 PID 截取的日志保存在 [`validation/20261024-crash-ssr-26752`](../validation/20261024-crash-ssr-26752)。该目录中的运行日志最后依次为 `lighting.apply_generic`、`ssrEnable override accepted`、`lighting.tick`、Metal snapshot；没有后续插件帧。现有 `.ips` 报告的内容 PID 是 `17045`、时间是 `17:51:46`，与 PID 26752 不匹配，因此没有把它冒充成这次闪退的精确调用栈。
- PID 41421 运行时加载的安全门构建 SHA 为 `ea23bd44527f60749f862eb05cb3633e55236f4e71f9e72caa8c2ef093691a65`；随后以同一功能代码和最新源清单重建为当前安装 SHA `17755f42c8a98e0161f59c7dbbe9604c416ad50f0aa05e114a637206af98e2f5`。容器配置写入 `UFR_SSR=0`、`UFR_SSR_UNSAFE_EXPERIMENT=0`，同时保留 `UFR_EFFECTS=2`、`UFR_CONTACT_SHADOW=1`、`UFR_GTAO=1`、精度/原生分辨率、LOD0、纹理、RT、120 FPS 和 DualSense。
- 按 PlayCover App 库启动的 PID `41421` 在 `19:01:20` 启动，日志持续到 `19:07:19`，期间进程仍在运行、没有 `19:01` 之后的新 Endfield `.ips`。实际截图显示已进入可交互场景，HUD 读到目标窗口 `3024×1890`、Metal 约 `3.20 GB`，MetalFX 面板显示真实输入 `2016×1260`、目标 `3024×1890`、Spatial；这证明场景渲染和 MetalFX UI/路径都在运行，但不把 UI 数值单独当作画质收益证明。
- 同一 PID 的 `ufr-lighting.status.json` 显示 `contactShadowEnableParam.currentValue=true`、`gtaoEnable.currentValue=true`；`ssrEnable.overrideAttempted=false/currentValue=false`，`effectPolicy.ssrEnabledByPolicy=false`。SSR 现在应标为 **BLOCKED（Catalyst 场景生命周期中开启后可复现退出）**，不是 VERIFIED。
- PID 41421 的实际 presented-time 最近窗口约 `17.2 Hz`（生命周期约 `37.1 Hz`，大量 skipped/unpresented），而目标帧率读回仍为 `120`、vSync 为 `0`。因此 120 FPS 解锁能力仍保留，但本次“最高画质安全档”的实际性能只能标为 **PARTIAL**；不能把目标值报告成实际 120 FPS。
- 最终安装 SHA `17755f42…` 又通过 PlayCover UI 启动为 PID `45690`；日志明确加载 `diskSHA256=17755f42…`、`sourceSHA256=408a29…`，SSR 安全策略为 `ssrRequested=false/ssrEnabledByPolicy=false`。该进程持续约 5 分钟，无新的 Endfield `.ips`；真实 HGCamera 读回先出现 `3024×1890`，随后游戏自己的 Spatial 路径切到 `2016×1260`，状态快照保存于 [`validation/20261024-final-45690`](../validation/20261024-final-45690)。这次最终 SHA 运行停留在标题/加载界面，不能替代 PID 41421 已进入交互场景的画面证据。

## 最新安全档场景复测（PID 55831）

- 配置恢复后再次从 PlayCover App 库启动最终安装 SHA `17755f42…`，运行配置为 `UFR_SSR=0`、`UFR_SSR_UNSAFE_EXPERIMENT=0`、`UFR_PC_TEXTURES=0`、`UFR_METALFX=0`，同时保留 `UFR_EFFECTS=2`、精度/LOD0、普通高清材质、RT、120 目标和 DualSense。
- PID `55831` 经过登录/加载后进入真实可交互场景，日志读到 `UnityEngine.Camera objects=6 applied=5`、`HGCamera.sceneRTSize=3024×1890`，随后游戏 Spatial 路径为 `2016×1260 → 3024×1890`；现场截图显示角色、HUD 和场景，Metal HUD 读到 Metal 约 `3.17 GB`。进程运行约 3 分钟后通过 Endfield 应用菜单退出，没有新的 Endfield `.ips`。
- 该运行的实际帧率窗口约 73–80 Hz，`targetFrameRateCurrent=120`、`vSyncCurrent=0`；这进一步确认解锁能力仍在，但高画质场景的稳定实际帧率不能报告为 120 FPS。证据：[`validation/20261024-safe-55831`](../validation/20261024-safe-55831)，截图为 [`interactive-scene.png`](../validation/20261024-safe-55831/interactive-scene.png)。

## 原生 MetalFX 1× 场景生命周期复测（PID 60317）

- 仅把 `UFR_METALFX=1`、`UFR_METALFX_INPUT_SCALE=1.0` 打开，其他安全档设置保持不变；通过 PlayCover UI 启动最终 SHA `17755f42…`。PID `60317` 的 HGCamera taau/scene/final RT 读回为 `3024×1890`，并曾进入真实交互场景。
- 独立复核确认：1.0 输入时插件自己的 Spatial graft 没有 armed/encode work；日志中出现的通用 Spatial 行不能当成插件 GPU completion。这个实验实际是在比较原生 3024×1890 输入路径，不是已完成的 MetalFX 放大任务。
- 该实例在场景运行约一分钟后出现 CrashSight/Swift fatal，报告异常分配 `13581167626289216` 字节；这是与真实工作集不相称的超大值，按证据应归为 **原生 1×场景生命周期 BLOCKED**，而不是把它归因于正常显存不足。无匹配新的 Endfield `.ips`，现场呈现约 21–27 Hz；同场景 native-1× 与游戏 Spatial 的稳定截图/像素 A/B 未完成。完整复核见 [`validation/20261024-metalfx-native-scene`](../validation/20261024-metalfx-native-scene)。测试后容器配置已恢复安全 SHA `8536bce6…`，`UFR_METALFX=0`。

## 新 PID 69744 的 PC 纹理运行边界

随后保持 `UFR_EFFECTS=2` 并启用 `UFR_PC_TEXTURES=2`、8 GiB 策略预算，通过 PlayCover UI 启动了新的实例。该实例确实加载了 PC pack：`initialized=true`、`mode=2`、`uploadPath=metal-external-async`、解码包字节 `1,917,742,160`，740 条记录中完成了 4 个 native preparation/external wrap；其中 1 条已经到达 `gpu-bytes-verified-render-binding-unverified` 且 GPU byte readback 与源 SHA 相等，3 条仍等待 GPU byte readback，736 条尚未上传到 external texture。

但该实例在 material index 扫描和材质绑定开始前退出：`materialIndexReady=false`、`materialIndexScans=0`、`bindingAttempts=0`、`bindingCompleted=0`，状态快照没有新的 `DiagnosticReports` 与之对应。因此这次运行不能证明 PC 纹理被材质采样，也不能证明画面收益；退出原因目前是 **UNVERIFIED**，不能根据旧的历史诊断报告把它归因成某一种崩溃。原始快照保存在 [`ufr-pc-textures.status.pid69744.json`](../validation/20261024-runtime-effects/ufr-pc-textures.status.pid69744.json)、[`ufr-frame.status.pid69744.json`](../validation/20261024-runtime-effects/ufr-frame.status.pid69744.json) 和 [`ufr.log.pid69744.tail.txt`](../validation/20261024-runtime-effects/ufr.log.pid69744.tail.txt)。

## 场景切换退出的 A/B 结果

- full-PC + `UFR_PC_TEXTURE_EXTERNAL=1` 的 PID 84135 在按下登录页继续后，external async 路径完成了 64 个 native preparation/external wrap；随后在 `HGCamera.sceneRTSize` 从 `3024×1890` 切到 `2268×1418` 的场景切换窗口退出，没有新的 DiagnosticReport。
- 同一高画质配置仅将 external 开关设为 0 后，PID 85368 使用 `unity-managed-fallback`，日志继续出现 scene RT `2268×1418` 和 6 个 live Camera，没有在同一切换窗口退出。这个 A/B 证明 external texture 生命周期是当前已知的场景切换风险点，但不证明 managed PC 纹理已经有可见画质收益；材质绑定仍需后续场景证据。
- 因此当前最高画质预设保留 PC pack、GPU byte/readback 和 draw audit，但默认走 managed upload；external path 只用于隔离实验，不再随游戏场景加载启用。

## PC 纹理 managed 扫描复测（PID 51246）

- 为把“PC 包已经上传”与“游戏材质实际采样”分开验证，临时启用 `UFR_PC_TEXTURES=2`、`UFR_PC_TEXTURE_EXTERNAL=0`，把 material scan interval 降到 30 秒；SSR、MetalFX 和其他高画质参数保持安全档。实例通过 PlayCover UI 启动，最终 dylib SHA 仍为 `17755f42…`，日志中的构建 source SHA 为 `408a29…`。
- PID `51246` 持续约 12 分钟，未生成新的 Endfield `.ips`，并在标题/加载画面持续执行插件帧。managed fallback 解码包和最终 `uploadedBytes` 都是 `1,917,742,160` 字节；第四次扫描发现 `materialIndexMatches=18`，且 18 条纹理均有 `gpuByteReadback.matched=true`。这证明替换纹理内容已经被 Metal 资源创建/读回路径处理。
- 同一最终状态快照显示 `bindingAttempts=91`、`bindingCompleted=0`；匹配条目仍是 `awaiting-mapped-material` 或 `gpu-bytes-verified-render-binding-unverified`，所有 `renderedImprovementVerified=false`。标题/登录画面的约 182 个 live materials 没有携带这些 actor texture 名称，所以扫描没有找到可绑定的现场材质。因此当前结果是 **GPU 上传/字节回读 VERIFIED，材质绑定和可见画质收益 UNVERIFIED**，不能把 PC 包宣称为已经改善角色画面。
- 该实例随后从 Endfield 应用菜单退出，进程确认消失；容器配置已原子恢复为安全 SHA `8536bce6142b22b6cd39dd75169f200f70adf51e84401a4f50a9beb28929dc63`（`UFR_PC_TEXTURES=0`、`UFR_METALFX=0`、`UFR_SSR=0`、`UFR_SSR_UNSAFE_EXPERIMENT=0`）。完整快照在 [`validation/20261024-pc-texture-scan`](../validation/20261024-pc-texture-scan)。

## PC 纹理扫描器限时切片复测（PID 73882）

- 为验证“登录页到真实场景”不会因为一次性扫描阻塞主线程，新增了可配置的 material scan slice：每帧最多扫描 `128` 个对象或 `12 ms`，只在隔离实验档使用；默认安全档仍为 `8` 个对象 / `3 ms`，且 `UFR_PC_TEXTURES=0`。
- PID `73882` 通过 PlayCover UI 进入真实交互场景后，扫描器状态为 `materialIndexScans=3`、`materialIndexMatches=18`、`bindingAttempts=88`、`bindingCompleted=0`，managed PC pack 已完整上传 `1,917,742,160` 字节。进程在现场复核时仍存活，没有新的匹配 `.ips`；该证据只说明扫描/上传路径可运行，不说明材质实际采样或画面改善。
- 复测结束后已停止该实验并原子恢复安全配置；当前 live config SHA 为 `8536bce6142b22b6cd39dd75169f200f70adf51e84401a4f50a9beb28929dc63`。精简证据在 [`validation/20261024-pc-texture-scene-fast`](../validation/20261024-pc-texture-scene-fast)。

## 修复后新构建 PID 88734 的运行证据

- 已将 source SHA `80caa2838a4f23c8975bf9d0e60926028acdf133c515ea939631cbd6b51f365d` 构建为 dylib SHA `a6718b33725811f619a6f08b1c8f19403ca154bc825c7d8bf0c3b4fb6ef0d67a`，并通过 `install.sh` 原子替换到 PlayCover 容器；安装后 `codesign --verify --strict` 和字节 SHA 均通过。
- 该实例从 PlayCover UI 启动，`UFR_PC_TEXTURE_EXTERNAL=0`，日志明确记录 `upload path=unity-managed CreateExternalTexture=1 managed fallback retained`。随后记录了 `HGCamera.sceneRTSize` 从 `3024×1890` 到 `2268×1418`，并扫描到 `UnityEngine.Camera objects=6 applied=5`，已经跨过登录页到场景相机创建窗口。
- 该 PID 没有对应的新 `DiagnosticReports/*.ips`。它在上述场景证据之后从进程列表消失，因此当前证据可以确认 managed 路径避开了 external 路径的已知切换风险，但不能仅凭进程消失判断是崩溃、PlayCover 生命周期结束还是用户关闭。现场快照保存在 [`ufr-pc-textures.status.pid88734.managed-new-dylib.json`](../validation/20261024-runtime-effects/ufr-pc-textures.status.pid88734.managed-new-dylib.json) 和 [`ufr.log.pid88734.managed-new-dylib.tail.txt`](../validation/20261024-runtime-effects/ufr.log.pid88734.managed-new-dylib.tail.txt)。
- 现有唯一相关旧诊断报告 `Endfield-2026-10-23-025033.ips` 属于更早的 PID `29287`，时间和构建均不对应本次运行；它不能用来给 PID 84135、85368 或 88734 归因。

## PC 级高清纹理撤离对照（新构建 PID 92029）

- 为排除 PC pack 的影响，临时通过原子替换将运行配置切到 [`configs/crash-audit-high-no-pc.json`](../configs/crash-audit-high-no-pc.json)，明确 `UFR_PC_TEXTURES=0`；该配置不启动 PC pack、不会走 external 或 managed PC 纹理上传。对照结束后已经把容器配置恢复为 [`configs/stable-core.json`](../configs/stable-core.json)（`UFR_PC_TEXTURES=0`）。
- 当前 SHA `a6718b...` 的 PID 92029 在无 PC 纹理时仍记录了 MetalFX Spatial `2268×1418 → 3024×1890`、场景 RT `3024×1890 → 2268×1418` 和 `UnityEngine.Camera objects=6`，随后进程从列表消失；没有对应的新 `.ips`。原始证据见 [`ufr-no-pc.status.pid92029.new-dylib.json`](../validation/20261024-runtime-effects/ufr-no-pc.status.pid92029.new-dylib.json) 与 [`ufr.log.pid92029.no-pc-new-dylib.tail.txt`](../validation/20261024-runtime-effects/ufr.log.pid92029.no-pc-new-dylib.tail.txt)。
- 因而“撤掉 PC 级高清纹理后就不退出”没有被证实。PC pack 的 external 生命周期仍是一个已复现风险，但无 PC 对照也退出，说明当前退出还有更早或更广的运行时原因；在拿到匹配崩溃报告或更细的进程终止证据前，不把它归因到 PC 纹理、MetalFX、RT 或某个单独 hook。

## 核心保留档（新构建 PID 98138）

- 按用户要求将运行时配置收缩为核心功能：`UFR_HID=1`、`UFR_FPS=120`/`UFR_VSYNC=0`、`UFR_RT=1`/`UFR_RT_FORCE=1`/`UFR_RT_MSL=1`，以及普通高分辨率材质 `UFR_TEXTURE=2`、`UFR_TEXTURE_CODE=1`、`UFR_TEXTURE_FORCE_ALL=1`。当前配置明确关闭 `UFR_PC_TEXTURES`、MetalFX、`UFR_PRECISION`、质量档位、LOD/远景流送、SSR/GTAO/接触阴影和 CSM 加强。
- 当前 SHA `a6718b...` 在该核心档下完成主线程初始化，日志确认纹理模式 `2`、全 mip 请求、4096 MB 纹理预算、DualSense 运动/自适应扳机设置读回为 on，并持续运行约 37 分钟；PlayCover 当前窗口已经进入可交互场景，角色和 HUD 可见，场景分辨率为 `1920×1200`，HUD 瞬时读数约 `104.35 FPS`，期间没有新的 Endfield `.ips`。证据见 [`ufr-core.status.pid98138.json`](../validation/20261024-runtime-effects/ufr-core.status.pid98138.json)、[`ufr.log.pid98138.stable-core.full.txt`](../validation/20261024-runtime-effects/ufr.log.pid98138.stable-core.full.txt) 和 [`ufr-config.stable-core.json`](../validation/20261024-runtime-effects/ufr-config.stable-core.json)。
- 这证明核心档已经跨过当前复现的登录/加载退出窗口并进入场景；它没有替代用户最终确认 DualSense 物理手感、120 FPS 长窗口和 RT 可见像素收益。

## 渲染精度路径隔离结果

- 精度强制但不请求原生 `Screen.SetResolution`、不启用 MetalFX、不开 PC pack 的 PID 12197 能持续运行至少 1 分 36 秒，扫描到 `UnityEngine.Camera objects=6 applied=5`，实际 `HGCamera.sceneRTSize` 保持 `1920×1200`。这说明 HGCamera 读回和 live scan 本身可以稳定运行，但没有带来更高内部渲染尺寸。
- 同一高画质族配置打开 `UFR_PRECISION_NATIVE_RES=1` 后，PID 96174 记录了 `Screen.SetResolution 3024×1890` 的真实请求，但后续场景 RT 变成 `2016×1260`，进程随后消失且没有匹配 `.ips`。当前证据把风险边界缩小到原生 surface 请求/重建路径；不能把请求成功当作 3024×1890 真实渲染成功。
- 详细证据见 [`precision-isolation.json`](../validation/20261024-runtime-effects/precision-isolation.json)。历史核心对照档曾使用 `UFR_PRECISION=0`；当前日常高质量档恢复为 `UFR_PRECISION=2`，但继续保持 `UFR_PRECISION_NATIVE_RES=0`。最终 PID 97089 的实际 Metal 目标验证了原生 3024×1890 路径；直接 Catalyst surface 重建仍标为 **BLOCKED**。

## 各目标验收状态

| 目标 | 状态 | 证据与边界 |
|---|---|---|
| 插件实际加载、arm64 Catalyst | **VERIFIED** | 最新 PID 93997/测试进程加载 dylib SHA `5651fc78…`；`build-manifest.json` 为 arm64 Catalyst，Catalyst fixture 通过 |
| 真实 MetalFX Spatial | **VERIFIED（游戏原生）/ BLOCKED（插件 graft）** | PID 93056 的游戏 Spatial 有真实 GPU completion；插件 `UFR_METALFX=1` 生产 graft 未形成稳定可接受路径 |
| MetalFX 最高画质选择 | **PARTIAL / BLOCKED_NATIVE_1X** | FX ON 的真实输入是 `2016×1260→3024×1890`；FX OFF A/B 的原生 `3024×1890` 颜色/深度目标更清晰，插件 native 1×生命周期仍不安全 |
| GTAO/接触阴影 CPU 参数 | **VERIFIED** | PID 41421 的真实 wrapper Override/readback/MarkFeatureDirty 成功；GPU pass 仍需独立证据 |
| SSR | **BLOCKED** | `ssrEnable.Override(true)` 的延迟实验在 PID 26752 的场景生命周期中触发进程退出；安全档明确不写入该 wrapper，GPU pass/像素收益未证明 |
| GTAO/接触阴影 GPU pass | **UNVERIFIED** | 状态文件明确未观测 pass，尚无同帧输出纹理或像素对照 |
| PC actor 高清纹理 GPU 上传/字节回读 | **VERIFIED** | 离线 740 条 pack SHA 校验；PID 51246 managed path 第四次扫描有 18 条 `materialIndexMatches`，对应条目 `gpuByteReadback.matched=true`；这只证明 Metal 资源内容 |
| PC actor 纹理材质绑定/可见收益 | **UNVERIFIED** | PID 51246 `bindingAttempts=91`、`bindingCompleted=0`，所有条目 `renderedImprovementVerified=false`；未形成同一场景可见 A/B |
| PC 级高清纹理撤离 A/B | **PARTIAL** | PID 92029 明确 `UFR_PC_TEXTURES=0`，仍到达 6 个 Camera 后退出且无新 `.ips`；这排除了“PC pack 是唯一原因”，但没有给出退出归因 |
| 核心保留档场景加载稳定性 | **VERIFIED（场景加载）/ PARTIAL（全时段 120 FPS）** | PID 98138 只启用 DualSense/120 FPS/RT/普通高分辨率材质，运行约 49 分钟并进入可交互场景，无新 `.ips`；最近呈现窗口约 120 Hz，但生命周期统计约 111 Hz |
| 渲染精度最高分辨率 | **VERIFIED（实际 Metal 目标，用户画面待验）** | PID 93997 FX OFF A/B 的强制 snapshot 有 `116003` 完成 command buffer、0 错误，颜色/深度目标只出现 `3024×1890`；同场景用户视觉锐度仍需最终确认 |
| 登录页→场景加载稳定性 | **VERIFIED（native-surface-off 安全档）/ PARTIAL（全实验档）** | PID 81466 通过 PlayCover UI 进入真实可交互场景并运行约 9 分钟无新 `.ips`；SSR 开启、原生 1×、PC external 和原生 surface 实验档继续保留各自风险 |
| PC scenery 高清纹理 | **BLOCKED** | PC/mobile 语义映射、流送依赖和移动材质 slot 未证实；不能直接装 PC DXBC/serialized bundle |
| 高清 UI | **PARTIAL** | `icon_virtualmouse` 有语义配对和格式恢复证据；完整 Sprite/atlas 与可见收益未闭环 |
| 近处 LOD | **PARTIAL** | 竹子固定位置的索引/ShaderLOD 变化已证实；全模型族未泛化 |
| 远景流送 | **VERIFIED（限定场景）** | mountain 512→1024→512 同相机 GPU draw/indices 变化；全地图/长期稳定性未验证 |
| 太阳 CSM 阴影 | **VERIFIED（限定场景）** | 240m、4096 tile、真实 8192² Depth16 atlas 与阴影 draw 对照；不能外推所有地图 |
| Metal RT 硬件/AS 路径 | **PARTIAL** | 核心 PID 98138 的实时日志持续观察到 `AGXG16XFamilyRayTracingGPUBuilder`、AS encoder、AS build/refit；`supportsRaytracing=YES`、Metal command-buffer error 0；可见 RT 像素收益未证明 |
| 120 FPS | **PARTIAL** | 目标帧率读回为 120、vSync=0，保留解锁功能；PID 81466 进入场景后的约 9 分钟窗口为最近约 63.7 Hz、生命周期约 80.4 Hz，不能把最高画质档报告成实际 120 FPS。历史核心档曾有较高短窗口，但不代表全画质档 |
| DualSense 震动/扳机 | **PARTIAL** | 代码、PCM/output counters 已有历史证据；本轮未连接手柄做物理手感验收 |
| “3GB 内存上限突破” | **BLOCKED（前提不成立）** | 没有固定 3GB cap 证据；历史 Metal/进程分配已超过 3GB，当前预算是策略上限而非 VRAM 硬上限 |

## 测试与静态检查

已通过：

- `./build.sh`
- `./tests/run.sh`（包含真实 Metal3/Metal4 AS、ray-query、GPU capture、MSL-only）
- `sh tests/catalyst.sh`
- `sh tests/csm-quality.sh`
- `sh tests/pc_texture_draw.sh`
- `python3 -m unittest -v tests/test_build_pc_texture_pack.py tests/texture_config_tests.py`（15/15）
- `codesign --verify --strict libUnityFPSResolutionUnlocker.dylib`
- `file`、`otool -l`、`otool -L` 与 SHA-256 复核

磁盘卫生：本轮删除了经 `cmp`/SHA 证明的重复 pack、可重建缓存和过期实验日志；清理审计当时项目约 9.5 GB，保存最新运行尾日志后当前项目约 11 GB。生产 dylib、pack、备份、IPA/VFS 证据和未决审计素材均保留。大体积 raw PC 提取中间件、Il2CppDumper 源码和报告渲染物仍留待用户明确批准后清理。

## 用户验收步骤

1. 完全退出当前 Endfield，再从 PlayCover App 库双击启动。
2. 保持容器 `tmp/ufr-config.json` 中 `UFR_EFFECTS=2`、`UFR_CONTACT_SHADOW=1`、`UFR_GTAO=1`、`UFR_SSR=0`；进入实际可交互场景后观察 `ufr-lighting.status.json`。不要在日常档设置 `UFR_SSR_UNSAFE_EXPERIMENT=1`，它只用于隔离崩溃实验。
3. 进入同一固定位置，分别记录 `UFR_EFFECTS=0` 和 `UFR_EFFECTS=2` 的截图/GPU capture；只有在同相机 pass、输出纹理和像素差都匹配时，才把 SSR/GTAO/接触阴影标为 VERIFIED。
4. 对 PC 纹理，检查 `ufr-pc-textures.status.json` 的 `materialBindings`、`gpuDrawEvidence.completedDraws` 和用户截图；当前 `renderedImprovementVerified` 仍需人工/像素 A/B 验收。
5. 连接 DualSense 后，在同一场景分别确认震动与自适应扳机的物理手感；状态 counters 不能代替手感验收。
6. 用 Metal HUD 和 `ufr-frame.status.json` 记录至少 60 秒稳定窗口；标题/加载阶段的低 presented FPS 不作为最终性能结论。
