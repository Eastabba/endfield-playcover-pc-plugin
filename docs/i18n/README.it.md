# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](../../LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#requisiti-e-ambiente-di-sviluppo)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#requisiti-e-ambiente-di-sviluppo)

[English](../../README.md) | [简体中文](./README.zh-CN.md) | [繁體中文](./README.zh-TW.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Português (Brasil)](./README.pt-BR.md) | [Français](./README.fr.md) | [Deutsch](./README.de.md) | [Русский](./README.ru.md) | **Italiano** | [Bahasa Indonesia](./README.id.md) | [ไทย](./README.th.md) | [Tiếng Việt](./README.vi.md)

> [!WARNING]
> **Nessuna garanzia anti-ban:** Questo plugin effettua iniezione a runtime e modifica rendering, impostazioni e input del gioco. **Non vi è alcuna garanzia che il suo utilizzo non comporti ban, sospensioni o sanzioni sull'account.** L'uso è interamente a proprio rischio e responsabilità.

Un plugin Mac Catalyst che porta **grafica di livello PC, upscaling MetalFX, ray tracing hardware, aptica e grilletti DualSense, menu di impostazioni PC nativo e controlli desktop** su *Arknights: Endfield* (iOS, `com.gryphline.endfield.ios`) eseguito tramite PlayCover su Mac Apple Silicon.

---

## Cosa migliora rispetto alla versione iOS standard

| Area | iOS standard su PlayCover | Con Endfield PlayCover PC Plugin |
|---|---|---|
| **Frame Rate (FPS)** | Limite mobile (30 / 60 FPS) | **120+ FPS sbloccati** (1–240 FPS configurabili) + limite FPS in background e continuità in background |
| **Risoluzione e scala** | Scala interna mobile e riduzione dinamica | **Risoluzione Retina nativa** (es. `3024×1890`) + **supersampling 120%**, blocco del downscaling dinamico |
| **Upscaling e nitidezza** | Percorso mobile base | **MetalFX Spatial** (consigliato) + **MetalFX Temporal** sperimentale e **nitidezza HDR FidelityFX RCAS** |
| **Frame Generation** | Non disponibile su iOS | **MetalFX Frame Generation (MetalFG)** — *sperimentale / attualmente instabile* (Endfield 1.7.2) |
| **Ray Tracing** | Disabilitato (`boot.config` off ed errore MSL 2.3) | **Metal Ray Tracing hardware** (`metal-allow-ray-tracing=1` + aggiornamento automatico MSL 2.3 → 2.4) |
| **Modelli, LOD e distanza** | LOD mobile aggressivo e pop-in lontano | **Actor LOD0** (personaggi/nemici + materiali migliorati), **Scene LOD**, raggio streaming fino a 512 m, nebbia volumetrica e funzioni scena PC |
| **Ombre e illuminazione** | Distanza ombre mobile ridotta | **Ombre CSM 2048 / 4096** (fino a 240 m), **GTAO**, **ombre di contatto**, texture e shader Metal **neve sui personaggi** PC |
| **Texture e terreno** | Limiti mip mobile e streaming lento | Mipmap completi (`masterTextureLimit=0`, budget 2048+ MB, filtro anisotropico) + **accelerazione streaming Terrain VT** |
| **Menu impostazioni di gioco** | Solo opzioni mobile | **Menu grafico stile PC Steam e 48 tasti personalizzabili** iniettati nativamente, sincronizzati con tutte le **14 lingue del gioco** |
| **Controller DualSense** | Input gamepad di base | **Aptica USB 4 canali Wwise PC**, **altoparlante controller**, **grilletti adattivi PC**, barra luminosa/LED, touchpad, IMU e icone PS5 |
| **Mouse, tastiera e macOS** | Cursore touch e problemi di scala | **Cursore PC personalizzato**, modalità desktop Catalyst, protezione scala input, **Discord Rich Presence** e **launcher nativo SwiftUI** |

---

## Impostazioni grafiche consigliate

- **Modalità MetalFX:** Sia **MetalFG (MetalFX Frame Generation)** sia **MetalFX Temporal** sono attualmente **sperimentali e instabili**. Per l'uso quotidiano si consiglia **MetalFX `Spatial`**.
- **Migliore nitidezza su schermo MacBook:** Usando **MetalFX Spatial** sullo schermo integrato di un MacBook, **risoluzione 120% + livello Spatial 75%** offre la massima nitidezza.

---

## Requisiti e ambiente di sviluppo

- **Mac Apple Silicon** (serie M1 / M2 / M3 / M4)
- **macOS 14+** (consigliati macOS e Xcode SDK recenti per Metal 4 / MetalFX)
- **Xcode Command Line Tools** (`xcrun`, `clang++`, `codesign`) e **Python 3**
- **PlayCover** con *Arknights: Endfield* Global iOS (`com.gryphline.endfield.ios`) installato
- **Hardware di sviluppo e test:** Questo progetto è sviluppato e verificato su **MacBook Pro M4 Pro (versione completa) + 48 GB di memoria unificata**. Su chip meno potenti o con meno RAM, riduci scala di risoluzione, ombre CSM o raggio di streaming secondo necessità.

---

## Compilare `.dylib` dal sorgente e installare (comandi pronti da copiare)

> **Importante:** Chiudi completamente il gioco prima di installare o modificare la configurazione e avvialo sempre dall'**interfaccia di PlayCover** (mai tramite `open` sul bundle `.app`).

### 1. Scarica il repository e compila `.dylib`

```bash
# 1. Installa Xcode Command Line Tools (saltato se già presenti)
xcode-select --install 2>/dev/null || true

# 2. Clona questo repository
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. Compila il .dylib principale (e il guard opzionale per la scala input)
./build.sh
./build-resolution-guard.sh

# 4. Verifica i file .dylib compilati nella root del progetto
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **Nota:** Su un clone pulito da GitHub (senza il pacchetto locale opzionale da 1,9 GB `UFRPCTextures.part00..07.bin`), `./build.sh` compila automaticamente una versione standard leggera (~56 MB) di `libUnityFPSResolutionUnlocker.dylib` con tutte le funzioni principali attive.

### 2. Installa in PlayCover

```bash
# Chiudi completamente Endfield prima di installare
./install.sh
./install-resolution-guard.sh
```

### 3. Applica un preset di configurazione (opzionale)

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

Preset principali in [`configs/`](../../configs/): `max-quality.json` (alta qualità consigliata), `stable-core.json` (stabilità massima), `metal-rt-performance.json` (Ray Tracing hardware) e `observe.json` (sola lettura).

### 4. Abilita Metal Ray Tracing hardware (opzionale)

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# Ripristina boot.config e impostazioni precedenti:
./metal-rt.sh restore
```

### 5. Compila il launcher nativo macOS (opzionale)

```bash
./build-launcher.sh
```

---

## Limitazioni note e sicurezza

- **MetalFG e MetalFX Temporal:** Attualmente sperimentali e instabili; per uso quotidiano usa **MetalFX Spatial** (su MacBook consigliato **120% risoluzione + livello 75%**).
- **SSR (Screen-Space Reflections)** disattivato di default (`UFR_SSR=0`): provoca crash all'uscita dalla scena su Mac Catalyst.
- **Pacchetto texture PC opzionale (`UFRPCTextures.part*.bin`):** Escluso da Git per dimensione ([docs/artifacts.md](../artifacts.md)).
- **Audio aptico e altoparlante DualSense:** Richiede USB a 4 canali; Bluetooth e DualSense Edge non verificati.
- **Aggiornamenti del gioco:** Possono sovrascrivere `Data/boot.config`; esegui nuovamente `./metal-rt.sh status` dopo l'aggiornamento.

---

## Documentazione

- **[Riferimento tecnico (Inglese)](../TECHNICAL_REFERENCE.md)** · **[Changelog](../../CHANGELOG.md)** · **[Guida ai contributi](../../CONTRIBUTING.md)** · **[Politica di sicurezza](../../SECURITY.md)**

---

## Licenza e disclaimer

Distribuito con licenza **[GNU General Public License v3.0](../../LICENSE)**.

Progetto open source indipendente e non ufficiale, non affiliato a Hypergryph, Gryphline o Apple. **Non vi è alcuna garanzia contro ban o sanzioni sull'account** — l'uso avviene esclusivamente a proprio rischio.
