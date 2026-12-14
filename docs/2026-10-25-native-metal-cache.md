# 插件生成本机 Metal 管线缓存

用户要求：插件直接让这台 Mac 的 Metal 生成并复用终末地的着色器缓存。

本阶段新增本机 `MTLBinaryArchive` 生成、重载及有界工厂计时。整体画质 Goal 仍未完成；归档写入、编译通过和配置开启都不能作为游戏缓存命中或卡顿改善的证据。

## 实现范围

- 观察游戏真实创建的经典 render pipeline descriptor。游戏工厂成功返回后，使用当时保存的描述符副本，在串行 utility 队列调用本机 Metal 的 `addRenderPipelineFunctionsWithDescriptor`。
- 实际终末地的计算管线在追加归档时触发了 Metal 内部 `dispatch_retain(nullptr)`。默认让全部 compute 工厂原样执行，不创建计算归档 ticket、不向其附加插件归档。此保护不关闭游戏计算着色器或已有 RT。计算管线缓存仍未解决，不能声称已经覆盖全部 Shader。
- 归档按 GPU registry ID、系统版本、游戏 build 和插件 RT MSL 策略分目录。下次启动加载本机归档，追加到提交给 Metal 的描述符副本；保留调用方原有 archive 顺序、编译 options、reflection 和 NSError，异步回调继续按原调用转发。
- 生产调用保持 Metal 的普通缺失回退。独立、可关闭的 `FailOnBinaryArchiveMiss` 探针最多检查 16 个已加载归档的真实描述符；只有这个探针实际成功，才计为 `strictProbeHits`。
- 当前没有改写 function-only compute 工厂、mesh/tile 或 Metal4 compiler 的调用约定；这些路径正常转发，并在状态中注明覆盖范围。
- 不导入 iPhone/Windows GPU 缓存，不修改游戏 Shader、材质或 VFS，不清理系统驱动缓存。首次遇到的管线仍可能需要本机编译；尚未出现的变体不在归档内。

## 配置与文件

配置在启动时读取，修改后需要通过 PlayCover UI 重启游戏。

| 配置 | 默认值 | 范围/含义 |
|---|---:|---|
| `UFR_SHADER_CACHE` | 0 | 1 开启插件本机归档 |
| `UFR_SHADER_CACHE_RECORD` | 1 | 0 仅加载已有归档；不创建目录、写锁或可写归档 |
| `UFR_SHADER_CACHE_COMPUTE_EXPERIMENT` | 0 | 仅限隔离实验；游戏中已观察到此追加路径崩溃，保持 0 |
| `UFR_SHADER_CACHE_MAX_MB` | 128 | 1–256 MiB，发布归档文件上限 |
| `UFR_SHADER_CACHE_PENDING` | 16 | 1–32，等待工厂完成/后台处理的描述符上限 |
| `UFR_SHADER_CACHE_RECORDS` | 512 | 1–4096，每进程记录次数上限 |
| `UFR_SHADER_CACHE_VERIFY` | 0 | 独立严格命中探针，不改变游戏调用的 options |
| `UFR_SHADER_TIMING_ENABLE` | 0 | 开启 library/PSO/Metal4 compiler 工厂耗时观察 |
| `UFR_SHADER_TIMING_SECONDS` | 120 | 首次接纳调用起最多 300 秒 |
| `UFR_SHADER_TIMING_CAPACITY` | 512 | 最多 1024 条工厂记录 |
| `UFR_SHADER_TIMING_FUNCTIONS` | 0 | 可选函数工厂计时，避免占满 library/PSO 观察容量 |

归档位于进程 `NSCachesDirectory/UnityFPSResolutionUnlocker/Metal/<namespace>/pipelines.binary.metallib`。使用独占 writer lock、临时文件及原子 rename。无效文件、写锁竞争、编译记录失败或存储不足都保留正常游戏工厂路径。序列化失败后停止本进程继续记录，保留最后成功发布的文件；插件后台编译同时设置自身 TLS 与现有 `g_probeInternal`，避免自身调用混入游戏观察数据。

Metal 的公开序列化 API 完整写入临时文件后才能读取大小。因此上限约束发布文件；序列化前检查额外磁盘余量，记录实际临时文件大小，超限后停止继续记录。它不保证一次序列化中的临时文件永远小于发布上限。

状态在 `ufr-metal.status.json` 的 `shaderCache`、`shaderTiming` 中。计时用 `CLOCK_UPTIME_RAW`，导出绝对时间戳以与 `MTLDrawable.presentedTime` 对齐，分别报告同步调用、异步提交和完成延迟及实际线程。保留最近及最慢各 16 条记录。API 墙钟耗时包含调用内部等待，不能直接解释为纯编译 CPU 时间或 cache miss。

诊断还保留最多 16 条近期成功归档描述符，以及最多 16 条严格探针结果，包含有界的函数名、stage 类型与附件格式，不导出 Shader 源码。序列化失败时保存近期描述符上下文；这些记录用于定位，不代表最后一条描述符一定是错误来源。v3 命名空间隔离旧实验数据，并包含计算归档策略；系统 Metal HUD 的已观察名称/标签不纳入游戏归档，旧文件保留。这项归属隔离没有解决下述游戏管线序列化问题。

## 原生编译与帧时间诊断

用户补充讨论建议检查 Metal 自身的缓存。Apple 官方仍记录 `MTL_HUD_LOG_SHADER_ENABLED`，但本机 macOS 27.2 的 Apple man page 推荐 `metalperftrace`，并支持对指定运行中 PID 动态启用 `shader-compiler-metrics` 和 `per-frame-metrics`。这次没有修改全局 `launchctl` 环境，也没有清理驱动缓存。

- PID17141 只读归档进场：系统累计 `Total Cached Shader Compilations=2094`、`Total Shader Compilations=5`、编译时间 0.169408291 秒；17 个一秒更新中新增实际编译为 0。物理占用样本 6188.6 MiB，已高于 3 GiB；不能据此声称所有资源管理限制都被移除。
- PID19308 记录测试：系统累计缓存编译 1415、实际编译 0。17 个一秒更新中有 5 次缓存编译，实际编译为 0。
- 这些是系统原生缓存指标，不能计为插件 archive 命中；也不是相同路线的受控性能对照。当前样本没有证明陌生区域卡顿的原因，不能承诺预先消除所有首次编译。
- 原始 JSON 本地归档为 `metalperftrace-{readonly-pid17141,record-pid19308}-20261025.json`，每个约 136 KiB。每次采样结束后已关闭临时启用的两项指标，避免长期记录膨胀。

所需的首次探索、原路重走、进程重启后重走仍应保持相同画质与摄像机路线，并将编译峰值、实际显示帧间隔及资源读取放在同一时间线上。系统缓存本身已在本机编译与复用，不能把全部场景卡顿称为“每帧二次翻译”。

## 已有验证与待验

- `tests/shader-cache.sh`：原生 macOS 和 Catalyst 都验证实际渲染像素、正常回退后的实际 GPU 计算结果、描述符及嵌套顶点布局副本、真实文件重载、无效缓存回退、只读模式、默认 compute 保护、记录/并发/文件上限、写锁与序列化失败后停止记录。测试里的源码自有 compute fixture 显式开启隔离实验。原生 macOS 的严格命中探针成功；当前 Catalyst 测试探针明确报告 miss。
- `tools/metal-binary-archive-probe.mm`：在 M4 Pro 上用两个独立进程验证本机归档写入/重载及真实 render/compute 输出。原生 macOS 严格命中；Catalyst iOS15/18 target 均出现严格 lookup miss。使用运行时源码或离线 macOS/iOS metallib 均复现；不能据此断言所有 PlayCover 游戏进程都无法命中，也没有证明其系统内部原因。
- `tests/shader-timing.sh`：测试禁用、过期、容量、跨 capture 旧回调、停止/状态并发，及真实 hook 的 inline/delayed/nil 回调和真实 Metal library/PSO 工厂。单独开启计时可安装工厂观察，不要求开启帧级 Metal 探针。
- 旧实验二进制 `b7f63c…` 在真实终末地中记录过 5 次严格命中，但随后计算管线追加导致进程退出；这不能作为可用版本验收。LLDB 本地证据：`native-cache-compute-fault-pid10594-20261025.json`。
- v3 在游戏 PID26263 生成 110400 字节的本机归档，SHA-256 为 `a982a0ac631b918f2591a2ae4b79d7f1517c39149774bff77a0e8d38fc0663c8`。全新 PID27235 重载后，16 次独立严格探针中有 2 次成功，均为游戏 `xlatMtlMain` 顶点/片元组合，另外 14 次未命中成功。证据为 `native-cache-v3-strict-replay-pid27235-20261025.json`。它证明局部跨进程复用，不代表全场景命中率或卡顿改善。
- 游戏记录 7 条 render 描述符后，Metal 序列化仍报 `expecting 'fragment' stage in pipeline no. '2'`，即使这些描述符的两个函数类型均有记录，且系统 HUD 已排除。写入停止保护保留前两次成功的文件，当前运行采用只读加载。不可把归档功能视为已完整验收。
- `tools/metal-archive-name-probe.mm` 将同名 `xlatMtlMain` 分别放入不同顶点/片元库，在原生 macOS 第二条累计管线重现相同错误；Catalyst 源码 fixture 的三条均成功。此结果尚未隔离名称、共享顶点函数、不同库或源码内容的具体因果；不能据此直接按函数名分片。
- 当前构建/安装版本为 `c632de829920c4b19179080670a0b86caeb1d091bd09d548ac93709b6ebeaff1`，另含 [MetalFX 启动恢复修复](2026-10-25-metalfx-startup-recovery.md)。整体缓存和画质目标仍未完成。
- 正常游玩时的 PID38035 于 20:12 崩溃。独立 Catalyst 小程序确认当前 Frida 17.17.0 在 detach 后能引发后续 C++ 异常展开崩溃，隔离 17.24.3 一个对照样本正常。已避免将旧版 Frida 接入新游戏进程；这没有单独证明游戏崩溃原因，见 [排查记录](2026-10-25-frida-detach-unwind.md)。
- 未接入 Frida/LLDB 的 PID47336 再次重载同一归档，严格探针 2 次命中、14 次未命中；只读模式写入 0。22 分钟观察快照中真实 Spatial 完成 112932 次、GPU 错误 0，没有新的游戏崩溃报告。该观察不是受控路线或长期稳定性验收。

## 序列化边界与多归档实验

[`metal-archive-name-probe.mm`](../tools/metal-archive-name-probe.mm) 增加了三个阶段的独立判断：刚追加后、序列化重载后，以及将三份归档一起附加后。原生 macOS 三组均 3/3 严格命中；Catalyst 在刚追加后 3/3 命中，单独重载和三份一起重载均 3/3 未命中。未记录的第四个片元函数在两平台均按预期被拒绝。完整输出见 [多归档实验](evidence/archive-multi-20261025.md)。这把该源码 fixture 的失败缩小到序列化/重载边界附近，不证明内部 key 具体哪里有错，也不否定真实游戏已经观察到的局部重载命中。没有进行该实验的像素检查。

临时副本另对 runtime MSL 默认版本、2.3 和 2.4 分别测试 native/Catalyst 的记录与跨独立进程重载：三种设置下 native→native 均严格命中并完成实际像素/计算结果验证；Catalyst→Catalyst 与跨 runtime 重载均未严格命中。证据 `archive-cross-runtime-language-20261025.json`。单独改变语言版本不能修复这个 fixture，不能将其直接作为游戏生产设置。

通过 Apple `metal-source --extract=apple-gputools` 只读提取现有归档副本，得到 89471 字节的 2 份 MTLB、2 份管线 JSON、4 份 GPU object 及已有描述符；原始归档 SHA 保持不变。此提取不等于恢复原始 MSL 或完整游戏 Shader 集。产物保留在 `analysis/native-metal-cache/v3-last-good/extracted-gputools`，不写入游戏包或容器。

## 官方依据

- Apple [统一 Metal Shader Library](https://github.com/apple/game-porting-toolkit/blob/main/samples/StartingAGamePortWithMetal/07%20-%20ShaderLoading/README.md)：macOS15/iOS18 起支持跨两平台加载统一库；这不同于最终 GPU 二进制的兼容性。
- Apple [运行时创建二进制归档](https://developer.apple.com/documentation/metal/creating-binary-archives-from-device-built-pipeline-state-objects)：设备构建、序列化及通过描述符 `binaryArchives` 使用；系统升级可能使 GPU 二进制失效。
- Unity [PSO 预热](https://docs.unity3d.com/Manual/shader-prewarm.html)：把编译移到应用或场景加载阶段，提前创建所需 PSO。不能假设该游戏的裁剪构建保留了文档中的所有托管预热 API。
- Apple [Metal HUD 与 Shader 编译日志](https://developer.apple.com/documentation/xcode/monitoring-your-metal-apps-graphics-performance)：原生编译活动、耗时与缓存指标；本机具体 `metalperftrace` 命令以随系统安装的 Apple man page 为准。
