# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](../../LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#요구-사항-및-개발-환경)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#요구-사항-및-개발-환경)

[English](../../README.md) | [简体中文](./README.zh-CN.md) | [繁體中文](./README.zh-TW.md) | [日本語](./README.ja.md) | **한국어** | [Español](./README.es.md) | [Português (Brasil)](./README.pt-BR.md) | [Français](./README.fr.md) | [Deutsch](./README.de.md) | [Русский](./README.ru.md) | [Italiano](./README.it.md) | [Bahasa Indonesia](./README.id.md) | [ไทย](./README.th.md) | [Tiếng Việt](./README.vi.md)

> [!WARNING]
> **계정 정지(밴) 방지 보장 없음:** 이 플러그인은 게임 런타임에 주입되어 렌더링, 설정 및 입력 동작을 수정합니다. **사용 시 계정 정지나 제재가 발생하지 않는다는 보장은 전혀 없으며**, 모든 위험과 책임은 사용자 본인에게 있습니다.

Apple Silicon Mac의 PlayCover 환경에서 실행되는 《명일방주: 엔드필드》 iOS 글로벌 버전(`com.gryphline.endfield.ios`)에 **PC급 그래픽, MetalFX 업스케일링, 하드웨어 레이 트레이싱, DualSense 햅틱/적응형 트리거, 네이티브 PC 설정 UI, 데스크톱 키보드·마우스 경험**을 제공하는 Mac Catalyst 확장 플러그인입니다.

---

## 기본 iOS 버전 대비 주요 개선 사항

| 항목 | PlayCover 순정 iOS | 본 플러그인 적용 후 |
|---|---|---|
| **프레임 레이트** | 모바일 상한(30 / 60 FPS) | **120+ FPS 해제**(1–240 FPS 설정) + 백그라운드 실행 유지 및 비활성 시 FPS 제한 |
| **해상도 및 스케일링** | 모바일 내부 해상도 및 동적 해상도 저하 | **네이티브 Retina 해상도**(예: `3024×1890`) + **120% 슈퍼샘플링**, 동적 저하 차단 |
| **업스케일링 및 샤프닝** | 기본 모바일 경로 | **MetalFX Spatial**(권장) + 실험적 **MetalFX Temporal** 및 **FidelityFX RCAS HDR 샤프닝** |
| **프레임 생성** | iOS 미지원 | **MetalFX 프레임 생성(MetalFG)** — *실험적 / 현재 불안정*(엔드필드 1.7.2) |
| **레이 트레이싱** | 비활성화(`boot.config` 꺼짐 및 MSL 2.3 오류) | **하드웨어 Metal 레이 트레이싱**(`metal-allow-ray-tracing=1` + RT 셰이더 MSL 2.3 → 2.4 자동 업그레이드) |
| **모델, LOD 및 가시거리** | 공격적인 모바일 LOD 및 원거리 팝인 | **Actor LOD0**(캐릭터·적 고폴리곤 모델 + 재질/눈썹 업그레이드), **Scene LOD**, 스트리밍 반경 확장(최대 512m), PC 볼류메트릭 포그 및 씬 효과 |
| **그림자 및 조명** | 짧은 모바일 그림자 거리 | **CSM 2048 / 4096 그림자**(최대 240m), **GTAO**, **접촉 그림자**, PC **캐릭터 적설** 텍스처 및 Metal 셰이더 |
| **텍스처 및 지형** | 모바일 Mip 제한 및 느린 스트리밍 | 풀 Mipmap(`masterTextureLimit=0`, 2048+ MB 예산, 비등방성 필터링) + **지형 VT 스트리밍 가속** |
| **게임 내 설정 메뉴** | 모바일 전용 메뉴 | **Steam PC 스타일 그래픽 설정 및 48개 키 바인딩 UI** 네이티브 주입, 게임 내 **14개 언어** 실시간 동기화 |
| **DualSense 컨트롤러** | 기본 입력 및 단순 진동 | **PC Wwise 4채널 USB 햅틱**, **컨트롤러 스피커**, **PC 적응형 트리거**, 라이트바/LED, 터치패드, IMU, PS5 아이콘 |
| **키보드·마우스 및 macOS** | 터치 기준 커서 및 좌표 어긋남 | **PC 커스텀 커서**, Catalyst 데스크톱 모드, 입력 스케일 가드, **Discord Rich Presence**, **네이티브 SwiftUI 런처** |

---

## 권장 그래픽 설정

- **MetalFX 모드:** **MetalFG(MetalFX 프레임 생성)** 및 **MetalFX Temporal**은 현재 **실험적이며 불안정**합니다. 일상 플레이에는 **MetalFX `Spatial`** 사용을 권장합니다.
- **MacBook 디스플레이 최적 선명도:** MacBook 내장 화면에서 **MetalFX Spatial**을 사용할 때 **120% 해상도 + 75% Spatial 단계** 조합이 가장 선명합니다.

---

## 요구 사항 및 개발 환경

- **Apple Silicon Mac** (M1 / M2 / M3 / M4 시리즈)
- **macOS 14+** (Metal 4 / MetalFX 기능을 위해 최신 macOS 및 Xcode SDK 권장)
- **Xcode Command Line Tools** (`xcrun`, `clang++`, `codesign`) 및 **Python 3**
- **PlayCover** 및 《명일방주: 엔드필드》 iOS 글로벌 클라이언트(`com.gryphline.endfield.ios`)
- **개발 및 테스트 하드웨어:** 이 프로젝트는 **MacBook Pro M4 Pro(풀칩) + 48 GB 통합 메모리** 환경에서 개발 및 검증되었습니다. 메모리 용량이나 칩 사양이 낮은 기기에서는 해상도 배율, 그림자 또는 스트리밍 반경을 적절히 낮춰 사용하세요.

---

## 소스에서 `.dylib` 빌드 및 설치 (복사·붙여넣기 명령)

> **중요:** 플러그인을 설치하거나 설정을 변경하기 전에 게임을 **완전히 종료**하세요. 게임은 항상 **PlayCover UI**에서 실행해야 하며 `open` 명령으로 `.app`을 직접 실행하지 마세요.

### 1. 저장소 다운로드 및 `.dylib` 컴파일

```bash
# 1. Xcode Command Line Tools 설치 (이미 설치된 경우 자동 건너뜀)
xcode-select --install 2>/dev/null || true

# 2. 원본 프로젝트 다운로드
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. 메인 플러그인 .dylib 및 선택적 입력 스케일 가드 .dylib 빌드
./build.sh
./build-resolution-guard.sh

# 4. 루트 디렉터리에 생성된 .dylib 파일 확인
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **참고:** GitHub에서 바로 클론한 상태(선택적 로컬 1.9 GB 텍스처 팩 `UFRPCTextures.part00..07.bin` 없음)에서도 `./build.sh`가 자동으로 모든 핵심 기능을 포함한 경량 `libUnityFPSResolutionUnlocker.dylib`(약 55 MB)을 생성합니다.

### 2. PlayCover에 설치

```bash
# 게임을 완전히 종료한 후 실행
./install.sh
./install-resolution-guard.sh
```

`install.sh`는 빌드 매니페스트와 코드 서명을 검증하고 기존 플러그인을 `.ufr-backups/`에 자동 백업한 뒤 PlayCover `UserPlugins`에 원자적으로 설치합니다(기존 `libUnityDesktopMode.dylib` 유지).

### 3. 설정 프리셋 적용 (선택)

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

[`configs/`](../../configs/) 주요 프리셋: `max-quality.json`(권장 고화질), `stable-core.json`(안정성 중심), `metal-rt-performance.json`(하드웨어 RT), `observe.json`(읽기 전용 진단).

### 4. 하드웨어 Metal 레이 트레이싱 활성화 (선택)

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# 설치 전 boot.config 및 RT 설정으로 복원:
./metal-rt.sh restore
```

### 5. 네이티브 macOS 런처 빌드 (선택)

```bash
./build-launcher.sh
```

---

## 알려진 제한 사항 및 주의

- **MetalFG 및 MetalFX Temporal:** 현재 실험적이며 불안정합니다. 일상 사용에는 **MetalFX Spatial**(MacBook 화면 기준 **120% 해상도 + 75% 단계** 권장)을 권장합니다.
- **SSR(스크린 스페이스 반사)은 기본 비활성화(`UFR_SSR=0`):** Mac Catalyst에서 활성화하면 씬 종료 시 지연 크래시가 발생합니다.
- **선택형 PC 텍스처 팩(`UFRPCTextures.part*.bin`):** 파일 크기 제한으로 Git 저장소에 포함되지 않습니다([docs/artifacts.md](../artifacts.md) 참고).
- **DualSense 오디오 햅틱/스피커:** USB 4채널 연결이 필요합니다. 블루투스 오디오 햅틱과 DualSense Edge는 미검증 상태입니다.
- **게임 업데이트:** 클라이언트 업데이트 시 `Data/boot.config`가 덮어씌워질 수 있으므로 업데이트 후 `./metal-rt.sh status`로 다시 확인하세요.

---

## 문서

- **[기술 레퍼런스(영문)](../TECHNICAL_REFERENCE.md)** · **[변경 이력](../../CHANGELOG.md)** · **[기여 가이드](../../CONTRIBUTING.md)** · **[보안 정책](../../SECURITY.md)**

---

## 라이선스 및 면책 조항

본 프로젝트는 **[GNU General Public License v3.0](../../LICENSE)** 라이선스로 배포됩니다.

본 프로젝트는 비공식 독립 오픈소스 프로젝트이며 Hypergryph, Gryphline 또는 Apple과 무관합니다. **계정 정지(밴) 또는 제재 방지를 보장하지 않으며**, 게임 런타임 수정으로 인한 모든 위험은 사용자 본인이 부담합니다.
