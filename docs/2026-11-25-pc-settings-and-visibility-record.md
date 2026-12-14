# 2026-11-25 PC 画面设置页对齐、远景修复与 NPC/小模型视距排查记录

## 1. 阶段结论

- **目标客户端**：`com.gryphline.endfield.ios` `1.6.3`（PlayCover Mac Catalyst，UnityFramework ARM64 UUID `40B9C954-0207-3FD5-9E81-E387D087D480`）。
- **参考对照**：Steam PC 客户端包体（`DesktopSettings.ini`、`WindowsPlayer_QualityTierComponent.json`、`GameAssembly.dll`、`Data/Streaming/PC`）。
- **已完成并实测通过**：
  1. 原生设置页 PC 化（`UIDropdown` 下拉列表、`Toggle` 开关、macOS 全屏/窗口 `video_full_screen` 桥接、隐藏与 PC 重复的 iOS 画质项与非 Apple 的 DLSS/FSR/Reflex 项、保留 MetalFX / Metal RT / Metal 帧生成）。
  2. 下拉菜单弹窗体验修复（`Canvas overrideSorting` 置顶遮挡修复、贴近底部时自动向上展开、向上展开顶部多余留白消除、原生选中项高亮）。
  3. 远景建筑消失修复与官方 PC `Streaming` 流式档位对齐（`pc-medium` `128/128/384/128/128`、`pc-high` `160/160/512/128/128`、`pc-very-high` `256/256/640/128/128`）。
  4. `TerrainLODFactor=1200`、`ShadowMap.ASMScreenSizeMin=0.01`、`ArtTags` `LODBias=1.0`、`EntityManager` 正确枚举索引（`1=Enemy / 2=Interactive / 3=Npc`）、`NPCCrowdLODSetting` 钩子（移除 Mobile `+1` LOD 降级并路由 `data_npc_lodconfig.json` 至 PC `0.01` 阈值）。
  5. `pc-very-high` 定向小道具 `ArtTags LODBias=0.5`（仅 11 个非建筑/非 HLOD 标签）+ `QualitySettings.lodBias=2.0` + 扩展 NPC/交互实体半径（`120/140m`、`100~120m` 淡出）。
- **尚未达到理想预期（暂停深挖，留待后续）**：
  - 用户实测反馈：即使 `pc-very-high` 全部运行期参数与钩子均已回读生效，**场景中远处的 NPC 与小模型（如立牌）实际可视范围仍不理想**。

---

## 2. 已验证的实机遥测证据

### 2.1 严格 PC 官方值对照运行（PID `31307`，`libUnityFPSResolutionUnlocker.dylib` SHA-256 `b104ecbc...`）

- `sceneLOD`：`effective = "pc-very-high"`，`256/256/640/128/128`（iOS 基线 `128/96/256/96/96`），`failures = 0`，`rollbacks = 0`。
- `gates`：`nativePCSettings / keyboardBindings / selfShadow / shadowResolution / vegetationDensity / terrainLOD / artTags / entityVisibility` 全部 `applied`。
- `observedArtTagBias`：全部 35 个标签（`tag0..tag34`）回读均为 `1.0`。
- `entityVisibility`：
  - `EntityManager`：`Enemy 50 -> 60m`、`Interactive 80m`、`Npc 60m`、`Atmo 50m`。
  - `NPCCrowd`：`visibleModelDistance [45, 65]`、`visibileAtmosphericModelDistance [45, 65] -> [65, 85]`、`shadowLODIdx 2 -> 4`。
  - PC NPC LOD 钩子持续命中：`GetHGLODConfigHash` `1299` 次、`GetPlatformLODOffset` `13689` 次。

### 2.2 `pc-very-high` 增强版实机运行（PID `39883`，`libUnityFPSResolutionUnlocker.dylib` SHA-256 `6c484ab5...`）

- `ufr-distance.status.json`（`2026-11-24T20:01:46Z`）：
  - `pcVeryHighSmallPropBiasActive = true`，`observedLodBias = 2`，`hookCalls = 58853`，`invokeFailures = 0`。
  - 11 个小道具/角色/NPC/交互/工厂标签（`tag0/3/9/10/11/12/15/16/17/28/29`）回读均为 `0.5`。
  - 建筑/地形/远景标签（`HLOD(1)/Terrain(2)/Building(4)/Rock(5)/Tree(6)/Bush(7)/Grass(8)/ShadowProxy(31)/FarSceneMod(34)`）全部保持 `1.0`。
- `ufr-pc-settings.status.json`（`2026-11-24T20:05:51Z`）：
  - `entityVisibility`：`gate = "applied"`，`Enemy 50 -> 120m`、`Interactive 80 -> 140m`、`Npc 60 -> 120m`、`Atmo 50 -> 120m`、`visibleModelDistance [45, 65] -> [100, 120]`、`visibleAtmoDistance [45, 65] -> [100, 120]`、`maxNPCRenderNum 60 -> 80`、`shadowLODIdx 2 -> 4`。
  - 钩子命中：`npcHashHits = 2823`、`npcLodOffsetHits = 30458`。
  - **额外发现的冷启动同步问题（已确认）**：`settings.sceneLOD` 持久化值为 `"pc-very-high"`，但冷启动后 `sceneLOD.requested` 与 `sceneLOD.effective` 停留在 `"pc-high"`（`160/160/512/128/128`），原因为 `ufr_scene_lod_initialize()` 从 `ufr-config.json` 读取 `UFR_SCENE_LOD` 覆盖了先前已加载的持久化偏好，仅在 UI 重新切换档位后才会切到 `pc-very-high`。

---

## 3. 已核实但尚未打通的底层线索（供后续继续排查）

### 3.1 已核实事实
1. **静态场景流式资产差异**：
   - PC 包体 `Data/Streaming/PC`：`57,087` 个文件，总计 `747.7 MB`（`map02` `309.5 MB`、`map01` `133.7 MB`）。
   - iOS 包体 `Data/Streaming/Mobile`：`56,995` 个文件，总计 `548.3 MB`（`map02` `223.2 MB`、`map01` `104.1 MB`；`map01` 的 `InitChunkData` 在 PC 上大 `1.4×~3.2×`，`449` 个 `StreamingChunkData` 体积不同）。
2. **`DynamicSceneResourceVisibilityConfig`**：已反编译比对 PC `GameAssembly.dll` 与 iOS `UnityFramework` 的 `.ctor`，两侧默认值完全一致（`d=1.0, h=0.1, marginMin=2.0, marginMax=30.0, refreshThreshold=5.0, loadScaleDecayK=15.0, enableResourceVisibility=true`）。
3. **关键二进制符号（iOS `1.6.3` `UnityFramework`）**：
   - `Beyond.Gameplay.Core.EntityDataType`（验证自 `GameplayEntityQuality.Apply` `0x3fc6b88..0x3fc6bc0`）：`0=Character, 1=Enemy, 2=Interactive, 3=Npc, 4=AbilityEntity`。
   - `Beyond.PlatformLayer.GetPlatformLayer()`（`0x53db354`）：共 11 处调用；**不可**全局 `SetSimulatePlatform(PC)`，否则 `FactoryPlatformPath.CurrentPlatformFolder()` 会错误拼接 `"PC"` VFS 路径导致资源加载失败。
   - `Beyond.NPC.Animation.NPCCrowdLodSettingConfig.GetHGLODConfigHash`（`0x5bb5eb4`）：`Mobile(2)` 使用 `0.02` 屏幕占比裁剪阈值，`PC(1)` 使用 `0.01`。
   - `Beyond.NPC.Lod.NPCCrowdLODSetting.GetPlatformLODOffset`（`0x571762c`）与 `RestoreSrcLODByPlatform`（`0x57176ac`）：Mobile 强制 `lod + 1` 降级。

### 3.2 后续若重启调查的优先方向（推断，待验证）
1. **修复冷启动 `sceneLOD` 覆盖**：让 `ufr_scene_lod_initialize()` 尊重已持久化的 `pc-graphics-settings.json` 中的 `sceneLOD`（而非被 `ufr-config.json` 的 `pc-high` 盖回），确保冷启动即应用 `256/256/640/128/128`。
2. **定位 NPC 实际裁剪的真正上限（为何 `100~120m` + `120m` 半径仍感觉近）**：
   - 检查 `NPCCrowdLODSetting` 之外是否还有独立的 `NPCCrowdManager` / `EntityVisibleSystem` / `NPCManager` 裁剪距离、服务端 AOI 同步半径或 `DynamicStreaming` per-cell 距离表。
   - 检查 `NPCCrowdQuality.maxNPCSpawnNum`（PC `80` vs iOS `70`）与 `EntityManager` 内 `s_loadRadius` 是否在写入后还需要触发某个 Rebuild/Refresh 回调才刷新空间网格/四叉树。
3. **定位立牌 / 场景小模型的真实归属系统**：
   - 确认立牌（以及类似路牌、小道具）究竟走静态 `HGCullingSystem`（受 `Mobile` chunk 内烘焙 `cullDistance` / `TinyLayer` 限制，而非仅 `lodScreenSizeMinSquared`）、`DynamicScene`（`SceneDecorationControllerData.loadDistance`）还是 `FacQuality`（`CullingGlobalSetting.sqrCullDis`）或 Unity 相机 `layerCullDistances`。
   - 如走 `HGCullingSystem` 原生每物体固定距离/遮挡剔除（非 `ArtTags` 屏幕占比），则需排查 `HGCullingSystem` 内部 native 距离缩放或 `TinyLayer` 资产分包差异。

---

## 4. 构建与交付校验记录

- 本地构建产物（`.dylib` 已在 `.gitignore` 中忽略，本地保留签名产物）：
  - `libUnityFPSResolutionUnlocker.dylib`：`6c484ab57c70b85faac09191822dff3d9bb88917205f7aac7cb89de64cd720f2`（`codesign --verify --strict` 通过）
  - `libUFRResolutionGuard.dylib`：`80eb0a98b13c88b5658ee4b1eec87a8102d516df5e2969bc555a5f581b13302a`（`codesign --verify --strict` 通过）
- 测试结果：`tests/pc-settings.sh`、`tests/scene-lod.sh`、`tests/run.sh`、Catalyst 宿主测试全部 `PASS`（`tests/catalyst.sh` 末尾依赖 `rg` 命令在未装 `rg` 环境退出码 127，宿主自身断言已 `PASS`）。
- 仓库总占用：`7.7G`（满足 ≤ 15 GB 约束）。
- 游戏关键 VFS `Data/Raw/VFS/07A1BB91/1ECB8B66C1CFFAFC0592888242CA7564.chk` 校验完好（`99058` 字节，`links=1`，SHA-256 `d42c9c5c2f43188c841e875b76055f1795a33602a17f33949b38047f15cf01f8`）。
