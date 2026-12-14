# MetalFX 启动请求被内部观察作用域消费

用户在着色器缓存测试后指出当前场景再次模糊，右上角虽显示 3024×1890，却没有此前的 MetalFX Scaling 信息。

## 实际故障与恢复

PID27235 的保存偏好为 ON，`controllerActive=true`，但 `gpuEvidence=null`，Metal 状态中也没有 `cppSpatialContinuous`。大量实际场景颜色/深度附件仍为 2016×1260，最终 drawable 才是 3024×1890。控制器策略生效不能作为 MetalFX 已执行的证据。

启动时第一次 `apply_all()` 位于 `UFRProbeScope` 中。若当时真实相机已可用，FX 设置控制器会消费保存的 ON 请求并将场景比例设为 2/3；Spatial arm 自身却拒绝 `g_probeInternal` 调用。后续普通 tick 不再有待处理选择，因而可能持续处于低分辨率输入、没有 Spatial 重建的状态。这是与启动时相机就绪顺序相关的问题。

现场使用现有 `ufr-cpp-fx.request` 在普通回调中重新请求持久 Spatial，实际 GPU 完成计数恢复增长，保存偏好保持 ON。恢复前后状态分别保存在本地证据 `blur-before-recovery-pid27235-20261025.json`、`blur-after-recovery-pid27235-20261025.json`，原始画面见 `blur-recovery-spatial-pid27235-20261025.png`。

## 修复与测试

`UFRFXSettings.hpp` 在内部观察作用域直接返回，延后整个 FX 设置 tick。保存选择留给下一次普通主线程 tick 处理，不在该作用域中降低场景比例，也不提前消费请求。没有通过反复重启失败 GPU 路径掩盖错误。

`tests/cpp_fx_scale_tests.mm` 调用真实 `ufr_fx_settings_tick()`，仅对外部 managed/GPU helper API 提供显式 CPU doubles。测试使用匹配游戏的 bundle identifier，验证内部作用域保留选择、普通 tick 请求一次持久 Spatial、后续 tick 不重复启动。旧实现实测 `pending=0`，正确失败；修复后全部模式通过。它不单独证明 GPU 完成。

- RED：`fx-startup-real-tick-red-20261025.log`。
- GREEN：`fx-startup-regression-20261025.json`，包含 `cpp-fx-scale.sh`、`cpp-spatial.sh` 和 `tests/run.sh`。
- 新二进制 SHA-256：`c632de829920c4b19179080670a0b86caeb1d091bd09d548ac93709b6ebeaff1`；工作区/安装一致，严格签名通过，安装前后记录大小、SHA、inode、nlink 并原子替换，旧版保留硬链接备份。
- PlayCover UI 启动新 PID38035，保存选择自动生成 `tag=settings-1` 的持久 Spatial，实际 GPU 完成计数增长且错误为 0；没有手动恢复请求。初始及真实场景证据为 `fx-fixed-startup-first-observation-20261025.json`、`fx-fixed-startup-scene-pid38035-20261025.json`。

本次恢复的是 2016×1260 → 3024×1890 的插件 MetalFX Spatial 路径，不能称为 3024×1890 原生场景渲染。下文记录同视角视觉对照和用户模式选择；受控性能比较、全场景稳定性以及整体增强目标仍待完成。

## 同视角原生对照与用户选择

用户同意保持角色和镜头约 30 秒，随后使用既有控制器短时切换到原生模式，未改写保存的 FX 偏好。原生稳态 6 秒样本中，已追踪的 2016×1260 场景颜色/深度附件增量全部为 0；3024×1890 的颜色 format92 增加 1251、深度 format260 增加 1660，GPU 错误为 0。它证明本次样本中的实际场景目标升至原生尺寸，不能外推每个辅助 pass 或整个游戏。

两张桌面采样原图为本地截图 `clarity-ab-spatial-pid38035-20261025.jpg` 与 `clarity-ab-native-pid38035-20261025.jpg`。文件是 2732×1764 JPEG 桌面截图，不是无损的原始 3024×1890 GPU readback；渲染尺寸结论来自独立附件计数。没有从这两张静态图声称全场景性能优劣。

对照结束后恢复 `spatial-after-ab` 持久 Spatial，并观察到实际 GPU 完成继续增长、错误为 0。用户明确选择“MetalFX 更清晰，保留 MetalFX”。保存偏好为 ON，已按该选择保留。选择证据为 `clarity-ab-user-selection-20261025.json`；几何稳态证据为 `clarity-ab-native-steady-pid38035-20261025.json`。这仅验收当前对照中的画质模式，整体最高画质、PC 纹理迁移及全场景稳定性目标仍未完成。

## 后续游玩退出，稳定性未验收

PID38035 随后于 20:12 正常游玩时自动退出，用户明确确认不是主动退出。此前的 GPU 完成和错误计数不能作为进程长期稳定性通过的证据。崩溃及独立调试工具复现实验见 [Frida 断开后异常展开排查](2026-10-25-frida-detach-unwind.md)。新进程保留用户选择的 MetalFX，使用不接入 Frida/LLDB 的观察对照；目前没有归因到 MetalFX，也没有宣布游戏闪退已修复。
