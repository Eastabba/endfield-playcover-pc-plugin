# Frida 断开后 C++ 异常展开崩溃排查

用户确认终末地 PID38035 在 2026-10-25 20:12 正常游玩时自动退出。崩溃位于主线程 `_Unwind_RaiseException` / `__cxa_throw` 路径，PC 为未映射地址，随后是裁剪后的 Unity 和 Lua 栈。94 个线程栈中没有插件帧；这不能排除先前钩子或状态修改的影响。原始崩溃报告本地归档为 `Endfield-pid38035-20261025.ips`。

此前用当前 Frida MCP 做过只读 IL2CPP 元数据枚举，断开后才发生退出。为检验工具本身，使用 `tools/frida-unwind-probe.mm` 构建一个独立 Catalyst 小程序：等待触发文件，然后抛出并捕获 20 次 `std::runtime_error`。这些实验不加载游戏或插件，也不读取、修改游戏文件。

| 条件 | 结果 |
|---|---|
| 没有接入 Frida | 捕获全部 20 次，退出 0 |
| 当前 MCP，agent 17.17.0，attach、NativeFunction(getpid)、detach | 后续异常循环 SIGSEGV，退出 139 |
| 当前 MCP，再增加一次独立 noop 的 Interceptor 调用后断开 | SIGSEGV，退出 139 |
| 本机旧 Node binding 17.17.0，同一脚本 load/getpid/unload/detach | SIGSEGV |
| 临时隔离 Node binding 17.24.3，同一程序和顺序 | 捕获全部 20 次，退出 0；仅一个版本对照样本 |

这证明当前工具组合能在独立 Catalyst 程序中制造断开后的异常展开故障，并且一个新版样本未复现。它还不能单凭时间关联证明终末地本次崩溃的原因，也不能当作游戏长期稳定性通过。

[Frida 17.23.2 官方记录](https://frida.re/news/2026/10/09/frida-17-23-2-released/)描述了卸载后遗留 unwind broker 钩子、使后续异常跳入已卸载 agent 的修复；该记录称相关回归始于 17.19.0，而本机实测为 17.17.0。因此该文只是相关机制参考，不能认定是完全相同的缺陷。

当前运行的 MCP 仍为旧版本，没有修改其全局安装、配置或其他会话。后续不可继续用该旧 MCP 接入游戏作稳定性测量；如需进一步动态分析，应先在隔离环境验证所用实际版本与卸载路径。新版临时 npm 目录和独立探针二进制在保存输出后已清理。

游戏通过 PlayCover UI 重新启动为 PID47336，保持相同 dylib、用户选择的 MetalFX Spatial 和只读本机缓存，未接入 Frida 或 LLDB。证据 `clean-after-crash-first-observation-20261025.json`、`clean-after-crash-checkpoint-pid47336-20261025.json` 记录了仍在增长的实际 FX 完成计数和零 GPU 错误。观察期较短，活动和路线未完全受控；无崩溃样本只能作为继续排查的对照。

实验记录（本地归档）：`frida-unwind-20261025.txt`、`frida-unwind-version-comparison-20261025.md`、同名 JSON。崩溃独立复核：`crash38035-unwind-review-20261025.md`。计时器此进程明确因为容量 1024 停止，不能描述为自然过期。

补充交叉核对：实际 MCP 的独立小程序 PID47575、47389 崩溃报告同样经过 `_Unwind_RaiseException+416`、`__cxa_throw+84` 并进入未映射 PC，与游戏栈具有相同异常展开特征；摘要为 `frida-helper-crash-stacks-20261025.json`。该相似性提高工具线索的可信度，仍不识别游戏原始异常或证明唯一原因。PID47336 在 22 分钟观察快照中仍活着，实际 Spatial 完成 112932 次、错误 0；`clean-after-crash-20min-pid47336-20261025.json` 保存了对应状态。
