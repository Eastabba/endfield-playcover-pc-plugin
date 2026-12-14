# 回归测试与证据边界

2026-11-18，Apple M4 Pro（Mac16,8），macOS 27.2.1（26B131），Xcode 27.2（27B52），Catalyst ARM64 15.0 目标。本轮构建、签名和自动测试在 `/tmp/ufr-bmf-audit.e46VON/local` 运行。原始日志和 JSON 位于同级 `logs/` 目录。参考公开仓库检出位于 `/tmp/ufr-bmf-reference.Lq8wsp`。

| 验收范围 | 命令或报告 | 观测结果 |
|---|---|---|
| 完整构建及签名 | `bash build.sh`、`bash build-resolution-guard.sh`、`codesign --verify --strict` | 两个 dylib 构建并签名成功。主插件构建有 MetalFX SDK stub 标注 macOS 的既有链接警告。主插件 SHA-256 为 `541e7c9b900ccc635041c936ffbf97a1bd7e88f911356e04087243c26524cdaf` |
| 静态分析及编译警告 | 两个入口用相同 Catalyst 架构执行 Clang `--analyze`，输出 `analyzer-main.log`、`analyzer-guard.log` | 基线分别报告 7 和 2 个诊断，涉及环境读取空值的路径推导、文件流、死存储、Metal 统计块捕获。常规构建开启 `-Wall -Wextra -Werror`。分析诊断留作逐项复核 |
| 原生初始化与重启 | `bash tests/catalyst.sh` | 14 个独立 Catalyst 进程入口通过。覆盖构造函数、配置优先级、线程注册、签名不符、方法缺失、枚举失败和原生读回 |
| FX 设置、Spatial、输入 | `tests/fx-preference.sh`、`tests/cpp-fx-scale.sh`、`tests/cpp-spatial.sh`、`tests/cpp-spatial-integration.sh`、`tests/desktop-input.sh` | 通过。Spatial 和生命周期首次并行执行暴露共享临时文件问题，改用私有目录后验证通过。桌面夹具覆盖映射、Input System ABI 及 CPU 状态；滑索、对话等游戏场景未实机验证 |
| 终止和资源回收 | `bash tests/lifecycle.sh` | 通知后停止、在途诊断排空、正常退出回退、迟到回调、AppKit 入口及守卫退出均通过。完整游戏进程异常退出后的数据恢复未实机验证 |
| 设置持久化和恢复 | `tests/metal_boot_tests.py`、`tests/texture_config_tests.py`、`tests/fx-preference.sh` | 前两项分别 6、7 项通过。FX preference 夹具验证受限路径、错误输入和原子保存。未覆盖游戏的设置页交互与真实登录后重启 |
| 安装安全与兼容性 | `python3 -O tests/test_install_candidate.py`、`tools/install_preflight.py`、合成国际服包 | 10 项候选测试通过，覆盖合法替换、备份、错误 SHA、未知版本、缺失 UnityFramework、包内符号链接和并发目录与文件变化。当前国际服 1.6.3 及 ARM64 UUID 只读预检通过。合成进程运行时被预检拒绝。替代包标准安装在创建 staging 文件时收到系统拒绝 |
| 构建指纹 | `python3 tests/test_build_source_hash.py`、完整构建与 Clang `-MM` | 1 项通过，覆盖含空格的头文件、多条依赖规则、两类内容变化及缺失嵌入载荷 |
| 帧生成控制和呈现策略 | `tests/fg-controller.sh`、`tests/fg-pacer.sh`、`tests/fg-settings-ui.sh`、`tests/game_fg_*regression.py`、`tests/completion_present_regression.py`、`tests/offscreen_present_regression.py` | 均通过。CPU/O0/O2/ASan+UBSan 与否定控制按脚本定义执行。故意破坏的负控在预期位置被拒绝 |
| MetalFX FI 真实 GPU | `bash tools/fg-fi-timing-fixture.sh <report>` | 真实 MetalFX，两个尺寸各 200 次。3024×1890 输出采样均与两张源帧不同，命令缓冲完成 |
| FI 中点质量与数值负控 | 编译 `tools/game-fi-core-fixture.mm`，用 `analyze-game-fi-core-fixture.py` 对照独立 GPU 中点渲染，再运行 `tests/fi_fixture_negative_controls.py` | 小位移、高纹理和密集采样模式通过评估。默认与默认加 `--pace-60` 模式均未通过中点和移动区域误差门槛。11 个分析器负控按预期通过 |
| DisplayLink 与 Drawable | `bash tools/fg-displaylink-pacer-fixture.sh <report>` 两次 | 120 Hz 请求进入回调。有效呈现 57.08、59.56 FPS，两次均未达 115 FPS 门槛。零时间戳 34、13 条。报告状态为 `not-120hz-verified` |
| 真实复制到 Drawable 及统计上限 | `offscreen-display-gpu-fixture.mm`、`offscreen_present_regression.py` | 旧 block 参数导致编译失败。补齐后 AppKit 和 Catalyst 构建通过，实际运行由 Managed Drawable 存储模式门禁拒绝。成功提交的回调路径在 CPU 生命周期夹具验证。产品 10 万项计数仍保留，下层详细状态按固定窗口保存，ASan/UBSan 通过 |
| 纹理、光照、LOD、UI、控制器 | 全部 36 个现有 shell 门；`pc_graphics_extract`；DualSense 使用本机已有测试输入重跑 | 35 个 shell 门通过（含修复后重跑），`pc_bank_content.sh` 仍缺私有对照输入。PC 图形提取脚本 17 项中 13 项通过、4 项依赖本地导出而跳过。DualSense 运行和音频协议测试通过 |
| BetterMacField 公开测试 | `python3 -m unittest discover -s tests -v` | 14 项通过。参考项目的上游游戏记录保持原始地域、版本与场景边界 |

## 独立硬件测试数字

| 场景 | 分辨率 | P50 | P95 | P99 |
|---|---|---:|---:|---:|
| FI 单次 GPU command buffer | 2268×1418 → 3024×1890 | 10.63 ms | 19.61 ms | 22.31 ms |
| FI 单次 GPU command buffer | 2016×1260 → 3024×1890 | 11.68 ms | 20.94 ms | 22.69 ms |
| 独立 Catalyst Drawable 呈现间隔，重跑 | 3024×1890 | 16.67 ms | 18.18 ms | 29.15 ms |

GPU 数据来自合成场景，CPU 游戏帧时和完整场景显存本轮未采集。DisplayLink 两次采用同一个独立窗口夹具，两者用于复核门槛。游戏 2026-11-15 的历史场景归档中 `sustained120Verified=false`，本轮结果同样保留实际呈现门槛。

## 未覆盖或未通过

- `pc_bank_content.sh` 与 `pc_file_bank_content_tests.py` 需要完整原件及 `replacements.json`。已用当前可得 WEM/Bank 输入执行其余 DualSense 测试。
- 当前安装的关键 VFS 条目只读核验为 99,058 字节、单硬链接，SHA-256 与事故记录相同。原路径的本地 IPA 不可用，未执行逐字节 IPA 对照。游戏目录中的插件和 VFS 本轮未替换。
- 现场光追、GTAO、接触阴影、SSR、角色高光、复杂场景换图和 Temporal 真实游戏切换均未做本轮实机复测。游戏 FPS、输入延迟、显存与跨设置性能差异需要同镜头和同工况 A/B。
- 精确 120 FPS 仍未验证。后续场景验收需同一分辨率记录生产帧、真实帧、插值数量、有效 `presentedTime`、GPU 错误、超时和帧时间分布。

## 第二轮复核

在 `/tmp/ufr-bmf-round2.wl4Qnw/local` 重新执行 36 个 shell 入口，35 个通过。私有 Bank 来源对照缺依赖，退出码为 1。公开 Bank 子门经 ASan/UBSan 重跑，11 项安装候选测试及新增 Catalyst 失焦与身份回归通过。最终隔离主插件 SHA-256 为 `bd3f06eb0d7b4ed2702ee33d2f31d16169561a5ba305cc68872a0877b2a04928`，两个 dylib 严格签名复核通过。该主插件重跑 14 个 Catalyst 进程入口，全部通过。最终 FG 终止状态抽取测试和定长请求 CLI 的四个标签边界检查通过。

| 验证层 | 最终结果 | 原始证据 |
|---|---|---|
| 静态与构建 | 隔离构建与签名通过，保留 MetalFX SDK stub 的既有链接警告 | `logs/build-deploy.log`、`local/build-manifest.json` |
| 自动化 | 35/36 shell 入口通过，私有 Bank 缺输入 | `logs/shell.tsv`、`logs/pc_bank_content.sh.log` |
| 独立 AppKit | 最新严格运行 101.39 Hz，240 次 GPU 完成，严格呈现与节奏门未通过 | `offscreen-real-fi-strict.json` |
| Catalyst | 14 个入口通过。严格 DisplayLink 为 60.00 FPS，严格 offscreen 为 100.69 Hz，两个呈现目标均未通过 | `logs/catalyst-deploy.log`、`displaylink-strict.json`、`offscreen-real-fi-catalyst-strict.json` |
| 真实游戏 | 临时部署、启动进场、Spatial GPU 完成、失焦与恢复、原件回滚均有证据。FG 受输入尺寸校验限制。首次定长请求的标签无效 | `live/deployed-build-manifest.json`、`live/foreground-final-ufr-game-fg.status.json`、`live/rollback.log` |

证据目录为 `/tmp/ufr-bmf-round2.wl4Qnw`。现场指标、回滚核对及待验项见 [第二轮验收](Second-Round-Validation.md)。

后续签名主插件 `341f98b59e3da26bd00688251499eb1f954d405f346ed6d4ae7130c4c1d0e391` 的 14 个常规 Catalyst 入口通过。新增模拟应用活动状态的 Catalyst 入口也通过，实际调用的 Unity 模拟 getter 读回 FPS/vSync 为 120/2 → 15/0 → 120/2。记录位于 `/tmp/ufr-background.X73vWG/{local/build-manifest.json,catalyst.log,background-validation.log}`。前台／后台策略、FG 终止状态、FX 偏好、Spatial 启动时序与 offscreen O0/O2/ASan+UBSan/负控均有针对性复跑。

逐帧 MetalFX 夹具此前在 AppKit 定长和产品调度上通过严格门。最新含像素读回的产品调度在两平台均呈现 240 张源帧及 240 张逐帧生成候选，且至少一张实际生成 Drawable 的采样证明方向和通道处理正确。最新实测节奏仍短于目标。第二次授权部署使用较早构建，读回已保存 FG Off 后正常退出。最终构建的后台限帧及最新 FG 状态机未在真实游戏启用。见 [第二轮验收](Second-Round-Validation.md)。

追加回归先得到 32/36 通过。两项 CPU 测试发现 `CGSizeZero` 引入了现有独立测试未链接的符号，一项 Catalyst 入口发现续行语法错误。修复后这三项均重跑通过，合计 35/36。私有 Bank 缺少原始清单，继续退出 1。两个模拟焦点入口与 14 个常规 Catalyst 模式在后一版通过。最后一次真实部署的签名构建摘要为 `f0853e946906b23e4fa85cec9fee6e4089c2a422ecb75db9ef8db60a87874a65`。该版本的终态、超时和重试预算在 O0/O2/ASan+UBSan 通过。现场 3024×1890 的 FG、焦点恢复、失焦排空及回滚证据见 `/tmp/ufr-live-final.gEvS3R/`。实机的 120 FPS、15 FPS 背景供帧和 30 分钟持续 FG 均未通过技术验收。

独立夹具可用 `bash tools/fg-offscreen-live-fixture.sh appkit <新报告路径>` 或 `bash tools/fg-offscreen-live-fixture.sh catalyst <新报告路径> product` 重跑。入口保留构建摘要及实际 JSON，严格门失败时返回非零。

时隙保留实验的签名构建 `6d1ed2291c5a06696abf1aff6a377170646aa69eb04081c56192e5c782990481` 通过 `run`、`shader-timing` 和 Catalyst 入口。同构建参数下，Catalyst 硬件夹具 119.75 Hz 通过，AppKit 119.25 Hz 因两次节奏误差失败。实机标题页 0 张实际生成帧，约 29.66 Hz。基线曾短时观测约 98 FPS，后续连续未呈现。该调度实验撤回。保留的队满与停止修复通过 `fg-pacer.sh` 及四个成功编译后按预期失败的变异程序，offscreen CPU 的 O0、O2、ASan/UBSan、Catalyst 语法、旧路径及六个负控均通过。原始报告见 `/tmp/ufr-deadline-validation.gyWAsD/queue-stop-offscreen-cpu.json`。两次实机恢复和相同配置的对照见 [第二轮验收](Second-Round-Validation.md)。

包含逐对获取、提交与 FI 就绪诊断的后续构建 `8543a1c0062b80779c61da344b7ded04f75e60fd16fb44252c3d7dbe0f066636` 通过严格签名、`run.sh`、`shader-timing.sh`、16 个 Catalyst 模式以及帧调度和 offscreen CPU 回归。原始 CPU 与签名构建日志位于同目录的 `verified-*` 与 `telemetry-offscreen-cpu.json`。实际两平台均取得 480 个有效呈现，但 Catalyst 114.96 Hz 与 AppKit 119.01 Hz 的严格门均有节奏错误。实机只覆盖保存 FG Off 的标题页启动及恢复。私有 Bank 缺件状态仍沿用最近一次完整 36 入口复跑。

再次复验 36 个 shell 入口，35 个通过。私有 Bank 的公开合成用例通过，完整门仍缺 `replacements.json` 并退出 1。汇总在 `/tmp/ufr-deadline-validation.gyWAsD/full-shell-final/results.tsv`。实际 Drawable 获取过程中销毁产品呈现器的 CPU 复现 O0 测试连续通过 20 次，移除异步持有的负控编译成功并触发 libc++ 终止。加入内存修复后的 O0、O2、ASan/UBSan、Catalyst 语法、旧呈现路径和七个负控均通过。最新硬件数据见 [第二轮验收](Second-Round-Validation.md)。

最终内存修复构建的插件 SHA-256 为 `60809c37d78d9072e02337abed38daf21a3421c7351c10a7e52f252bfbefd931`。工作树与隔离构建输入摘要均为 `a7ad52aebb69215ff8dbb1390ef1efb56c6686469de70b2cc82f24b9b01acdb1`。严格签名、`run.sh`、`shader-timing.sh` 和 16 个 Catalyst 模式均通过。构建保留 MetalFX SDK stub 的既有 Catalyst 链接警告。签名清单、日志和硬件报告见 `/tmp/ufr-source-pool.8VFhR0`。

设置保存与后台诊断分支对应签名插件 `a34317dff30a357105483c51760a24e969e0c843a91d063b15efcd2af1046d04`，源摘要 `1ba1a11db3a39bdb09c9df20b85cb048c6e503b7ee1e756b3a2079be76f3df52`。该版的 `cpp-fx-scale`、`fg-settings-ui`、`run` 及 17 个 Catalyst 模式均通过。通过 `UFR_TEST_LUA` 指向隔离 Lua 5.4.9，实际执行生产脚本和 FX／FG 页面往返，日志保留在 `/tmp/ufr-settings-sync.Dr7KPu/final-test-*`。将返回值改回要求运行时覆盖成功的负控在原生夹具按预期失败。国际服的同次读回及渲染间隔候选撤回见 [第二轮验收](Second-Round-Validation.md)。

Catalyst 回归入口加入构建来源、产物 SHA-256 和严格签名校验。工作区保留的旧产物在启动模拟宿主之前按预期被拒绝，来源一致的隔离构建重跑通过 17 个模式。后台用例核对实际 PID 和插件内嵌来源。日志为 `/tmp/ufr-settings-sync.Dr7KPu/stale-binary-rejected.log` 和 `/tmp/ufr-settings-sync.Dr7KPu/fingerprint-catalyst.log`。

早一版内置键鼠修复的签名产物 `d6c790d9c6ce01763c95ce922d94f5ca2756a9a0b71a24225b563cbdc8b6b18b` 通过 `desktop-input.sh`、`lifecycle.sh`、`run.sh` 和全部 17 个 Catalyst 模式，并用于 PID 93257 的真实国际服标题页试验。该安装的键鼠由独立旧插件接管。后续以真实 readiness 驱动的生命周期夹具覆盖缺鼠标按钮、缺键盘、部分 Hook 补齐、设备失联和原触摸恢复。数字键覆盖全部 10 个主键区数字的 Legacy 与 Input System 转换。新增目标的红绿日志位于 `/tmp/ufr-desktop-repair.jeEkRR`。

成对时序故障归类的终态提取回归通过 O0、O2 和 ASan/UBSan。离屏呈现测试通过 O0、O2、ASan/UBSan、Catalyst 语法与旧呈现路径，七个变异负控按预期失败。控制器测试也通过。报告为 `/tmp/ufr-desktop-repair.jeEkRR/{fg-terminal-timing-final,offscreen-timing-final}.json`。

包含接管门和呈现故障分类的隔离构建 `38e304a1197a078aee439994a2a5c892da10aa97615bae081c8e996d38780884` 通过严格签名和全部 17 个 Catalyst 模式。之后补上的数字键修复单独通过主工作树的 `desktop-input.sh` 与 `lifecycle.sh`。构建、Catalyst 和主工作树生命周期日志分别为 `/tmp/ufr-desktop-repair.jeEkRR/{combined-build,combined-catalyst,main-current-lifecycle}.log`。

产品候选计时修复的签名构建 `c0496a2b61de821391183116eb475c9f372801e1ec66572bed940d5bc354612e` 通过严格签名、17 个 Catalyst 模式及离屏呈现的 O0、O2、ASan/UBSan、Catalyst 语法、旧呈现路径与七个变异负控。固定宿主时钟模拟先在生产完成路径复现立即超时，修复后通过，并由独立复核重新运行失败对照。呈现日志锁复现同样在旧代码触发断言。报告见 `/tmp/ufr-desktop-repair.jeEkRR/{producer-time-offscreen-green.json,producer-time-catalyst.log,log-lock-red.log}`。

后续的产品状态快照改动使每次 HUD 刷新复用一份聚合快照，以最近源帧的呈现和源 GPU 完成时间计算延迟。回归证明旧版读取两次详细快照，新版读取一次聚合快照，并测得夹具中实际注入的 6 ms 延迟。终态提取、离屏呈现和 100 ms 缓存策略测试通过，报告位于同目录下的 `product-snapshot-{green,offscreen,cache}.json`。国际服的 117.60 Hz 来自此前精确的单变量比较。

独立复审又复现了旧呈现后端的终态延迟丢失。补回终态 pair 记录的延迟来源后，旧版 4 ms 与默认产品实时 6 ms 的测试均通过，覆盖 O0、O2 和 ASan/UBSan。红绿报告为 `product-snapshot-terminal-compat-{red,green}.json`。

内置键鼠的最终生命周期入口通过 17 项。红测分别覆盖失联后残留输入、仅安装 UIKit 回调却无 first responder、可选 Hook 未安装、DeviceInfo setter 无效或抛错、旧移动端双 setter 文义、未确认恢复所有权保留和 getter 恢复后的回滚。主工作树证据为 `/tmp/ufr-desktop-repair.jeEkRR/publish-gate2-*.log`。这些用例使用可控制的本地输入与 Unity 接口。仍需目标游戏验证内置桥及特殊场景。

当前源码的隔离构建及签名通过，来源 SHA-256 为 `648bd6c8cd042ff4370c66081eeeaae5b3f59cc22e7e4fc3d32310e84ead97bd`，插件 SHA-256 为 `f52124995bd9bf018ea00249fb9fb5cdee0d47d2fdefcb5dc6bf5669ab9c1b76`。该产物重跑 `run.sh` 和 17 个 Catalyst 模式均通过。独立复核另行重跑生命周期门，未发现源码或夹具层的阻断项，保留真实 UIKit responder、游戏内接管和失联回滚的验收条件。构建及测试记录为 `/tmp/ufr-desktop-repair.jeEkRR/reviewed-build*.log`。签名产物与国际服单变量对照是不同构建。

追加后台显示链回退后，`tests/lifecycle.sh` 通过 18 项，覆盖范围写入和恢复、系统拒绝修改、恢复重试、链路替换、外部值保留以及未知 Unity 构建拒绝接管。使用同一实现的 AppKit、签名 Catalyst 窗口实测约 15 Hz 回调。完整插件签名和国际服该路径实测仍待执行。测试文件、红绿日志和两套窗口结果位于 `/tmp/ufr-background-link.26XwFu/`。

2026-11-20 在隔离副本运行 `build.sh` 完成 arm64 Catalyst 完整构建、来源核验和严格签名。插件摘要为 `71752edfa3478d14d5c69337ee44072530ccae2d63c6c73108080725f779091e`。编译的 `-Werror` 通过，链接器仍报告弱链接 MetalFX 的 SDK 平台提示。此构建的 `tests/catalyst.sh` 全部 17 个模式通过，另重跑 `tests/lifecycle.sh` 18 项和 `tests/fg-controller.sh` 及其四个负控。国际服同一签名构建验证标题页隐藏回退及回前台恢复呈现，未测得可见失焦时的帧率。证据位于 `/tmp/ufr-background-live.EE0iug/`。

低空间预检的 `test_install_candidate.py` 在改动前复现进入暂存，修复后普通及优化模式均通过 13 项。16 MiB 独立卷报告需要 17,391,616 字节、可用 16,343,040 字节，实测拒绝发生在生成暂存文件前，原插件身份保持。独立复核检查了四个调用者、容量相等的比较分支和复制中途 `ENOSPC` 清理。签名、并发身份检查及原子替换仍由共享事务执行。日志为同目录的 `install-{red,green,optimized,real-enospc}.log`。

设置模板重建增加真实 Lua 5.4.9 回归。修改前在同一控制器的模板更换检查失败，修复后原有往返、模板和查询表重建、跨实例共享模板及拒绝写入的回显均通过。`cpp-fx-scale.sh` 与 `fx-preference.sh` 的 AppKit 和 Catalyst 路径通过，`csm-quality.sh`、`cpp-spatial-evidence.sh` 及 `cpp-spatial-integration.sh` 的既有路径也已复跑通过。后两项验证 CPU 契约，存档的画面仍待实测。独立签名 Catalyst 输入夹具观察到两组 UIKit 间接指针边沿、一次原生按钮动作及零 GameController 或 Quartz 对应按钮变化。证据见 `/tmp/ufr-input-delivery.jARerO/`。

独立复核后补齐临时缺失原生控件的处理。负控触发 `itemControl` 为空时的 Lua 错误，绿测证实其余行照常初始化，控件准备好后下一次刷新补绑。测试也覆盖缺少 `getfenv` 时从全局 `GEnums` 解析 Toggle。原有查询表的索引语义保留，真实 XLua 设置页仍待验收。日志为 `settings-missing-control-red.log` 和 `settings-final-green.log`。

`tests/fg-settings-ui.sh` 现要求实际执行 Lua 夹具。最小 `PATH` 的同一负控中，缺解释器先前在文字检查后返回 0，修复后报告动态夹具未运行并返回 1。明确指定 Lua 5.4.9 时，静态检查和生命周期夹具均通过。日志为 `lua-missing-red.log`、`lua-missing-green.log`。

重新签名的 arm64 Catalyst 构建来源为 `67a9d545018d6efb2990780f7599f9eeaa33cde12f7f5be9e6a87dbf4606b1e5`，插件 SHA-256 为 `248f6dfb89ecc5c7d04612a153d775f132d8053f0fe31337812c8fa94304ae2a`。复跑全部 36 个 shell 入口，35 个通过，包含同一构建的 17 个 Catalyst 模式及明确指定 Lua 5.4.9 的设置页测试。唯一未通过的 `pc_bank_content.sh` 已执行公开合成用例，完整私有 Bank 验收缺 `replacements.json`。清单与日志在 `/tmp/ufr-input-delivery.jARerO/full-shell/`。

原生启动器 `build-launcher.sh` 完成 Swift 警告检查、构建和严格签名。启动器 Python 3.9 定向回归 27 项通过，安装事务 13 项通过。全量 Python 收集 83 项，79 项通过，4 项跳过。隔离窗口验证配置保存回读与进程状态，现有国际服只读识别成功。产物位置、签名构建输出和 Python 回归日志在 `/tmp/ufr-launcher-validation.SzMdg3/`。
