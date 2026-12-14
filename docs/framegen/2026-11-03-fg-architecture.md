# MetalFX 帧生成产品化架构（2026-11-03）

依据：FG-P1-AUDIT 审计报告、
`validation/20261013-quality-final/static-review/fg-*.md`、SDK 27.2 头文件。

## 现状（已证实）

- Metal 3 `MTLFXFrameInterpolator` 路径已在生产 dylib 中可达（`tools/UFRGameFrameBridge.hpp`
  → `UFRGameFrameInterpolationStream.hpp:276-315,735`），默认关闭，只接受 PID/mtime 绑定、
  1–30 秒的 `ufr-game-fg.request.json`。
- 真实输入：2016×1260 或 2268×1418 field 的 RGB10A2 packed motion、D32FS8 depth，3024×1890 RGBA8
  场景色、独立 UI 纹理；相机矩阵在真实 Metal 载荷中逐帧匹配（误差约 1e-7）。
- 运动矢量单位：在本 2K-field/3K-color 配置下，`2*s*|s|*(-0.5*fieldW, -0.5*fieldH)` 配合 API
  scale=1 通过 j/k 夹具图像门限；`(-1512,-945)` 是 3K 色图上的物理位移，不是 API 输入单位。
  **不再作为阻碍项**，但仍需游戏内图像证据确认。
- 最好的游戏内结果：PID 31409，`offscreen-queue`，91 生成 + 129 真实帧，约 2.1 秒窗口内
  103.06Hz，GPU 错误 0，历史重置 9 次。没有持续 120Hz 证据。

## 关键决策

1. **继续用 Metal 3 FI**。Unity 提交的是 `MTLCommandBuffer`；MTL4 路径需要 `MTL4CommandQueue`，
   与游戏的提交模型不匹配，不迁移。使用 macOS 27 的 `worldToViewMatrix`/`viewToClipMatrix`
   传入未抖动的真实矩阵（已有）。
2. **产品呈现路径固定为 offscreen**：游戏只拿到插件自有后备缓冲的代理 drawable；真实 CAMetalLayer
   的 drawable 只由插件取得。`same-cb`、`completion-queue` 保留为实验模式，不进入产品。
3. **新增显示节拍呈现器（Pacer）：专用呈现线程 + `presentDrawable:atTime:` 网格**。
   2026-11-03 本地显示节拍实测：
   - Catalyst 下 `CAMetalDisplayLink` 即使设 `{120,120,120}` 且 Info.plist 两个
     `CADisableMinimumFrameDuration*` 键为 YES，回调与呈现都被钳在 60Hz（p50 16.667ms）。
   - 原生 AppKit `CAMetalDisplayLink`：117.8–119.0Hz，p95 8.334ms，说明屏幕与合成器支持 120。
   - Catalyst 专用线程 `nextDrawable` + `presentDrawable:atTime:`（8.333ms 网格，最多领先 2 个周期）：
     118.4Hz，p50/p95 8.333ms；ASAP 模式 118.5Hz。
   因此不用 `CAMetalDisplayLink`。Pacer 在专用高优先级线程上运行，以最近的正 `presentedTime` 为相位
   锚点维护 120Hz 网格，每个网格点取一个真实图层 drawable，按“生成帧(N-1→N) → 真实帧 N”严格交替
   出队并 `presentDrawable:atTime:`；队列空时跳过该网格点（计为重复/掉帧）。真实帧 N 晚于生成帧
   一个周期，额外延迟约 1 个源帧间隔，这是插帧固有成本。启用 Pacer 时只有 Pacer 线程对真实图层调用
   `nextDrawable`（游戏只拿代理 drawable）。网格周期取屏幕 `maximumFramesPerSecond`，非 120Hz 屏幕
   按其刷新率工作，生产者目标设为刷新率的一半。
4. **FI 编码放进独立 CB**（同一游戏队列、紧接游戏 CB 之后提交），用 `GPUStartTime/GPUEndTime`
   测得 FI 本身耗时，并把 FI 失败与游戏 CB 隔离。若实测证明独立 CB 增加不可接受的开销，
   回退到同 CB 并用 counter sample 计时。
5. **历史连续性**：源帧间隔 ≤ 100ms 且路径/投影一致时不重置历史，把真实间隔写进 `deltaTime`；
   只有场景切换、相机 cut、投影变化、分辨率变化、源帧序号断裂才重置。重置后至少两次 warmup
   不输出生成帧。
6. **生产者节拍**：FG 激活时把游戏目标设为 60（vSync=0），关闭时恢复 `UFR_FPS`。Auto 模式下，
   若原生帧率持续 ≥ 100 或 < 40 则不启用 FG（前者无收益，后者插值间隔过大）。
7. **安全回退**：任一 GPU 错误、输入形状不符、显存预算超限、连续 8 个显示回调无 presentedTime、
   窗口/分辨率变化，立即停止准入、排空在途资源，把代理 drawable 退回真实 `nextDrawable`，恢复
   原帧率目标。回退后在冷却时间（默认 10 秒）后由 Auto 重新尝试，失败超过 3 次则本次进程不再尝试。

## 配置与统计

- 配置键（沿用 `ufr-config.json` + 环境变量）：`UFR_FG` = 0 关 / 1 开 / 2 Auto（默认 0）；
  `UFR_FG_PRODUCER_FPS`（默认 60）；`UFR_FG_HUD`（默认 1）。原 request 文件机制保留，仅用于有限实验。
- 状态 `ufr-game-fg.status.json` 新增并在 HUD 显示：
  `nativeFPS`（游戏 CB 完成的源帧速率）、`generatedFPS`（生成帧带正 presentedTime 的速率）、
  `presentFPS`（所有带正 presentedTime 的帧速率）、`displayHz`（屏幕刷新率）、
  `fiGPUms`（p50/p95）、`repeatVsyncs`、`historyResets`、`fallbackReason`。
  每个指标都必须来自 presentedTime 或 GPU 时间戳，不能来自 CPU present 调用次数。

## 验收门槛

- 关闭 FG（`UFR_FG=0`）时：现有回归测试全部通过，渲染路径与基线一致（不经代理 drawable）。
- 打开 FG：固定场景、固定镜头连续 60 秒，`presentFPS ≥ 115`，生成帧占比 45–55%，相邻 presentedTime
  间隔 p95 ≤ 9.5ms，GPU 错误 0，结束后插件资源归零。
- 图像：生成帧与相邻真实帧的采样对比，必须不同于前后两帧，并通过既有中点门限；
  对快速转镜、角色边缘、粒子、UI 文字各留一组截图。
- 任何一项只能用实际日志、状态文件、presentedTime 序列或截图证明。
