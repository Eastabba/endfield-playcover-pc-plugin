# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](../../LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#系統需求與開發環境)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#系統需求與開發環境)

[English](../../README.md) | [简体中文](./README.zh-CN.md) | **繁體中文** | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Português (Brasil)](./README.pt-BR.md) | [Français](./README.fr.md) | [Deutsch](./README.de.md) | [Русский](./README.ru.md) | [Italiano](./README.it.md) | [Bahasa Indonesia](./README.id.md) | [ไทย](./README.th.md) | [Tiếng Việt](./README.vi.md)

> [!WARNING]
> **不保證不會封號：** 本外掛透過執行期注入並修改遊戲渲染、設定與輸入行為運作，**不保證不會觸發反作弊、封鎖帳號或任何形式的懲處**。請自行評估風險並承擔一切後果。

專為 Apple Silicon Mac + PlayCover 執行《明日方舟：終末地》iOS 國際服（`com.gryphline.endfield.ios`）打造的 Mac Catalyst 強化外掛，將 **PC 級畫質、MetalFX 超解析度、硬體光線追蹤、DualSense 觸覺回饋／自適應扳機、原生 PC 設定選單與桌面鍵鼠體驗** 帶入 iOS 用戶端。

---

## 相較原版 iOS 的核心提升

直接以 PlayCover 執行原版 iOS 用戶端時，解析度、模型細節、視距陰影、幀率與控制器／鍵鼠體驗均受限於行動裝置規格。本外掛解鎖了高階渲染路徑並移植多項 PC 專屬能力：

| 項目 | PlayCover 原版 iOS | 安裝本外掛後 |
|---|---|---|
| **幀率與背景控制** | 行動端上限（30 / 60 FPS） | **解鎖 120+ FPS**（1–240 FPS 可調）+ 背景持續運作與失焦自動限幀 |
| **解析度與渲染精度** | 行動端解析度限制與動態降解析度 | **原生 Retina 高解析度輸出**（如 `3024×1890`）+ **120% 超取樣**，鎖定關閉動態降解析度 |
| **超解析度與銳化** | 基礎行動端路徑 | **MetalFX Spatial**（目前推薦）+ 實驗性 **MetalFX Temporal** 與 **FidelityFX RCAS HDR 銳化** |
| **畫格生成** | iOS 端未提供 | **MetalFX 畫格生成（MetalFG）** — *實驗性，目前不穩定*（終末地 1.7.2） |
| **光線追蹤** | 預設停用且存在 MSL 2.3 著色器錯誤 | **Apple Silicon 硬體 Metal 光追**（自動啟用 `metal-allow-ray-tracing=1` 並將 RT 著色器升級至 MSL 2.4） |
| **模型、LOD 與視距** | 激進的行動端降模與遠景消失 | **角色／敵人 Actor LOD0**（含材質／眉部升級）、**PC Scene LOD**、遠景串流半徑擴展（最高 512 公尺）、體積霧與 PC 場景特性 |
| **陰影與光照** | 行動端短距離陰影 | **CSM 2048 / 4096 高解析度級聯陰影**（最遠 240 公尺）、**GTAO**、**接觸陰影**、PC **角色積雪**材質與 Metal 著色器 |
| **貼圖與地形串流** | 行動端 Mip 限制與較慢串流 | 完整 Mipmap（`masterTextureLimit=0`、2048+ MB 預算、非等向性過濾）+ **地形虛擬紋理（VT）串流加速** |
| **遊戲內設定選單** | 僅行動端選項 | 原生注入 **Steam PC 風格畫質選單與 48 項鍵位綁定**，即時同步遊戲內全部 **14 種語言** |
| **DualSense 控制器** | 僅基礎按鍵與簡易震動 | **PC Wwise 4 聲道 USB 觸覺回饋**、**控制器喇叭**、**PC 自適應扳機**、光條／指示燈、觸控板、IMU 與 PS5 圖示 |
| **鍵鼠與 macOS 整合** | 觸控游標偏移與桌面生態不足 | **PC 自訂游標**、Catalyst 桌面鍵鼠橋接、輸入縮放守衛、**Discord 動態顯示** 與 **原生 SwiftUI 啟動器** |

---

## 推薦畫質設定

- **MetalFX 模式**：**MetalFG（MetalFX 畫格生成）** 與 **MetalFX Temporal** 目前仍屬**實驗性功能且不穩定**；日常遊玩**推薦使用 MetalFX `Spatial`**。
- **MacBook 螢幕最佳清晰度**：於 MacBook 內建螢幕使用 **MetalFX Spatial** 時，建議搭配 **120% 解析度 + 75% Spatial 檔位**，清晰度表現最佳。

---

## 系統需求與開發環境

- **Apple Silicon Mac**（M1 / M2 / M3 / M4 系列）
- **macOS 14+**（建議使用最新 macOS 與 Xcode SDK 以獲得完整 Metal 4 / MetalFX 支援）
- **Xcode Command Line Tools**（`xcrun`、`clang++`、`codesign`）與 **Python 3**
- **PlayCover** 且已安裝《明日方舟：終末地》iOS 國際服（`com.gryphline.endfield.ios`）
- **專案開發與實測環境**：本專案全程於 **MacBook Pro M4 Pro（滿血版）+ 48 GB 統一記憶體** 環境下開發與驗證；其他晶片或較小記憶體機型建議視情況調降解析度、陰影或串流半徑。

---

## 下載原始碼並編譯 `.dylib`（可複製終端指令）

> **重要提醒**：安裝或更改設定前請**完全結束遊戲**；每次啟動請一律從 **PlayCover 介面** 啟動，切勿使用 `open` 直接開啟 `.app`。

### 1. 下載原專案並編譯出 `.dylib`

```bash
# 1. 安裝 Xcode 命令列工具（若已安裝可自動略過）
xcode-select --install 2>/dev/null || true

# 2. 下載原專案原始碼
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. 編譯主外掛 .dylib（與選用的輸入縮放守衛 .dylib）
./build.sh
./build-resolution-guard.sh

# 4. 確認專案根目錄輸出的 .dylib 檔案
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **說明**：直接從 GitHub 下載原始碼（不含本機 1.9 GB 選用貼圖包 `UFRPCTextures.part00..07.bin`）時，`./build.sh` 會自動編譯出約 55 MB 的標準輕量版 `libUnityFPSResolutionUnlocker.dylib`（完整包含核心功能）。若本機備齊全部 8 個貼圖分片，則會自動打包完整版。

### 2. 安裝至 PlayCover

```bash
# 請先完全結束遊戲再安裝
./install.sh
./install-resolution-guard.sh
```

`install.sh` 會驗證建置清單與程式碼簽章，自動將舊版外掛備份至 `.ufr-backups/`，並原子安裝 `libUnityFPSResolutionUnlocker.dylib` 至 PlayCover 的 `UserPlugins` 目錄（會自動保留既有的舊版 `libUnityDesktopMode.dylib`）。

### 3. 套用設定預設檔（選用）

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

[`configs/`](../../configs/) 常用預設檔：
- `configs/max-quality.json` — 推薦日常高畫質設定（120 FPS、原生解析度、Actor LOD0、Scene LOD、遠景串流、CSM 陰影、GTAO、接觸陰影、DualSense，預設停用不穩定實驗項）。
- `configs/stable-core.json` — 保守高穩定基線。
- `configs/metal-rt-performance.json` — 硬體 Metal 光追效能預設。
- `configs/observe.json` — 唯讀診斷基線（不修改遊戲畫質與幀率設定）。

### 4. 啟用硬體 Metal 光線追蹤（選用）

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# 還原安裝前的 boot.config 與光追設定：
./metal-rt.sh restore
```

### 5. 建置原生 macOS 啟動器（選用）

```bash
./build-launcher.sh
```

產生本機簽章的 `UFR Launcher.app`，無須手動編輯 JSON 即可調整前景／背景幀率、MetalFX 與畫格生成設定並檢視即時狀態。

---

## 已知限制與安全注意事項

- **MetalFG 與 MetalFX Temporal**：目前仍屬實驗性且不穩定；日常建議使用 **MetalFX Spatial**（MacBook 螢幕推薦 **120% 解析度 + 75% 檔位**）。
- **SSR（螢幕空間反射）預設停用（`UFR_SSR=0`）**：於 Mac Catalyst 開啟會在切換或離開場景時導致延遲閃退。
- **選用 PC 貼圖包（`UFRPCTextures.part*.bin`）**：因單檔超出 GitHub 大小限制未納入 Git，本機建置與雜湊驗證請參閱 [docs/artifacts.md](../artifacts.md)。
- **DualSense 音訊觸覺與控制器喇叭**：需使用 USB 4 聲道連線；藍牙音訊觸覺與 DualSense Edge 尚未完成實機驗證。
- **遊戲更新**：客戶端更新可能會覆寫 `Data/boot.config`，更新後請重新執行 `./metal-rt.sh status` 確認。

---

## 相關文件

- **[技術參考手冊（英文）](../TECHNICAL_REFERENCE.md)** — 完整環境變數表、MetalFX／光追診斷、DualSense Wwise 架構、貼圖 Mip 控制、GPU 擷取與測試指令。
- **[更新日誌](../../CHANGELOG.md)**
- **[貢獻指南](../../CONTRIBUTING.md)**
- **[安全政策](../../SECURITY.md)**

---

## 授權條款與免責聲明

本專案採用 **[GNU General Public License v3.0](../../LICENSE)** 授權開源。

本專案為非官方獨立開源專案，與鷹角網路（Hypergryph）、Gryphline 或 Apple 無任何關聯。**本外掛不保證不會封鎖帳號或受到任何懲處**，修改遊戲執行期具固有風險，請自行評估並承擔使用責任。
