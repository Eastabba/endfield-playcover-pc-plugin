# MetalFX 帧生成架构审计（2026-11-04）

## 结论

当前产品路径不能标记为可交付或可进入持续运行验收。默认关闭的设计、CPU 准入状态机、输入配对和历史重置方向基本合理，但产品 offscreen 路径存在一个确定的显示方向和三个确定的生命周期/并发问题：

1. 产品生成的 FI 输出仍是 raw-scene orientation，Pacer 却把它直接复制到实际 drawable，没有执行既有生成帧所需的 Y 翻转。
2. `Presenter::status()` 与 Pacer 呈现回调按相反顺序获取 offscreen 和 pacer 锁，存在可导致主线程或呈现线程互锁的锁顺序反转。
3. 生产 GPU command buffer 失败时没有排空/结算对应记录；当前离屏回归在 O0、O2 和 ASan 三种构建下均失败。
4. Pacer 在自身线程上触发 stop 时不能 join 自己，也没有析构保护；之后销毁仍可 join 的 `std::thread` 会终止进程。最小复现退出码为 134。

此外，固定 120 Hz 配对间隔、仅按固定 60 FPS 生产、Auto 高帧率门槛的位置、独立 FI CB 的提交竞态，以及无界统计历史，都会阻止刷新率适配或长期稳定。

本审计只做只读验证。以下结论对应本轮工作区源码，而非历史基线提交版本。

## 关键源码

- `tools/UFRGameFrameBridge.hpp` SHA-256：`4fef14351d8aeb7d0207fe4348465bc99bcf77c5f06eefec2a958cf5d7102cbc`
- `tools/UFRFramePacer.hpp` SHA-256：`79df1c41a9ffdb10f379e7665bdd9913ae9c01dae25d87cb0ba81df5848e128e`
- `tools/UFROffscreenPresent.hpp` SHA-256：`7220d7e95e91fe847763ce7735e6b28f666ceb0d341acd17090c1a544218ee49`
- `tools/UFRGameFrameInterpolationStream.hpp` SHA-256：`bb17458cc5faa95bfdc840eabcb5a0e24bbe511a6b8927736fe50d99a0ad930d`

## 需求对账

| 架构要求 | 状态 | 证据 |
|---|---|---|
| `UFR_FG=0` 默认关闭并保留旧路径 | 基本通过 | `cfg_fg()` 默认 0；产品 presenter 只在产品模式创建；控制器 Off 测试通过 |
| MetalFX 输入、相机配对和历史连续性 | CPU 层通过 | 相机、输入形状、time-gap 和突变测试通过；真实游戏仍缺持续验证 |
| 游戏只拿代理 drawable，真实图层由产品 presenter 获取 | 代码已接通 | `SourceDrawable` 与 `UFROffscreenDrawableV1`；当前 offscreen 回归不再全绿 |
| 生成帧与真实帧严格交替、120 Hz 网格 | 仅 120 Hz 定向设计 | Pacer 测试通过；非 120 Hz 路径被硬编码区间拒绝，见 F5 |
| FI 放入独立 CB，紧接游戏 CB 提交 | 存在竞态 | `commit` 的 original 返回后才创建 FI CB；游戏完成回调可能先清空 result，见 F6 |
| 100 ms 内连续、切换/投影变化时重置，两次 warmup | 通过 | `game_fg_timegap_regression.py --mutations` 通过 |
| GPU/输入/显存/presentedTime/窗口失败回退并排空 | 未闭合 | GPU 错误路径不排空；离屏回归失败；Pacer 自停和锁顺序问题，见 F2-F4 |
| 冷却 10 秒、四次失败后禁用 | 控制器逻辑通过 | `tests/fg-controller.sh` 通过；真实 presenter 能否进入完成态仍未闭合 |
| 统计只来自 presentedTime/GPU 时间戳 | 指标来源基本正确，长期资源无界 | 当前使用实际 presentedTime；`records`、`observations` 和状态数组持续增长，见 F8 |
| 非 120 Hz 屏幕按刷新率工作，生产者为刷新率一半 | 未实现 | Pacer 网格取最大值，但生产者固定 60、配对校验固定 120 Hz，见 F5 |
| 60 秒 `presentFPS >= 115`、生成占比 45-55%、截图和结束归零 | 未验收 | 现有游戏内最好证据仅约 2.1 秒 103.06 Hz；无 60 秒或规定截图证据 |

## 阻断问题

### F1. 产品生成帧缺少 Y 翻转，生成/真实帧会上下颠倒交替

`UFRGameFrameInterpolationStream.hpp:27-33` 明确规定成功输出是 raw-scene orientation。现有非产品路径调用 `UFRFramePresentV1::Detail::Encode`，其 fragment shader 在 `tools/UFRFramePresent.hpp:133-138` 对生成纹理执行 `height - 1 - y`。`tools/UFROffscreenPresent.hpp:482` 的非产品分支也把 FI 原始输出编码到名为 `display-orientation generated backbuffer` 的私有纹理。

产品路径没有执行这一步：

- `tools/UFRGameFrameBridge.hpp:804-808` 把 raw FI output 作为 `generated` 参数交给 offscreen presenter。
- `tools/UFROffscreenPresent.hpp:471-477` 在 product candidate 中把它保存到 `job->fiHold->generated`，未写入 `slot->generated`。
- `tools/UFROffscreenPresent.hpp:407-412` 在 Pacer 直接以 `job->fiHold->generated` 为源。
- `tools/UFROffscreenPresent.hpp:61-64` 的复制 shader 使用原坐标 `v.position.xy`，只适用于已经是 display orientation 的真实后备缓冲。

因此产品 mode 下，约一半的生成帧会与真实帧方向相反。现有合成显示夹具使用纯色生成纹理，无法发现该问题。真实 Metal 的 `offscreen-copy-gpu-fixture` 已证明：不翻转复制与输入逐像素一致，而用翻转 pipeline 有 768/768 个 RGB 像素不同。这也确认两个 pipeline 的方向语义确实不同。

修复要求：为 raw FI 输出提供独立的“raw scene -> display orientation”转换，再供 Pacer 读取；或恢复 `slot->generated` 作为产品路径的显示方向中间纹理。增加非对称上下图案、逐行哈希和真实 layer 回调截图门禁。

### F2. 状态查询与 Pacer 呈现存在确定的反向加锁，可能互锁

`tools/UFROffscreenPresent.hpp:497-540` 的 `Presenter::status()` 持有 offscreen `state_->mutex`，随后调用 `s->pacer->generatedDropped()`、`pacerPresented()` 等，进入 `UFRFramePacer.hpp:119-121` 的 `queueMutex_`。锁顺序是：

`offscreen mutex -> pacer queueMutex`

而 `tools/UFRFramePacer.hpp:71-97` 的 `step()` 在整个呈现期间持有 `queueMutex_`。回调进入 `tools/UFROffscreenPresent.hpp:260-275` 的 `AcquireDisplay`/`Submit` 后获取 offscreen mutex。锁顺序是：

`pacer queueMutex -> offscreen mutex`

Pacer 队列满时，`UFRFramePacer.hpp:47-63` 在持有 `queueMutex_` 时调用 `drop_`；产品 drop 回调又在 `UFROffscreenPresent.hpp:422-428` 获取 offscreen mutex，构成同一条反向路径。

HUD 每 500 ms 查询一次状态，主轮询也会查询。只要状态查询与一次真实呈现重叠，就可能永久互锁。现有 Pacer 测试只在虚拟时钟中单线程调用 `step()`，未覆盖状态查询、真实回调与队列满并发。

修复要求：不要在任何 mutex 内调用另一个组件的 mutex 获取函数；先复制 pacer 原子计数，再获取 offscreen 锁，或让 Pacer 计数使用原子变量。把 `present_` 和 `drop_` 移出 `queueMutex_`，并用并发回归覆盖状态查询、入队和呈现。

### F3. GPU 失败不排空/结算，当前离屏回归实际为红

`tools/UFROffscreenPresent.hpp:330-344` 在生产者 CB 失败时调用 `Stop()`，但没有走 `Drain()`。在非产品 mode 下，job 仍留在 `jobs`，slot 继续 borrowed，`pending` 也不会 Finalize；在产品 mode 下，job 不会进入 `jobs`，同样会留下 `submissionResolved=false` 和未结算的 record。结果是：

- 资源不能按架构要求归零；
- `phase=Draining` 可能永远无法进入 `Finished`；
- 产品控制器收不到 `drained=true`，不能进入 cooldown/retry；
- 旧的非产品路径也保留失败 job。

当前源码的 `python3 tests/offscreen_present_regression.py --report /tmp/ufr-fg-audit-offscreen.json` 退出码为 1。O0、O2、ASan/UBSan 都停在 `FailedProducerDoesNotInventDisplay` 的 `OSAwait`（fixture 第 131 行）；LLDB 调用栈也定位到该函数。归档文件 `validation/20261103-framegen/p4/offscreen_present.json` 对当前源码哈希记录了同样的失败。此前 `p3a/REPORT.md` 的通过结论对应的是旧 `UFROffscreenPresent.hpp` 哈希 `1686f4...`，不能作为当前版本证据。

修复要求：失败的生产者必须显式标记 `abandoned`、设置 `submissionResolved`，完成 pending/Finalize，并在所有 terminal 路径上有界排空。补回该负例，在 O0/O2/ASan 下必须恢复绿色。

### F4. Pacer 从自身线程停止后析构可触发 `std::terminate`

`tools/UFRFramePacer.hpp:106-117` 在当前线程就是 pacer 线程时跳过 join；由于 `thread_` 仍 joinable，函数随后直接返回。`Scheduler` 没有析构函数专门处理这个状态，底层 `std::thread` 在对象析构时会调用 terminate。

产品路径可以在 Pacer 自己线程上进入该状态：`UFROffscreenPresent.hpp:410` 的 `AcquireDisplay` 失败会调用 `Stop`，或 `:412-413` 的 `Submit` 失败会调用 `Stop`。这不是仅测试可达。

用当前 `UFRFramePacer.hpp` 构造一个在 `Present` 回调里调用 `stopAndDrain()`、随后等待线程退出的最小程序，输出到：

```
pacer exited; destroying joinable thread object
libc++abi: terminating
```

进程退出码为 134。

修复要求：停止逻辑不得在回调线程上析构仍 joinable 的 thread；增加显式 `Scheduler` 析构/stop 状态，由所有者线程 join，或使用可安全自停的工作线程生命周期。自停时也要把队列的 drop 责任转交给后续 owner。

## 重要问题

### F5. 只对 120 Hz 成立，非 120 Hz 会因硬编码配对时差回退

`UFROffscreenPresent.hpp:88` 固定 `kInterval=1/120`；`:236-238` 用该固定值校验相邻生成/真实 `presentedTime`，容差只有 3 ms。Pacer 网格则使用 `ProductDisplayMaxFPS()`，并在 `UFRGameFrameBridge.hpp:918` 传入。于是：

- 60 Hz 屏幕：真实两帧间隔约 16.67 ms，固定 120 Hz 校验会报 `within-pair-actual-presentation-timing`；
- 144 Hz 屏幕：间隔约 6.94 ms，同样超出 8.33 ms ± 3 ms；
- 当前产品目标 producer 仍是配置默认 60（`UFRGameFrameBridge.hpp:290-292`），没有取 `displayHz/2`；
- `UFRGameFrameBridge.hpp:251` 的 `targetPresentedFPS` 仍硬编码 120；
- `UFRGameFrameBridge.hpp:178-184` 使用主屏幕最大刷新率，窗口移动到另一屏幕后不会重新取当前屏幕或重建网格。

架构文档声称“非 120 Hz 屏幕按刷新率工作，生产者目标设为刷新率的一半”，当前实现不满足。

修复要求：把实际 display/current refresh 和配对间隔作为同一个不可分割参数传入 presenter；生产者目标由该值计算；显示器变化触发安全重建；补 60/120/144 Hz 的真实回调与虚拟时钟测试。

### F6. 独立 FI CB 的提交竞态可能把生成率静默降为零

`UFRMetalProbe.hpp:1530-1547` 先调用 original `commit`，之后才调用 `UFRGameFrameBridgeV1::Commit`。因此 FI CB 创建时游戏 CB 已提交，但这并不等于游戏 CB 已完成。

`tools/UFRGameFrameBridge.hpp:697-710` 只有在 `frame->result` 仍存在时才创建 FI CB。`tools/UFRGameFrameBridge.hpp:690-692` 的游戏完成回调会立即清空 `frame->result`、`ticket` 和证据引用。如果短 GPU CB 的完成回调先于 `Bridge::Commit` 取得桥接 mutex，则：

- `Commit` 看到 result 为空并直接返回；
- `fiReady` 永远不为 true；
- offscreen 记录仍已作为 candidate 进入 Pacer；
- Pacer 超时后只呈现真实帧，或持续只呈现 60 Hz；
- 产品控制器没有“生成帧持续为 0”的 failure input，所以可能保持 Active。

这是条件竞态，需用可控短 GPU completion 夹具复现。建议在 original `commit` 前完成 FI CB 的创建/编码准备，或在 game completion 前锁定结果生命周期，并给 FI 结果一个明确 terminal（成功、跳过、失败），不能无限等待。

### F7. Auto 的高原生帧率保护在启用后才测量，无法触发应有的 5 秒门槛

`tools/UFRGameFrameBridge.hpp:348-358` 只在控制器进入 `Active` 后调用 `tick`，并立即把 producer limit 写为 60。`UFRFrameGenController.hpp:206-211` 才使用 `nativeFPS >= 100` 的 5 秒条件。结果是被保护的高原生帧率会被 60 FPS 覆盖，窗口随后通常只剩约 60 的样本，无法连续 5 秒维持 ≥100。

`tests/fg_controller_tests.mm` 直接喂给控制器 100 FPS，未验证“桥接先覆盖抽样、再 tick”的真实顺序。Auto 应在启用前积累独立的原生速率基线，或至少在首次覆盖前让高帧率窗口完整成立。

### F8. “无限时长产品”仍使用无界历史和 1 Hz 全量状态扫描

`UFROffscreenPresent.hpp:479` 对每个源帧永久追加 `records`，`:235` 对每个真实 presented 回调永久追加 `observations`；Pacer 每个实际 drawable 还会把 ID 追加到 `actualIDs`。没有环形缓冲或 settled 记录回收。

`UFROffscreenPresent.hpp:496-540` 的 `status()` 每次遍历全部 observations/records；`UFRGameFrameBridge.hpp:201-238` 每次状态查询还会再次遍历 observations/pairs。HUD 每 500 ms 查询，主 Poll 约每秒写入状态。`UFRGameFrameReportV1` 的 1 MiB 上限只限制输出文件，仍必须先构造和编码完整历史，无法阻止主线程耗时随运行时长增长。

修复要求：使用固定容量 ring、聚合计数器和滚动窗口；detailed status 只能在显式诊断时以有界快照生成。补 10 分钟以上、固定采样率和状态查询的 CPU 内存/耗时门禁。

### F9. 产品路径没有“零生成帧”健康检查

控制器只检查 presentedTime、输入形状、GPU、预算和历史；generatedFPS 只进入报告/HUD。若 FI 尚未 ready、独立 CB 未提交、候选帧被 Pacer 丢弃，真实帧仍有正 presentedTime，控制器会继续报告 Active。F6 的竞态因此可能静默退化为 60 Hz。

应在每个滑动窗口检查 candidate 提交数、generated 回调数和真实回调数；连续窗口为零生成或生成占比长期异常时进入现有 fallback，而不是把 60 Hz 当作成功。

### F10. 三次合法历史重置会被当作控制器失败

场景切换、相机 cut 和投影变化按设计应只重置历史并进入两次 warmup。`UFRGameFrameBridge.hpp:592-597` 每次增加 `productHistoryDiscontinuities`，而 `UFRFrameGenController.hpp:201` 在累计达到 3 次时触发 `HistoryDiscontinuity` fallback。普通游戏中的三次场景切换足以关闭一个 FG 会话，四次会话后可禁用整个进程。

这与架构文档第 5 条对场景切换的处理不一致。安全门限应区分“单次无法恢复的连续性错误”和“可正常 reseed 的场景切换”，并明确是按连续窗口还是按进程累计。

## 已验证与未验证

> 本审计是在本轮 Pacer/产品方向修复之前撰写的静态基线。当前工作树已经补上 raw-scene FI 的产品 Y 翻转、Pacer 终止入队拒绝、锁外呈现/丢弃回调和拥有者线程回收；请以 `docs/framegen/2026-11-04-progress.md` 及新鲜测试结果为准。以下条目中关于旧 offscreen 回归失败和产品方向缺失的描述不再适用于当前哈希，长时间运行、非 120 Hz、独立 FI 生命周期和零生成健康检查仍未完成。

本轮实际验证：

- `bash tests/fg-controller.sh`：通过，含 4 个突变负例；
- `bash tests/fg-pacer.sh`：通过，含 4 个突变负例；
- `python3 tests/game_fg_report_regression.py`：通过；
- `python3 tests/game_fg_timegap_regression.py --mutations`：通过，6 个负例均被识别；
- `python3 tests/completion_present_regression.py`：通过；
- `python3 tests/offscreen_present_regression.py`：失败（O0/O2/ASan/UBSan 均在 `FailedProducerDoesNotInventDisplay`）；
- `tools/offscreen-copy-gpu-fixture.mm`：Metal 执行通过；不翻转 pipeline 零像素差，翻转 pipeline 768/768 像素差；
- `git diff --check`：通过。

未验证且不能被现有 CPU 夹具替代：

- 当前产品路径在真实游戏中的持续 60 秒运行；
- 生成帧与真实帧的图像方向、快速转镜、角色边缘、粒子、UI 文字截图；
- 真实 120 Hz presentedTime p95、生成占比和资源归零；
- 60 Hz/144 Hz 真实显示器、窗口跨屏、动态 ProMotion 行为；
- 长时间运行的内存曲线与主线程状态写入耗时。

## 修复顺序与验收门槛

1. 先修 F1 的生成帧方向；没有正确方向，后续任何帧率/占比验证都没有意义。
2. 消除 F2/F3/F4 的锁顺序、失败结算和 Pacer 自停析构问题，恢复 O0/O2/ASan 的 offscreen 回归。
3. 把显示周期和 producer 目标作为单一配置贯通 Pacer、pair timing、fallback 和状态字段，覆盖 60/120/144 Hz。
4. 闭合 F6 的 FI 生命周期竞态，并以 candidate submission、FI terminal、generated presented 三者对应的测试证明不会静默 60 Hz。
5. 修 Auto 的预启用高帧率测量、零生成 fallback 和无界 telemetry。
6. 最后执行真实游戏 60 秒门禁：`presentFPS >= 115`、生成占比 45-55%、相邻 presentedTime p95 <= 9.5 ms、GPU error 0、资源归零，并归档方向/边缘/粒子/UI 截图。

在以上 P0 项和当前红色 offscreen 回归关闭前，`UFR_FG=1/2` 应保持实验开关，不能作为默认产品能力发布。

