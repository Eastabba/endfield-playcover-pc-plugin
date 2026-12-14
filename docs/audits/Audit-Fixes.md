# 审计修复记录

日期为 2026-11-18（上海时间）。变更在已有未提交工作树上实施。对照矩阵记录改动前的状态，回归记录绑定构建和执行环境。

| 编号 | 优先级 | 根因与影响 | 实施及正常调用入口 | 回归与处理状态 |
|---|---|---|---|---|
| AUD-01 | P0 | 候选安装器使用可被优化模式移除的断言。临时夹具中，错误的当前插件摘要仍进入替换流程。全文件读入使 GB 级插件校验需要相近大小的临时内存 | `tools/install_dualsense_candidate.py` 的 `proof` 按 1 MiB 分块读取，`main` 用显式错误检查候选、原件、备份、staging、VFS 来源及替换结果。替换前重新核对原件、VFS 和进程状态 | `python3 -O` 的红测复现，修复后同场景拒绝，合法替换保留独立备份。真实游戏安装未执行 |
| AUD-02 | P1 | 三条部署路径只做部分身份检查，默认安装前无法及时发现错误版本、缺少 UnityFramework 或目标进程仍运行 | `tools/install_preflight.py`、`install.sh`、`install-resolution-guard.sh` 和候选安装器共用预检。正常安装匹配国际服 bundle、已登记版本和 ARM64 UnityFramework UUID。替换前再次预检并核对 staging 与旧件备份 | 国际服 1.6.3 现装包的只读预检通过。夹具拒绝未知版本、缺少框架、候选不符及暂存期间的客户端或插件变化。1.5.3 已登记 UUID 源自守卫历史，当前版本未做该客户端的游戏实测 |
| AUD-03 | P1 | 主插件来源指纹维护手工枚举，漏掉实际编译的 `UFRDesktopInputSystem.hpp` | `build.sh` 与 `tools/build_source_hash.py` 用相同编译参数生成依赖，归一化本地路径并摘要实际 `.incbin` 载荷。发布前再次扫描并比较依赖及内容摘要，输入有变动时要求重新构建 | 对比 Clang 依赖定位原始缺口。带空格的头文件和汇编载荷变化均改变新指纹，缺失载荷使构建检查报错。完整构建和 strict 签名通过 |
| AUD-04 | P1 | 旧键鼠插件存在时，空白或冲突配置仍可启用本项目第二套处理器 | `UnityFPSResolutionUnlocker.mm` 的 `cfg_desktop_force` 检测标准 `UserPlugins` 中的旧插件，将该目录布局下的键鼠所有权交给旧插件。独立部署仍使用原来的 `UFR_DESKTOP` 默认值 | 生命周期夹具验证有无旧插件的路径。游戏内焦点、滑索和覆盖层未实机验证。只要旧文件保留在标准位置，内置键鼠桥会停用 |
| AUD-05 | P1 | macOS 27.2.1 的 Catalyst 夹具观测到 Foundation 使用共享 Darwin 临时目录。并行夹具会删除其他 PID 的 Spatial 证据或消费诊断请求。独立 Catalyst 进程未自然加载 AppKit | `tests/fixture_temp_directory.hpp` 给 Spatial、主插件和守卫生命周期测试提供各自运行目录。校验请求写入和 trace 读取。AppKit 测试显式加载系统 AppKit，再测试同一生产入口 | `tests/cpp-spatial.sh` 的原生及 Catalyst CPU 夹具通过。生命周期覆盖通知、在途任务、退出回退、AppKit、旧输入所有权和守卫退出 |
| AUD-06 | P1 | 显式传入替代游戏路径时，标准安装器仍可能更新默认游戏容器的 Discord 链接 | `install.sh` 把 Discord 链接准备绑定到默认生产路径。替代目标仍经过候选、备份及原子替换入口 | 目录边界已核对源码。合成目标通过版本、进程及备份步骤，系统在创建插件暂存文件时返回 `Operation not permitted`，替代安装端到端待验证 |
| AUD-07 | P0 | 安装入口允许插件路径经符号链接指向包外。先校验路径、稍后按路径创建文件的流程还会遇到目录变化 | `install_preflight.py::plugin_target` 拒绝包内的链接目录或链接目标。三个入口使用 `tools/install_plugin_transaction.py` 按目录描述符排他创建暂存文件并原子重命名 | 临时链接目录、链接目标和并发目录替换场景均拒绝。流水复制使用有界内存，暂存需要足以保存整个新插件的磁盘空间。真实生产部署待验 |
| AUD-08 | P1 | 产品呈现器长期保留每个 pair、呈现观察及 Drawable 标识。历史实机已有近 10 万 pair | `tools/UFROffscreenPresent.hpp` 的产品状态只保留首 128 对与末 16 对、128 条近期呈现和 256 个近期 Drawable 标识。累积 pair 计数单独保存。有限实验的全量观察保持原行为 | 10 万次 CPU 压测和 ASan/UBSan 通过。近期重复 ID 仍拒绝，产品的详细报告仅含可保留的观察样本。长期游戏 RSS 未实机验证 |
| AUD-09 | P1 | 真实 Drawable 夹具的提交 block 落后于产品 ABI，编译无法进行 | `tools/offscreen-display-gpu-fixture.mm` 对齐事件等待、生成纹理翻转与原始 copy 路径 | AppKit 和 Catalyst 能构建。两类独立窗口获得 `MTLStorageModeManaged` Drawable，现有产品门禁要求共享存储，运行在实际提交前停止。真实游戏 Drawable 与事件时序需要单独验证 |

## 下一批修复的技术依赖

- 独立输入审计发现生产 Legacy Input 轴采用首次读取清空，并以约 250 ms 保留边沿。修改消费规则需先用可验证的 Unity 帧边界和多消费者统计覆盖滑索、对话、战斗、地图和输入焦点。
- 失焦、原生覆盖层与退出的输入回收需要覆盖鼠标关联、触摸转发、按键状态和 Input System 各自的所有权。现有通用键鼠 fixture 覆盖 ABI 和状态类。
- 自动恢复需要把现有插件备份、VFS 证据和修改冲突核验接入统一恢复记录。当前候选安装工具保留独立备份，标准安装输出备份路径。
- 插入参考项目的场景植被实例、原版 GTAO 变体或角色着色程序需要可验证的本地合法输入、客户端布局和渲染结果。参考维护者未公开完整构建输入。
- 帧生成产品健康反馈目前能观察实际呈现和队列健康。持续低生成率的回退门槛需要受控的真帧活动和真实 FI 饥饿证据，避免 Warmup、暂停及低帧率切换误触发。继续使用 `pacerGridHz` 解读实际网格，顶层 `targetPresentedFPS=120` 表示验收目标。

独立审查子任务误删了一个已有的临时 dSYM。它从保留的二进制重建同名文件，UUID 一致，原调试符号无法证实已完整恢复。路径为 `/private/tmp/ufr-review-current-offscreen-tsan.dSYM`。

## 第二轮修复

- DisplayLink 独立夹具改用每次回调可用的预生成纹理，按 API 顺序提交和呈现，同时采集 CPU 编码、GPU 完成、正呈现时间戳和两种呈现速率。
- Offscreen 独立夹具对每对连续合成帧调用 MetalFX，预热后实测呈现和候选租约。原生定长和产品调度模式严格验收通过。Catalyst 的窗口预热和节奏结果仍有波动。
- 游戏 FG 记录 ABI、field、final 与实际 Drawable 尺寸来源。准备和扫描超时有界，未匹配尺寸时保持原生供帧，支持尺寸重新观测后重新准备。保存的关闭状态会停止并排空会话。
- 在首次 FG 轮询前载入已保存的选择。后台限帧采用默认关闭的 `UFR_BACKGROUND_FPS`，限帧期间暂停产品 FG 和暂用 vSync 0，回前台后按原配置恢复。已通过签名主插件和模拟 Unity 的 Catalyst 入口。
- 有限和产品呈现器在每次真实 Drawable 提交后排空临时 Objective-C 引用。CPU 生命周期和故障负控通过，真实刷新率复跑仍存在波动。
- 失焦改用实际 Unity 焦点，UIKit 保留作回退。真实游戏的产品 FG 关闭、排空与回前台重新激活已验证。后台 FPS 请求 15 时，引擎持续读回 60。
- 实际呈现持续健康时才补充临时重试预算。超出预算的未呈现失败进入普通回退和冷却。CPU 夹具覆盖低刷新率样本、健康样本和预算耗尽，实机也记录到三次重试后的冷却。
- Apple Silicon offscreen GPU-only 目标支持系统返回的 Managed Drawable，获取失败、纹理不兼容与重复标识各自入报告。
- 安装暂存创建失败明确报告操作、errno、目标目录权限、owner 与有效身份。合成权限测试验证拒绝时保留原插件。现用国际服 1.6.3 完成暂存、签名复核、原子部署与原件恢复。
- 内置键鼠对 Quartz hide/show 和鼠标关联使用配对状态。切出应用时中和 Legacy Input 与 Input System，恢复焦点不重放旧边沿。
- 标准安装拒绝用旧产物对应新的工作树来源。帧状态记录编译时来源摘要与 PID。分辨率守卫安装支持仅有主插件的布局。
- 定长插帧脚本接受了客户端会丢弃的下划线标签，现场请求因此未被认领。修正 `tools/run-game-fg-window.py` 的标签校验与提示，允许指定实际部署的构建清单。CLI 回归覆盖下划线、连字符、24 字符和 25 字符，修复后的定长请求尚未完成实机复跑。
- 音频 Bank 转换器以合成规则运行结构与精确替换回归。完整私有证据门仍以独立缺失状态退出。见 [第二轮验收](Second-Round-Validation.md)。
- 调度实验保留即将到期的网格点并改善部分夹具结果，但国际服标题页呈现零插帧。实机对照后恢复原来的时隙推进。队列满时仅释放新到的任务，保留队列内已进入或将进入呈现的候选。状态增加 `sourceOverflowDrops` 和 `candidateTimeoutDrops`。并发停止保留在途任务至回调返回，呈现器析构将调度线程的等待移到呈现队列。CPU 回归分别复现错误计数和提前释放，修复后通过。
- `UFROffscreenPresent.hpp` 只为有限验证路径创建生成方向转换的中间纹理。产品模式保留三个共享源槽并直接使用已经持有的 MetalFX 输出，继续校验纹理尺寸、用途、设备身份和内存预算。3024×1890 独立夹具的呈现器自有纹理峰值减少 68.25 MiB，三个源槽与四个源槽的 Catalyst 严格节奏通过率相同。见 [第二轮验收](Second-Round-Validation.md)。
- `UFRFXSettings.hpp` 修复退出时已保存但未应用的 FG 偏好显示，启动复用同一应用入口，设置报告独立反映保存值、控制器模式、待应用状态及构建来源。磁盘写失败时保留原值。原生 Catalyst 和生产 Lua 脚本回归通过。
- `UnityFPSResolutionUnlocker.mm` 在后台 FPS setter 返回后立即读取 Unity 的值并写入状态。国际服 1.6.3 的标题页在请求 15 后仍立即读回 120。Unity 渲染间隔回退在实机报告不可用，隔离试验后撤回。
- `UnityFPSResolutionUnlocker.mm` 在已确认的 1.6.3 运行时发现 Unity 的 `CADisplayLink`。只有明确的高于目标的即时读回才触发回退。它保存原显示范围，回前台或链路替换时恢复，外部改写则解除持有。AppKit 与 Catalyst 独立窗口都实测约 15 Hz 回调和恢复后的约 60 Hz。国际服回退尚待实测。
- 后续在国际服 PID `32436` 复现 Unity setter 请求 15、即时读回 60。回退将显示链范围读回为 `[15,15,15]`。回前台时外部已改写范围，插件解除持有，FG 重新开始呈现。隐藏期间 Drawable 零回调，可见失焦时的实际帧率待测。见 [第二轮后台与插帧恢复实测](Second-Round-Validation.md#国际服后台显示链与插帧恢复)。
- `tools/install_plugin_transaction.py::stage_plugin` 在创建暂存前比较候选文件大小及目标卷可用空间。低空间时打印含两个字节数的 `ENOSPC`。旧实现会开始暂存复制，回归红测已复现。真实小容量卷与独立复核覆盖提前拒绝、容量相等的比较分支及复制中途空间用尽的清理。见 [回归记录](Regression-Tests.md)。
- `UFRFXSettingsLua.hpp` 使 FX、FG 行跟随原生开关模板和查询表的重建，保证两个开关重绑保存回调。共享模板只包装一次。可执行 Lua 回归复现旧实现的重建失败，并验证共享模板上的拒绝保存回显。见 [第二轮验收](Second-Round-Validation.md#自动输入投递与设置页重建)。
- `launcher/` 与 `tools/launcher_backend.py` 增加签名原生启动器。配置按用户实际编辑的键合并，FX、FG 各自按原格式保存或恢复默认。运行面板清除退出进程和来源不一致的状态。独立复核复现的大配置写后无法重读已改用紧凑编码并检查序列化后的大小。见 [启动器验收](Second-Round-Validation.md#原生启动器与配置往返)。
- Catalyst 测试启动前对照当前工作树的构建输入和签名产物 SHA-256，后台状态同时核对进程 PID 和编译来源。旧工作区产物在加载任何测试进程前以非零退出。
- 成对呈现时序终止此前在产品状态中归为 `unknown`。`UFRGameFrameBridge.hpp` 将三种呈现后端的时序故障归为 `presentation-timing`，`UFROffscreenPresent.hpp` 的日志只在达到终止条件时标为 `failure`。原有阈值和呈现回退路径继续适用。终态提取测试先复现旧分类，修复后 O0、O2 和 ASan/UBSan 通过。
- `UFRDesktopMode.hpp` 修复 Legacy `GetKey` 参数类型判断，优先解析静态 `KeyCode` 重载。Desktop 输入所有权在按键与鼠标路径齐备后才交接。原生触摸在接管完成、后端健全及光标锁定时才抑制。部分 Hook 会在后续继续安装，已安装入口按原有幂等校验复用。
- `UFRDesktopInputSystem.hpp` 修正主键区数字键映射。GC/HID 的排列为 1 至 9、0，Legacy Unity 的 `Alpha0` 到 `Alpha9` 使用对应字符值，Input System 的数字位按 1 至 9、0 排列。分别检查两次转换能捕获原先互相抵消的偏移。全部十键的 CPU 回归通过。[Unity KeyCode 源码](https://github.com/Unity-Technologies/UnityCsReference/blob/master/Runtime/Export/Input/KeyCode.cs) · [Unity Input System 键盘布局](https://github.com/Unity-Technologies/InputSystem/blob/1.7.0/Packages/com.unity.inputsystem/InputSystem/Devices/Keyboard.cs)
- `UFROffscreenPresent.hpp` 的生产完成入口曾将 ready 布尔值当作候选入队时间。修正为实际宿主时间，保留调度器原有就绪窗口。生产入口到调度器的虚拟时钟测试复现了旧版立即超时。实机标题页单变量对照中，匹配的一分钟窗口超时数由 997 降至 0，实际呈现由 102.95 升至 117.60 Hz。
- `UFRFramePacer.hpp` 和 `UFRGameFrameBridge.hpp` 以有界样本记录候选超时年龄及 FI 提交、GPU 启动、回调和就绪标记间的耗时。`UFROffscreenPresent.hpp` 的详细报告保留提交调用返回时间，并将同步配对日志移出呈现器锁。旧版在输出日志时占有呈现器锁，修复后竞争线程可取得锁，终止条件仍能停止呈现。
- HUD 的产品状态更新原先每次生成两份详细呈现快照。现在共享一份聚合快照，以近期真实源帧的 GPU 完成和呈现时间计算延迟。终态继续走既有详细报告。原有呈现计数与健康重试判定均有针对性回归。
- `UFRDesktopMode.hpp` 在鼠标或键盘来源断开时分别中和 Legacy 和 Input System 状态，并忽略旧设备迟到回调。UIKit 键盘回退要求实际 first responder。接管门保留关键键鼠链路，可选 Hook 缺失时仍可接管。DeviceInfo 只从原有移动端状态写入，读取两个实际值确认。失败或设备失联时对账插件持有的字段，保留外部改动。恢复两轮后仍失败时记入状态并关闭本进程接管。Input System 中和事件本身的拒绝重试仍待覆盖。
