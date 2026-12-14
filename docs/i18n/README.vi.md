# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](../../LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#yêu-cầu-hệ-thống--môi-trường-phát-triển)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#yêu-cầu-hệ-thống--môi-trường-phát-triển)

[English](../../README.md) | [简体中文](./README.zh-CN.md) | [繁體中文](./README.zh-TW.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Português (Brasil)](./README.pt-BR.md) | [Français](./README.fr.md) | [Deutsch](./README.de.md) | [Русский](./README.ru.md) | [Italiano](./README.it.md) | [Bahasa Indonesia](./README.id.md) | [ไทย](./README.th.md) | **Tiếng Việt**

> [!WARNING]
> **Không đảm bảo tránh bị khóa tài khoản (ban):** Plugin này chèn mã vào tiến trình game khi chạy và thay đổi hành vi kết xuất, cài đặt và đầu vào. **Không có bất kỳ đảm bảo nào rằng việc sử dụng sẽ không dẫn đến khóa tài khoản hoặc hình phạt.** Người dùng tự chịu hoàn toàn mọi rủi ro.

Plugin Mac Catalyst mang **đồ họa chuẩn PC, nâng cấp độ phân giải MetalFX, dò tia phần cứng (Ray Tracing), rung xúc giác & cò thích ứng DualSense, menu cài đặt PC gốc và trải nghiệm chuột/bàn phím desktop** lên *Arknights: Endfield* (iOS, `com.gryphline.endfield.ios`) chạy qua PlayCover trên Mac Apple Silicon.

---

## Những nâng cấp so với bản iOS mặc định

| Hạng mục | Bản iOS gốc trên PlayCover | Với Endfield PlayCover PC Plugin |
|---|---|---|
| **Tốc độ khung hình (FPS)** | Giới hạn di động (30 / 60 FPS) | **Mở khóa 120+ FPS** (tùy chỉnh 1–240 FPS) + giới hạn FPS chạy nền & duy trì hoạt động khi ẩn cửa sổ |
| **Độ phân giải & tỷ lệ** | Tỷ lệ nội bộ di động & tự hạ độ phân giải | **Độ phân giải Retina gốc** (vd. `3024×1890`) + **siêu lấy mẫu 120%**, khóa chống giảm độ phân giải động |
| **Upscaling & làm nét** | Chế độ di động cơ bản | **MetalFX Spatial** (khuyến nghị) + **MetalFX Temporal** thử nghiệm & **làm nét HDR FidelityFX RCAS** |
| **Tạo khung hình (Frame Gen)** | Không có trên iOS | **MetalFX Frame Generation (MetalFG)** — *thử nghiệm / hiện chưa ổn định* (Endfield 1.7.2) |
| **Ray Tracing** | Tắt (`boot.config` tắt & lỗi shader MSL 2.3) | **Hardware Metal Ray Tracing** (`metal-allow-ray-tracing=1` + tự nâng cấp shader MSL 2.3 → 2.4) |
| **Mô hình, LOD & tầm nhìn** | LOD di động hạ chi tiết sớm | **Actor LOD0** (nhân vật/kẻ địch chi tiết cao + nâng cấp vật liệu), **Scene LOD**, bán kính tải cảnh tới 512 m, sương mù thể tích & hiệu ứng cảnh PC |
| **Bóng đổ & ánh sáng** | Tầm bóng đổ di động ngắn | **Bóng CSM 2048 / 4096** (tới 240 m), **GTAO**, **Bóng tiếp xúc**, texture & shader Metal **tuyết bám nhân vật** chuẩn PC |
| **Texture & địa hình** | Giới hạn mip di động & tải chậm | Đầy đủ mipmap (`masterTextureLimit=0`, ngân sách 2048+ MB, lọc bất đẳng hướng) + **tăng tốc tải Terrain VT** |
| **Menu cài đặt trong game** | Chỉ có tùy chọn di động | **Menu đồ họa kiểu PC Steam & 48 phím tắt** tích hợp gốc, đồng bộ trực tiếp toàn bộ **14 ngôn ngữ của game** |
| **Tay cầm DualSense** | Điều khiển cơ bản | **Rung xúc giác USB 4 kênh Wwise chuẩn PC**, **loa tay cầm**, **cò thích ứng PC**, dải đèn/LED, touchpad, IMU & biểu tượng PS5 |
| **Chuột, bàn phím & macOS** | Con trỏ cảm ứng & lệch tỷ lệ | **Con trỏ PC tùy chỉnh**, chế độ desktop Catalyst, bảo vệ tỷ lệ đầu vào, **Discord Rich Presence** & **Launcher SwiftUI gốc** |

---

## Cài đặt đồ họa khuyến nghị

- **Chế độ MetalFX:** Cả **MetalFG (MetalFX Frame Generation)** và **MetalFX Temporal** hiện đều đang ở giai đoạn **thử nghiệm và chưa ổn định**. Khuyến nghị dùng **MetalFX `Spatial`** khi chơi hằng ngày.
- **Độ sắc nét tốt nhất trên màn hình MacBook:** Khi dùng **MetalFX Spatial** trên màn hình tích hợp của MacBook, thiết lập **độ phân giải 120% + mức Spatial 75%** cho độ rõ nét tốt nhất.

---

## Yêu cầu hệ thống & môi trường phát triển

- **Mac Apple Silicon** (dòng M1 / M2 / M3 / M4)
- **macOS 14 trở lên** (khuyến nghị macOS và Xcode SDK mới nhất cho Metal 4 / MetalFX)
- **Xcode Command Line Tools** (`xcrun`, `clang++`, `codesign`) và **Python 3**
- **PlayCover** đã cài *Arknights: Endfield* Global iOS (`com.gryphline.endfield.ios`)
- **Máy phát triển & kiểm thử:** Toàn bộ dự án được phát triển và kiểm chứng trên **MacBook Pro M4 Pro (bản full-spec) + 48 GB bộ nhớ hợp nhất**. Với các máy cấu hình thấp hơn hoặc ít RAM hơn, hãy cân nhắc giảm tỷ lệ độ phân giải, bóng CSM hoặc bán kính tải cảnh.

---

## Tải mã nguồn, biên dịch `.dylib` & cài đặt (lệnh sao chép nhanh)

> **Lưu ý quan trọng:** Luôn thoát hoàn toàn trò chơi trước khi cài đặt hoặc thay đổi cấu hình, và luôn mở game từ **giao diện PlayCover** (không dùng lệnh `open` trực tiếp lên gói `.app`).

### 1. Tải kho mã nguồn & biên dịch `.dylib`

```bash
# 1. Cài Xcode Command Line Tools (tự bỏ qua nếu đã cài)
xcode-select --install 2>/dev/null || true

# 2. Tải kho mã nguồn gốc
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. Biên dịch .dylib chính (và plugin bảo vệ tỷ lệ đầu vào tùy chọn)
./build.sh
./build-resolution-guard.sh

# 4. Kiểm tra các tệp .dylib đã tạo ngay tại thư mục gốc
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **Lưu ý:** Khi clone mới từ GitHub (không có gói texture PC cục bộ tùy chọn 1,9 GB `UFRPCTextures.part00..07.bin`), `./build.sh` tự động biên dịch bản chuẩn gọn nhẹ (~56 MB) của `libUnityFPSResolutionUnlocker.dylib` với đầy đủ tính năng cốt lõi.

### 2. Cài đặt vào PlayCover

```bash
# Thoát hoàn toàn Endfield trước khi cài đặt
./install.sh
./install-resolution-guard.sh
```

### 3. Áp dụng cấu hình mẫu (tùy chọn)

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

Các cấu hình phổ biến trong [`configs/`](../../configs/): `max-quality.json` (chất lượng cao khuyến nghị), `stable-core.json` (ổn định tối đa), `metal-rt-performance.json` (Ray Tracing phần cứng) và `observe.json` (chỉ đọc).

### 4. Bật Hardware Metal Ray Tracing (tùy chọn)

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# Khôi phục boot.config và thiết lập RT ban đầu:
./metal-rt.sh restore
```

### 5. Biên dịch Launcher macOS gốc (tùy chọn)

```bash
./build-launcher.sh
```

---

## Giới hạn đã biết & lưu ý an toàn

- **MetalFG & MetalFX Temporal:** Hiện đang thử nghiệm và chưa ổn định; khuyến nghị dùng **MetalFX Spatial** (trên màn hình MacBook khuyến nghị **độ phân giải 120% + mức 75%**).
- **SSR (Phản chiếu không gian màn hình)** mặc định tắt (`UFR_SSR=0`): bật trên Mac Catalyst gây thoát đột ngột khi rời cảnh.
- **Gói texture PC tùy chọn (`UFRPCTextures.part*.bin`):** Không đưa lên Git do giới hạn dung lượng ([docs/artifacts.md](../artifacts.md)).
- **Âm thanh rung xúc giác & loa DualSense:** Cần kết nối USB 4 kênh; Bluetooth và DualSense Edge chưa được xác minh.
- **Cập nhật game:** Có thể ghi đè `Data/boot.config`; hãy chạy lại `./metal-rt.sh status` sau khi cập nhật.

---

## Tài liệu

- **[Tài liệu kỹ thuật (Tiếng Anh)](../TECHNICAL_REFERENCE.md)** · **[Nhật ký thay đổi](../../CHANGELOG.md)** · **[Hướng dẫn đóng góp](../../CONTRIBUTING.md)** · **[Chính sách bảo mật](../../SECURITY.md)**

---

## Giấy phép & miễn trừ trách nhiệm

Phát hành theo giấy phép **[GNU General Public License v3.0](../../LICENSE)**.

Dự án mã nguồn mở độc lập, không chính thức và không liên kết với Hypergryph, Gryphline hay Apple. **Không có bất kỳ đảm bảo nào tránh bị khóa tài khoản (ban) hoặc hình phạt** — người dùng tự chịu hoàn toàn trách nhiệm khi sử dụng.
