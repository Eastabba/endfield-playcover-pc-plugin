# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](../../LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#systemanforderungen--entwicklungsumgebung)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#systemanforderungen--entwicklungsumgebung)

[English](../../README.md) | [简体中文](./README.zh-CN.md) | [繁體中文](./README.zh-TW.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Português (Brasil)](./README.pt-BR.md) | [Français](./README.fr.md) | **Deutsch** | [Русский](./README.ru.md) | [Italiano](./README.it.md) | [Bahasa Indonesia](./README.id.md) | [ไทย](./README.th.md) | [Tiếng Việt](./README.vi.md)

> [!WARNING]
> **Keine Garantie gegen Kontosperrungen (Bans):** Dieses Plugin wird zur Laufzeit in das Spiel injiziert und verändert Rendering-, Einstellungs- und Eingabeverhalten. **Es besteht keinerlei Garantie, dass die Nutzung nicht zu einem Bann oder zu Kontostrafen führt.** Nutzung auf eigenes Risiko.

Ein Mac-Catalyst-Plugin, das **PC-Grafikqualität, MetalFX-Upscaling, Hardware-Raytracing, DualSense-Haptik & Adaptive Trigger, ein natives PC-Einstellungsmenü und Desktop-Steuerung** in *Arknights: Endfield* (iOS, `com.gryphline.endfield.ios`) unter PlayCover auf Apple-Silicon-Macs bringt.

---

## Verbesserungen gegenüber der Standard-iOS-Version

| Bereich | Standard-iOS unter PlayCover | Mit Endfield PlayCover PC Plugin |
|---|---|---|
| **Bildrate (FPS)** | Mobiles Limit (30 / 60 FPS) | **120+ FPS freigeschaltet** (1–240 FPS konfigurierbar) + Hintergrund-FPS-Limit & Weiterlaufen im Hintergrund |
| **Auflösung & Skalierung** | Mobile interne Auflösung & dynamisches Herunterskalieren | **Native Retina-Auflösung** (z. B. `3024×1890`) + **120 % Supersampling**, kein dynamisches Herunterskalieren |
| **Upscaling & Schärfe** | Einfacher Mobilpfad | **MetalFX Spatial** (empfohlen) + experimentelles **MetalFX Temporal** & **FidelityFX RCAS HDR-Schärfung** |
| **Frame Generation** | Auf iOS nicht verfügbar | **MetalFX Frame Generation (MetalFG)** — *experimentell / derzeit instabil* (Endfield 1.7.2) |
| **Raytracing** | Deaktiviert (`boot.config` aus & MSL-2.3-Fehler) | **Hardware-Metal-Raytracing** (`metal-allow-ray-tracing=1` + automatisches Upgrade MSL 2.3 → 2.4) |
| **Modelle, LOD & Sichtweite** | Aggressives Mobil-LOD & Pop-in in der Ferne | **Actor LOD0** (Charaktere/Gegner + Material-Upgrades), **Scene LOD**, Streaming-Radius bis 512 m, PC-Volumennebel & Szenenfeatures |
| **Schatten & Beleuchtung** | Kurze mobile Schattenreichweite | **CSM 2048 / 4096 Schatten** (bis 240 m), **GTAO**, **Kontaktschatten**, PC-**Charakterschnee**-Texturen & Metal-Shader |
| **Texturen & Terrain** | Mobile Mip-Limits & langsames Streaming | Volle Mipmaps (`masterTextureLimit=0`, 2048+ MB Budget, anisotrope Filterung) + **beschleunigtes Terrain-VT-Streaming** |
| **Einstellungsmenü im Spiel** | Nur mobile Optionen | **Steam-PC-Grafikmenü & 48 Tastenbelegungen** nativ integriert, live synchronisiert in allen **14 Spielsprachen** |
| **DualSense-Controller** | Basis-Gamepad-Eingabe | **PC-Wwise-4-Kanal-USB-Haptik**, **Controller-Lautsprecher**, **PC Adaptive Trigger**, Lightbar/LEDs, Touchpad, IMU & PS5-Symbole |
| **Maus, Tastatur & macOS** | Touch-Cursor & Skalierungsfehler | **Eigener PC-Cursor**, Catalyst-Desktop-Modus, Input-Scale-Guard, **Discord Rich Presence** & **nativer SwiftUI-Launcher** |

---

## Empfohlene Grafikeinstellungen

- **MetalFX-Modus:** Sowohl **MetalFG (MetalFX Frame Generation)** als auch **MetalFX Temporal** sind derzeit **experimentell und instabil**. Für den Alltag wird **MetalFX `Spatial`** empfohlen.
- **Beste Schärfe auf MacBook-Displays:** Bei Nutzung von **MetalFX Spatial** auf einem eingebauten MacBook-Display liefert **120 % Render-Auflösung + 75 % Spatial-Stufe** die beste Bildschärfe.

---

## Systemanforderungen & Entwicklungsumgebung

- **Apple Silicon Mac** (M1 / M2 / M3 / M4-Serie)
- **macOS 14+** (aktuelles macOS & Xcode SDK für Metal 4 / MetalFX empfohlen)
- **Xcode Command Line Tools** (`xcrun`, `clang++`, `codesign`) und **Python 3**
- **PlayCover** mit installiertem *Arknights: Endfield* Global iOS (`com.gryphline.endfield.ios`)
- **Entwicklungs- & Testgerät:** Dieses Projekt wird auf einem **MacBook Pro M4 Pro (Vollausbau) + 48 GB gemeinsamem Arbeitsspeicher** entwickelt und getestet. Auf kleineren Chips oder mit weniger RAM sollten Auflösungsskala, CSM-Schatten oder Streaming-Radius entsprechend angepasst werden.

---

## `.dylib` aus dem Quellcode bauen & installieren (Copy-Paste-Befehle)

> **Wichtig:** Beende das Spiel vor jeder Installation oder Konfigurationsänderung vollständig und starte es immer über die **PlayCover-Oberfläche** (niemals per `open` direkt auf das `.app`-Bundle).

### 1. Repository herunterladen & `.dylib` kompilieren

```bash
# 1. Xcode Command Line Tools installieren (wird übersprungen, falls vorhanden)
xcode-select --install 2>/dev/null || true

# 2. Repository klonen
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. Haupt-Plugin-.dylib (und optionalen Input-Scale-Guard) kompilieren
./build.sh
./build-resolution-guard.sh

# 4. Erzeugte .dylib-Dateien im Projektverzeichnis prüfen
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **Hinweis:** Bei einem frischen GitHub-Klon (ohne die optionalen lokalen 1,9-GB-Dateien `UFRPCTextures.part00..07.bin`) erzeugt `./build.sh` automatisch eine schlanke Standard-`libUnityFPSResolutionUnlocker.dylib` (~56 MB) mit allen Kernfunktionen.

### 2. In PlayCover installieren

```bash
# Spiel vorher vollständig beenden
./install.sh
./install-resolution-guard.sh
```

### 3. Konfigurations-Preset anwenden (optional)

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

Gängige Presets in [`configs/`](../../configs/): `max-quality.json` (empfohlen), `stable-core.json` (maximale Stabilität), `metal-rt-performance.json` (Hardware-RT) und `observe.json` (Nur-Lese-Diagnose).

### 4. Hardware-Metal-Raytracing aktivieren (optional)

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# boot.config und RT-Einstellungen zurücksetzen:
./metal-rt.sh restore
```

### 5. Nativen macOS-Launcher bauen (optional)

```bash
./build-launcher.sh
```

---

## Bekannte Einschränkungen & Hinweise

- **MetalFG & MetalFX Temporal:** Derzeit experimentell und instabil; für den Alltag **MetalFX Spatial** nutzen (auf MacBook-Displays empfohlen: **120 % Auflösung + 75 %-Stufe**).
- **SSR (Screen-Space Reflections)** ist standardmäßig deaktiviert (`UFR_SSR=0`): Aktivierung unter Mac Catalyst verursacht Abstürze beim Verlassen von Szenen.
- **Optionales PC-Texturpaket (`UFRPCTextures.part*.bin`):** Aufgrund der Dateigröße nicht in Git enthalten ([docs/artifacts.md](../artifacts.md)).
- **DualSense Audio-Haptik / Lautsprecher:** Erfordert 4-Kanal-USB; Bluetooth-Audio-Haptik und DualSense Edge sind noch unverifiziert.
- **Spiel-Updates:** Können `Data/boot.config` überschreiben; nach Updates erneut `./metal-rt.sh status` prüfen.

---

## Dokumentation

- **[Technische Referenz (Englisch)](../TECHNICAL_REFERENCE.md)** · **[Changelog](../../CHANGELOG.md)** · **[Mitwirken](../../CONTRIBUTING.md)** · **[Sicherheitsrichtlinie](../../SECURITY.md)**

---

## Lizenz & Haftungsausschluss

Lizenziert unter der **[GNU General Public License v3.0](../../LICENSE)**.

Inoffizielles, unabhängiges Open-Source-Projekt ohne Verbindung zu Hypergryph, Gryphline oder Apple. **Keine Garantie gegen Bans oder Kontosperrungen** — Nutzung erfolgt ausschließlich auf eigene Verantwortung.
