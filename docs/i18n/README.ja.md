# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](../../LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#動作環境開発環境)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#動作環境開発環境)

[English](../../README.md) | [简体中文](./README.zh-CN.md) | [繁體中文](./README.zh-TW.md) | **日本語** | [한국어](./README.ko.md) | [Español](./README.es.md) | [Português (Brasil)](./README.pt-BR.md) | [Français](./README.fr.md) | [Deutsch](./README.de.md) | [Русский](./README.ru.md) | [Italiano](./README.it.md) | [Bahasa Indonesia](./README.id.md) | [ไทย](./README.th.md) | [Tiếng Việt](./README.vi.md)

> [!WARNING]
> **アカウント停止（BAN）されない保証はありません：** 本プラグインはゲーム実行時に注入し、描画・設定・入力挙動を変更します。**本プラグインの使用によってアカウント停止やペナルティを受けない保証は一切ありません。** すべて自己責任でご利用ください。

Apple Silicon Mac 上の PlayCover で動作する『アークナイツ：エンドフィールド』iOS グローバル版（`com.gryphline.endfield.ios`）に、**PC クラスのグラフィックス、MetalFX 超解像、ハードウェアレイトレーシング、DualSense ハプティクス／アダプティブトリガー、ネイティブ PC 設定 UI、デスクトップ操作**をもたらす Mac Catalyst 向け拡張プラグインです。

---

## 標準 iOS 版からの主な強化点

| 項目 | PlayCover 標準 iOS 版 | 本プラグイン導入後 |
|---|---|---|
| **フレームレート** | モバイル上限（30 / 60 FPS） | **120+ FPS 解放**（1〜240 FPS 設定可能）＋バックグラウンド動作維持・非アクティブ時フレーム制限 |
| **解像度・スケーリング** | モバイル内部解像度・動的解像度低下 | **ネイティブ Retina 解像度**（例：`3024×1890`）＋ **120% スーパーサンプリング**、動的低下を抑制 |
| **超解像・シャープニング** | 基本モバイルパス | **MetalFX Spatial**（推奨）＋実験的 **MetalFX Temporal**・**FidelityFX RCAS HDR シャープニング** |
| **フレーム生成** | iOS 版では非対応 | **MetalFX フレーム生成（MetalFG）** — *実験的・現在不安定*（Endfield 1.7.2） |
| **レイトレーシング** | 無効（`boot.config` オフ・MSL 2.3 エラー） | **ハードウェア Metal レイトレーシング**（`metal-allow-ray-tracing=1`＋RT シェーダーを自動で MSL 2.4 へ昇格） |
| **モデル・LOD・描画距離** | 強めのモバイル LOD・遠景の消失 | **Actor LOD0**（キャラクター・敵の高精細モデル＋マテリアル／眉強化）、**Scene LOD**、ストリーミング半径拡張（最大 512m）、PC ボリューメトリックフォグ・シーン機能 |
| **影・ライティング** | 短いモバイル影距離 | **CSM 2048 / 4096 影解像度**（最大 240m）、**GTAO**、**コンタクトシャドウ**、PC **キャラクター積雪**テクスチャ＆Metal シェーダー |
| **テクスチャ・地形** | モバイル Mip 制限・遅いストリーミング | フル Mipmap（`masterTextureLimit=0`、2048+ MB 予算、異方性フィルタリング）＋ **Terrain VT ストリーミング高速化** |
| **ゲーム内設定メニュー** | モバイル向け項目のみ | **Steam PC 風グラフィック設定＆48 キーバインド UI**をネイティブ注入、ゲーム内 **14 言語**すべてにリアルタイム同期 |
| **DualSense コントローラー** | 基本入力・簡易振動のみ | **PC Wwise 4ch USB ハプティクス**、**内蔵スピーカー**、**PC アダプティブトリガー**、ライトバー／LED、タッチパッド、IMU、PS5 アイコン |
| **キーボード・マウス・macOS** | タッチ前提のカーソル・座標ズレ | **PC カスタムカーソル**、Catalyst デスクトップモード、入力スケールガード、**Discord Rich Presence**、**ネイティブ SwiftUI ランチャー** |

---

## 推奨グラフィック設定

- **MetalFX モード**：**MetalFG（MetalFX フレーム生成）** と **MetalFX Temporal** は現在**実験的であり不安定**です。通常プレイでは **MetalFX `Spatial`** を推奨します。
- **MacBook 内蔵ディスプレイでの最高鮮明度**：MacBook の画面で **MetalFX Spatial** を使用する場合、**120% 解像度 ＋ 75% Spatial プリセット** の組み合わせが最も鮮明です。

---

## 動作環境・開発環境

- **Apple Silicon Mac**（M1 / M2 / M3 / M4 シリーズ）
- **macOS 14 以降**（Metal 4 / MetalFX 機能には最新 macOS と Xcode SDK を推奨）
- **Xcode Command Line Tools**（`xcrun`、`clang++`、`codesign`）および **Python 3**
- **PlayCover** と『アークナイツ：エンドフィールド』iOS グローバル版（`com.gryphline.endfield.ios`）
- **開発・検証マシン**：本プロジェクトはすべて **MacBook Pro M4 Pro（フルスペック版）＋ 48 GB ユニファイドメモリ** 環境で開発・実機検証されています。より小容量メモリや下位構成の Mac では、解像度倍率や影・ストリーミング設定を適宜下げてください。

---

## ソースからの `.dylib` ビルドとインストール（コピペ用コマンド）

> **注意**：インストールや設定変更の前にはゲームを**完全に終了**してください。起動時は必ず **PlayCover の UI から**起動し、`open` コマンドで `.app` を直接起動しないでください。

### 1. リポジトリの取得と `.dylib` のコンパイル

```bash
# 1. Xcode Command Line Tools の導入（導入済みなら自動スキップ）
xcode-select --install 2>/dev/null || true

# 2. ソースコードを取得
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. メインプラグイン .dylib（および任意の入力スケールガード .dylib）をビルド
./build.sh
./build-resolution-guard.sh

# 4. ルート直下に出力された .dylib を確認
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **補足**：GitHub からクローンした直後（1.9 GB の任意ローカルテクスチャ `UFRPCTextures.part00..07.bin` なし）でも、`./build.sh` は自動的に全コア機能を備えた約 55 MB の標準 `libUnityFPSResolutionUnlocker.dylib` をビルドします。8 分割ファイルが揃っている場合は自動で同梱されます。

### 2. PlayCover へインストール

```bash
# ゲームを完全終了した状態で実行
./install.sh
./install-resolution-guard.sh
```

`install.sh` はマニフェストと署名を検証し、旧プラグインを `.ufr-backups/` にバックアップした上で `UserPlugins` にアトミック配置します（既存の `libUnityDesktopMode.dylib` は保持されます）。

### 3. プリセット設定の適用（任意）

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

[`configs/`](../../configs/) の主なプリセット：`max-quality.json`（推奨高画質）、`stable-core.json`（安定重視）、`metal-rt-performance.json`（ハードウェア RT）、`observe.json`（読み取り専用診断）。

### 4. ハードウェア Metal レイトレーシングの有効化（任意）

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# インストール前の boot.config と RT 設定に戻す場合：
./metal-rt.sh restore
```

### 5. ネイティブ macOS ランチャーのビルド（任意）

```bash
./build-launcher.sh
```

---

## 既知の制限と注意事項

- **MetalFG・MetalFX Temporal**：現在実験的かつ不安定です。常用は **MetalFX Spatial**（MacBook 画面では **120% 解像度 ＋ 75% ティア**推奨）をご利用ください。
- **SSR（スクリーンスペース反射）は既定で無効（`UFR_SSR=0`）**：Mac Catalyst 環境ではシーン離脱時に遅延クラッシュが発生します。
- **任意の PC テクスチャパック（`UFRPCTextures.part*.bin`）**：サイズ制限のため Git には含まれていません（[docs/artifacts.md](../artifacts.md) 参照）。
- **DualSense オーディオハプティクス／スピーカー**：USB 4 チャンネル接続が必要です。Bluetooth オーディオハプティクスおよび DualSense Edge は未検証です。
- **ゲームアップデート**：クライアント更新で `Data/boot.config` が上書きされる場合があります。更新後は `./metal-rt.sh status` で再確認してください。

---

## ドキュメント

- **[テクニカルリファレンス（英語）](../TECHNICAL_REFERENCE.md)** · **[変更履歴](../../CHANGELOG.md)** · **[コントリビューションガイド](../../CONTRIBUTING.md)** · **[セキュリティポリシー](../../SECURITY.md)**

---

## ライセンスと免責事項

本プロジェクトは **[GNU General Public License v3.0](../../LICENSE)** の下で公開されています。

本プロジェクトは非公式の独立したオープンソースプロジェクトであり、Hypergryph、Gryphline、Apple とは一切関係ありません。**アカウント停止（BAN）やペナルティを受けない保証は一切なく**、ランタイム改変に伴うすべてのリスクは利用者ご自身の責任となります。
