# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](../../LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#persyaratan--lingkungan-pengembangan)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#persyaratan--lingkungan-pengembangan)

[English](../../README.md) | [简体中文](./README.zh-CN.md) | [繁體中文](./README.zh-TW.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Português (Brasil)](./README.pt-BR.md) | [Français](./README.fr.md) | [Deutsch](./README.de.md) | [Русский](./README.ru.md) | [Italiano](./README.it.md) | **Bahasa Indonesia** | [ไทย](./README.th.md) | [Tiếng Việt](./README.vi.md)

> [!WARNING]
> **Tidak Ada Jaminan Bebas Ban:** Plugin ini menyuntikkan kode ke runtime game dan mengubah perilaku rendering, pengaturan, serta input. **Tidak ada jaminan bahwa penggunaan plugin ini tidak akan menyebabkan ban atau sanksi akun.** Risiko ditanggung sepenuhnya oleh pengguna.

Plugin Mac Catalyst yang menghadirkan **grafis kelas PC, upscaling MetalFX, ray tracing perangkat keras, haptik & pemicu adaptif DualSense, menu pengaturan PC bawaan, dan kontrol desktop** ke *Arknights: Endfield* (iOS, `com.gryphline.endfield.ios`) yang dijalankan melalui PlayCover di Mac Apple Silicon.

---

## Peningkatan Dibanding Versi iOS Standar

| Aspek | iOS Standar di PlayCover | Dengan Endfield PlayCover PC Plugin |
|---|---|---|
| **Frame Rate (FPS)** | Batas mobile (30 / 60 FPS) | **120+ FPS terbuka** (1–240 FPS) + batas FPS latar belakang & tetap aktif saat tidak fokus |
| **Resolusi & Skala** | Skala internal mobile & penurunan dinamis | **Resolusi Retina asli** (mis. `3024×1890`) + **supersampling 120%**, mencegah penurunan resolusi dinamis |
| **Upscaling & Ketajaman** | Jalur mobile dasar | **MetalFX Spatial** (disarankan) + **MetalFX Temporal** eksperimental & **penajaman HDR FidelityFX RCAS** |
| **Frame Generation** | Tidak tersedia di iOS | **MetalFX Frame Generation (MetalFG)** — *eksperimental / saat ini belum stabil* (Endfield 1.7.2) |
| **Ray Tracing** | Nonaktif (`boot.config` mati & galat MSL 2.3) | **Metal Ray Tracing perangkat keras** (`metal-allow-ray-tracing=1` + peningkatan otomatis MSL 2.3 → 2.4) |
| **Model, LOD & Jarak Pandang** | LOD mobile agresif & objek jauh menghilang | **Actor LOD0** (karakter/musuh + peningkatan material), **Scene LOD**, radius streaming hingga 512 m, kabut volumetrik & fitur adegan PC |
| **Bayangan & Pencahayaan** | Jarak bayangan mobile pendek | **Bayangan CSM 2048 / 4096** (hingga 240 m), **GTAO**, **Contact Shadows**, tekstur & shader Metal **salju karakter** PC |
| **Tekstur & Medan** | Batas mip mobile & streaming lambat | Mipmap penuh (`masterTextureLimit=0`, anggaran 2048+ MB, penyaringan anisotropik) + **akselerasi streaming Terrain VT** |
| **Menu Pengaturan Game** | Hanya opsi mobile | **Menu grafis gaya PC Steam & 48 pintasan tombol** disuntikkan langsung, sinkron dengan semua **14 bahasa resmi game** |
| **Kontroler DualSense** | Input gamepad dasar | **Haptik USB 4-kanal Wwise PC**, **speaker kontroler**, **pemicu adaptif PC**, lightbar/LED, touchpad, IMU & ikon PS5 |
| **Mouse, Keyboard & macOS** | Kursor sentuh & pergeseran skala input | **Kursor PC khusus**, mode desktop Catalyst, penjaga skala input, **Discord Rich Presence**, & **Launcher SwiftUI asli** |

---

## Pengaturan Grafis yang Disarankan

- **Mode MetalFX:** Baik **MetalFG (MetalFX Frame Generation)** maupun **MetalFX Temporal** saat ini bersifat **eksperimental dan belum stabil**. Untuk penggunaan harian, disarankan menggunakan **MetalFX `Spatial`**.
- **Ketajaman Terbaik di Layar MacBook:** Saat menggunakan **MetalFX Spatial** pada layar bawaan MacBook, kombinasi **resolusi 120% + tingkat Spatial 75%** menghasilkan kejernihan terbaik.

---

## Persyaratan & Lingkungan Pengembangan

- **Mac Apple Silicon** (seri M1 / M2 / M3 / M4)
- **macOS 14+** (disarankan macOS dan Xcode SDK terbaru untuk Metal 4 / MetalFX)
- **Xcode Command Line Tools** (`xcrun`, `clang++`, `codesign`) dan **Python 3**
- **PlayCover** dengan *Arknights: Endfield* Global iOS (`com.gryphline.endfield.ios`) terpasang
- **Perangkat Pengembangan & Pengujian:** Seluruh proyek ini dibuat dan diuji pada **MacBook Pro M4 Pro (versi penuh) + memori terpadu 48 GB**. Pada perangkat dengan chip lebih rendah atau RAM lebih kecil, sesuaikan skala resolusi, bayangan CSM, atau radius streaming.

---

## Kompilasi `.dylib` dari Sumber & Pemasangan (Perintah Siap Salin)

> **Penting:** Selalu tutup game sepenuhnya sebelum memasang atau mengubah konfigurasi, dan selalu jalankan game dari **antarmuka PlayCover** (jangan gunakan perintah `open` langsung ke bundel `.app`).

### 1. Unduh Repositori & Kompilasi `.dylib`

```bash
# 1. Pasang Xcode Command Line Tools (dilewati jika sudah ada)
xcode-select --install 2>/dev/null || true

# 2. Klon repositori ini
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. Kompilasi .dylib utama (dan penjaga skala input opsional)
./build.sh
./build-resolution-guard.sh

# 4. Periksa file .dylib hasil kompilasi di direktori utama
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **Catatan:** Pada hasil klon GitHub bersih (tanpa paket tekstur lokal opsional 1,9 GB `UFRPCTextures.part00..07.bin`), `./build.sh` otomatis membangun `libUnityFPSResolutionUnlocker.dylib` standar ringan (~56 MB) dengan semua fitur utama aktif.

### 2. Pasang ke PlayCover

```bash
# Tutup Endfield sepenuhnya sebelum memasang
./install.sh
./install-resolution-guard.sh
```

### 3. Terapkan Preset Konfigurasi (Opsional)

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

Preset utama di [`configs/`](../../configs/): `max-quality.json` (kualitas tinggi disarankan), `stable-core.json` (stabilitas tertinggi), `metal-rt-performance.json` (Ray Tracing perangkat keras), dan `observe.json` (hanya-baca).

### 4. Aktifkan Metal Ray Tracing Perangkat Keras (Opsional)

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# Kembalikan boot.config dan pengaturan sebelumnya:
./metal-rt.sh restore
```

### 5. Bangun Launcher macOS Asli (Opsional)

```bash
./build-launcher.sh
```

---

## Batasan yang Diketahui & Keamanan

- **MetalFG & MetalFX Temporal:** Saat ini eksperimental dan belum stabil; gunakan **MetalFX Spatial** (di layar MacBook disarankan **resolusi 120% + tingkat 75%**).
- **SSR (Screen-Space Reflections)** nonaktif bawaan (`UFR_SSR=0`): mengaktifkannya di Mac Catalyst memicu crash saat keluar adegan.
- **Paket Tekstur PC Opsional (`UFRPCTextures.part*.bin`):** Tidak disertakan di Git karena ukuran berkas ([docs/artifacts.md](../artifacts.md)).
- **Audio Haptik & Speaker DualSense:** Membutuhkan USB 4-kanal; Bluetooth dan DualSense Edge belum terverifikasi.
- **Pembaruan Game:** Dapat menimpa `Data/boot.config`; jalankan `./metal-rt.sh status` setelah pembaruan.

---

## Dokumentasi

- **[Referensi Teknis (Bahasa Inggris)](../TECHNICAL_REFERENCE.md)** · **[Catatan Perubahan](../../CHANGELOG.md)** · **[Panduan Kontribusi](../../CONTRIBUTING.md)** · **[Kebijakan Keamanan](../../SECURITY.md)**

---

## Lisensi & Penafian

Dilisensikan di bawah **[GNU General Public License v3.0](../../LICENSE)**.

Proyek sumber terbuka tidak resmi dan independen, tidak berafiliasi dengan Hypergryph, Gryphline, atau Apple. **Tidak ada jaminan terhadap ban atau sanksi akun** — gunakan sepenuhnya atas tanggung jawab Anda sendiri.
