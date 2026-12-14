# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](../../LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#ความต้องการระบบและสภาพแวดล้อมการพัฒนา)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#ความต้องการระบบและสภาพแวดล้อมการพัฒนา)

[English](../../README.md) | [简体中文](./README.zh-CN.md) | [繁體中文](./README.zh-TW.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Português (Brasil)](./README.pt-BR.md) | [Français](./README.fr.md) | [Deutsch](./README.de.md) | [Русский](./README.ru.md) | [Italiano](./README.it.md) | [Bahasa Indonesia](./README.id.md) | **ไทย** | [Tiếng Việt](./README.vi.md)

> [!WARNING]
> **ไม่รับประกันว่าจะไม่ถูกแบนบัญชี:** ปลั๊กอินนี้ทำงานโดยการฉีดโค้ดเข้าสู่รันไทม์ของเกมเพื่อปรับแต่งการเรนเดอร์ การตั้งค่า และการควบคุม **ไม่มีการรับประกันใด ๆ ว่าการใช้งานจะไม่ทำให้บัญชีถูกแบนหรือลงโทษ** ผู้ใช้งานต้องยอมรับความเสี่ยงทั้งหมดด้วยตนเอง

ปลั๊กอิน Mac Catalyst ที่ยกระดับ *Arknights: Endfield* (iOS, `com.gryphline.endfield.ios`) บน PlayCover สำหรับเครื่อง Mac Apple Silicon ด้วย**กราฟิกระดับ PC, การอัปสเกล MetalFX, Ray Tracing ฮาร์ดแวร์, ระบบสั่นและทริกเกอร์ DualSense, เมนูตั้งค่า PC แบบเนทีฟ และการควบคุมเมาส์/คีย์บอร์ดเต็มรูปแบบ**

---

## สิ่งที่อัปเกรดจากเวอร์ชัน iOS เดิม

| หมวดหมู่ | iOS เดิมบน PlayCover | เมื่อติดตั้ง Endfield PlayCover PC Plugin |
|---|---|---|
| **เฟรมเรต (FPS)** | จำกัดระดับมือถือ (30 / 60 FPS) | **ปลดล็อก 120+ FPS** (ปรับได้ 1–240 FPS) + จำกัด FPS เบื้องหลังและคงการทำงานเมื่อพับหน้าจอ |
| **ความละเอียดและสเกล** | ความละเอียดมือถือและลดสเกลอัตโนมัติ | **ความละเอียด Retina แท้** (เช่น `3024×1890`) + **Supersampling 120%** พร้อมล็อกไม่ให้ลดความละเอียดอัตโนมัติ |
| **อัปสเกลและความคมชัด** | โหมดมือถือพื้นฐาน | **MetalFX Spatial** (แนะนำ) + **MetalFX Temporal** เชิงทดลอง และ **ความคมชัด HDR FidelityFX RCAS** |
| **การสร้างเฟรม (Frame Gen)** | ไม่มีบน iOS | **MetalFX Frame Generation (MetalFG)** — *เชิงทดลอง / ยังไม่เสถียรในขณะนี้* (Endfield 1.7.2) |
| **Ray Tracing** | ปิดอยู่ (`boot.config` ปิดและเกิดข้อผิดพลาด MSL 2.3) | **Hardware Metal Ray Tracing** (`metal-allow-ray-tracing=1` + อัปเกรดเชดเดอร์ MSL 2.3 → 2.4 อัตโนมัติ) |
| **โมเดล, LOD และระยะมอง** | LOD มือถือตัดรายละเอียดเร็ว | **Actor LOD0** (ตัวละคร/ศัตรูความละเอียดสูง + อัปเกรดวัสดุ), **Scene LOD**, ขยายรัศมีสตรีมมิ่งสูงสุด 512 ม., หมอกปริมาตรและฟีเจอร์ฉาก PC |
| **เงาและแสง** | ระยะเงามือถือสั้น | **เงา CSM 2048 / 4096** (ไกลสุด 240 ม.), **GTAO**, **Contact Shadows**, เทกซ์เจอร์และเชดเดอร์ Metal **หิมะบนตัวละคร**แบบ PC |
| **เทกซ์เจอร์และภูมิประเทศ** | จำกัด Mip มือถือและโหลดช้า | Mipmap เต็มระดับ (`masterTextureLimit=0`, งบหน่วยความจำ 2048+ MB, Anisotropic) + **เร่งความเร็วสตรีมมิ่ง Terrain VT** |
| **เมนูตั้งค่าในเกม** | มีเฉพาะตัวเลือกมือถือ | **เมนูกราฟิกสไตล์ PC Steam และคีย์ลัด 48 ปุ่ม** ซิงก์แบบเรียลไทม์ครบทั้ง **14 ภาษาของเกม** |
| **จอย DualSense** | รับอินพุตจอยพื้นฐาน | **ระบบสั่น Wwise USB 4 แชนเนลแบบ PC**, **ลำโพงบนจอย**, **Adaptive Triggers แบบ PC**, แถบไฟ/LED, ทัชแพด, IMU และไอคอน PS5 |
| **เมาส์ คีย์บอร์ด และ macOS** | เคอร์เซอร์แบบสัมผัสและพิกัดคลาดเคลื่อน | **เคอร์เซอร์แบบ PC**, โหมดเดสก์ท็อป Catalyst, ตัวป้องกันสเกลอินพุต, **Discord Rich Presence** และ **Launcher SwiftUI เนทีฟ** |

---

## การตั้งค่ากราฟิกที่แนะนำ

- **โหมด MetalFX:** ทั้ง **MetalFG (MetalFX Frame Generation)** และ **MetalFX Temporal** ยังอยู่ในขั้น**ทดลองและไม่เสถียร** แนะนำให้ใช้ **MetalFX `Spatial`** สำหรับการเล่นทั่วไป
- **ความคมชัดดีที่สุดบนหน้าจอ MacBook:** เมื่อใช้ **MetalFX Spatial** บนหน้าจอในตัวของ MacBook การตั้งค่า **ความละเอียด 120% + ระดับ Spatial 75%** ให้ภาพคมชัดที่สุด

---

## ความต้องการระบบและสภาพแวดล้อมการพัฒนา

- **Mac Apple Silicon** (ตระกูล M1 / M2 / M3 / M4)
- **macOS 14 ขึ้นไป** (แนะนำ macOS และ Xcode SDK รุ่นล่าสุดสำหรับ Metal 4 / MetalFX)
- **Xcode Command Line Tools** (`xcrun`, `clang++`, `codesign`) และ **Python 3**
- **PlayCover** พร้อมติดตั้ง *Arknights: Endfield* Global iOS (`com.gryphline.endfield.ios`)
- **เครื่องที่ใช้พัฒนาและทดสอบ:** โปรเจกต์นี้พัฒนาและทดสอบทั้งหมดบน **MacBook Pro M4 Pro (รุ่นสเปกเต็ม) + หน่วยความจำรวม 48 GB** หากใช้ชิปรุ่นเล็กกว่าหรือ RAM น้อยกว่า แนะนำให้ลดสเกลความละเอียด เงา CSM หรือระยะสตรีมมิ่งตามความเหมาะสม

---

## ดาวน์โหลดซอร์สโค้ดและคอมไพล์ `.dylib` (คำสั่งเทอร์มินัลพร้อมคัดลอก)

> **สำคัญ:** ปิดเกมให้สนิทก่อนติดตั้งหรือเปลี่ยนการตั้งค่าทุกครั้ง และเปิดเกมผ่าน **หน้าต่าง PlayCover** เสมอ (ห้ามใช้คำสั่ง `open` เปิด `.app` โดยตรง)

### 1. โคลนโปรเจกต์และคอมไพล์ `.dylib`

```bash
# 1. ติดตั้ง Xcode Command Line Tools (ข้ามอัตโนมัติหากมีแล้ว)
xcode-select --install 2>/dev/null || true

# 2. ดาวน์โหลดซอร์สโค้ดโปรเจกต์นี้
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. คอมไพล์ .dylib หลัก (และตัวป้องกันสเกลอินพุตเสริม)
./build.sh
./build-resolution-guard.sh

# 4. ตรวจสอบไฟล์ .dylib ที่สร้างขึ้นในโฟลเดอร์หลัก
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **หมายเหตุ:** เมื่อโคลนจาก GitHub โดยตรง (ไม่มีไฟล์แพ็กเทกซ์เจอร์เสริม 1.9 GB `UFRPCTextures.part00..07.bin`) สคริปต์ `./build.sh` จะคอมไพล์ `libUnityFPSResolutionUnlocker.dylib` รุ่นมาตรฐานขนาดเบา (~56 MB) ที่มีฟีเจอร์หลักครบถ้วนโดยอัตโนมัติ

### 2. ติดตั้งลง PlayCover

```bash
# ปิดเกม Endfield ให้สนิทก่อนติดตั้ง
./install.sh
./install-resolution-guard.sh
```

### 3. ใช้พรีเซ็ตการตั้งค่า (ทางเลือก)

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

พรีเซ็ตหลักใน [`configs/`](../../configs/): `max-quality.json` (คุณภาพสูงแนะนำ), `stable-core.json` (เสถียรภาพสูงสุด), `metal-rt-performance.json` (Metal Ray Tracing) และ `observe.json` (อ่านอย่างเดียว)

### 4. เปิดใช้งาน Hardware Metal Ray Tracing (ทางเลือก)

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# คืนค่า boot.config และการตั้งค่าเดิม:
./metal-rt.sh restore
```

### 5. สร้าง macOS Launcher เนทีฟ (ทางเลือก)

```bash
./build-launcher.sh
```

---

## ข้อจำกัดที่ทราบและข้อควรระวัง

- **MetalFG และ MetalFX Temporal:** ยังอยู่ในขั้นทดลองและไม่เสถียร แนะนำ **MetalFX Spatial** (บนหน้าจอ MacBook แนะนำ **ความละเอียด 120% + ระดับ 75%**)
- **SSR (Screen-Space Reflections)** ปิดเป็นค่าเริ่มต้น (`UFR_SSR=0`) เพราะทำให้เกมปิดตัวลงเมื่อออกจากฉากบน Mac Catalyst
- **แพ็กเทกซ์เจอร์ PC เสริม (`UFRPCTextures.part*.bin`):** ไม่ได้รวมใน Git เนื่องจากขนาดไฟล์ ([docs/artifacts.md](../artifacts.md))
- **ระบบสั่นเสียงและลำโพง DualSense:** ต้องเชื่อมต่อผ่าน USB 4 แชนเนล; Bluetooth และ DualSense Edge ยังไม่ได้รับการยืนยัน
- **การอัปเดตเกม:** อาจเขียนทับ `Data/boot.config` ให้รัน `./metal-rt.sh status` ตรวจสอบอีกครั้งหลังอัปเดต

---

## เอกสารเพิ่มเติม

- **[คู่มืออ้างอิงทางเทคนิค (ภาษาอังกฤษ)](../TECHNICAL_REFERENCE.md)** · **[บันทึกการเปลี่ยนแปลง](../../CHANGELOG.md)** · **[แนวทางการมีส่วนร่วม](../../CONTRIBUTING.md)** · **[นโยบายความปลอดภัย](../../SECURITY.md)**

---

## สัญญาอนุญาตและข้อจำกัดความรับผิดชอบ

เผยแพร่ภายใต้สัญญาอนุญาต **[GNU General Public License v3.0](../../LICENSE)**

โปรเจกต์โอเพนซอร์สอิสระที่ไม่เป็นทางการ ไม่มีส่วนเกี่ยวข้องกับ Hypergryph, Gryphline หรือ Apple **ไม่รับประกันว่าจะไม่ถูกแบนบัญชีหรือบทลงโทษใด ๆ** — ผู้ใช้งานต้องรับผิดชอบความเสี่ยงทั้งหมดด้วยตนเอง
