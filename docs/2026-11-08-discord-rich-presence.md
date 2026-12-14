# Discord 官方 Rich Presence 对照记录

日期：2026-11-08。目标是在 PlayCover 运行 iOS 版《明日方舟：终末地》时，向 Discord 发布与 PC 客户端相同的官方游戏活动。

## PC 包证据

只读参考目录：`<ENDFIELD_PC_DIR>`。

- `discord_partner_sdk.dll`：Discord Social SDK `1.8.14985`，SHA-256 `3dd047c07e3f703618e3345c96221d05d6a720f05e090a27e46c3525fbfbc54e`。
- `socialsdk_gf.dll`：SocialSDK_GF `2.30.0`，SHA-256 `b5d902b1bc34d716c96fe444b194c1c3ad3566e4d5ea13f2542fc285df63888e`。
- 官方 Discord 应用页面：[Arknights: Endfield](https://discord.com/game/arknights-endfield-1461154307171811401)，应用 ID `1461154307171811401`。

`SocialSDKSetRichPresence` 解析以下字段：`gameName`、`roleID`、`roleName`、`roleLevel`、`serverName`、`button1`、`button2`。角色名为空时回退到 `Endministrator`。状态文本使用 `Lv.{} | {}`；只有等级时使用 `Lv.{}`，只有服务器时直接使用服务器名。随后它设置 `Discord_Activity` 的 name、details、state 和最多两个按钮，调用 `Discord_Client_UpdateRichPresence`。

PC 的这个路径没有设置 `assets` 或 `timestamps`，游戏图标和正式应用名称由 Discord 的应用 ID 提供。插件因此也不发送伪造的图片 key 或启动时间。

## 插件实现

`UFRDiscordPresence.hpp` 在插件加载时启动单独的后台线程：

1. 通过 `confstr(_CS_DARWIN_USER_TEMP_DIR)`、沙盒 `TMPDIR` 和容器 `NSTemporaryDirectory()` 查找 `discord-ipc-0` 至 `discord-ipc-9`。
2. 发送 JSON-RPC 握手 `{"v":1,"client_id":"1461154307171811401"}`，等待 `READY`。
3. 发送 `SET_ACTIVITY`，只包含 PC 同款的 `name`、`details`、`state` 和可选按钮。
4. 保持连接；Discord 退出后低频重连。游戏退出时发送 `activity:null` 并关闭连接。

登录前活动详情短暂使用 `Endministrator` 回退值。进入游戏后，插件从 `GameInstance.serverZoneManager.m_curServerZoneData` 的只读字段 `m_nickName`、`m_level` 和 `m_serverName` 读取当前角色资料，并热更新为 `角色名` / `Lv.等级 | 服务器`；三项变化会重新发送。`UFR_DISCORD_AUTO_PROFILE=0` 时改用 `UFR_DISCORD_ROLE_NAME`、`UFR_DISCORD_ROLE_LEVEL`、`UFR_DISCORD_SERVER_NAME` 和 `UFR_DISCORD_STATE` 手动配置。插件不读取或上传游戏登录令牌。

状态写入 `~/Library/Containers/com.gryphline.endfield.ios/Data/tmp/ufr-discord.status.json`，记录 socket、连接、发送次数和最后错误。

## 验证

- `bash tests/discord-presence.sh`：验证状态组合、JSON 转义、无 assets/timestamps、帧格式、官方 client ID，以及真实 Unix socket 上的握手 / `SET_ACTIVITY` / 清除完整往返。
- 本机 Discord 实测：官方应用 ID 被接受，活动响应包含 `name=Arknights: Endfield`、`details=Endministrator`、`state=Lv.80 | Asia` 和 `application_id=1461154307171811401`。
- 2026-11-08 从 PlayCover UI 启动游戏 PID `31327`，插件状态为 `connected`、`activitiesSent=1`；Discord 个人资料显示官方 `ARKNIGHTS: ENDFIELD` 图标、“正在玩 Arknights: Endfield”、`Endministrator` 和 Discord 客户端自己的会话计时（插件不发送 timestamps）。通过游戏应用菜单退出后，状态变为 `stopped`，Discord 当前动态只剩语音频道，游戏活动已清除。
- 自动资料版本在实际登录后读取到真实角色名、`Lv.<N>`、`Asia`，状态文件同步为 `details=<role>`、`activityState=Lv.<N> | Asia`、`activitiesSent=2`；Discord 卡片显示同名、同级、同服务器。
- 卡片底部单独的等级行来自用户 Discord 个人资料的 Game Stats Widget（Authority Level），不是插件发送的额外等级字段；不同用户是否显示该行取决于其 Discord 账号是否启用了该游戏 Widget。
- 安装后的 dylib SHA-256 为 `e0bf64a93b38890640e584495ea448df86837249de71171f501c6720da984c53`，与 `build-manifest.json` 一致。
- 本地协议通过不代表 Discord 客户端版本永远兼容；后续客户端更新需要重新观察握手和活动卡片。

## 边界

- 该功能只发布 Rich Presence，不包含语音、好友、游戏统计 Widget 或 Discord 账号绑定。
- 插件只读取 iOS 客户端登录后的本地 `ServerZoneData`，不携带账号令牌，也不调用 Gryphline 的账号绑定 API；因此不会获得 PC 端服务端附带的额外统计或自定义按钮。
- 自定义按钮必须使用 `https://`，任一组 label / URL 不完整时会被忽略。
