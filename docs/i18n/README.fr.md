# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](../../LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#prérequis-et-environnement-de-développement)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#prérequis-et-environnement-de-développement)

[English](../../README.md) | [简体中文](./README.zh-CN.md) | [繁體中文](./README.zh-TW.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Português (Brasil)](./README.pt-BR.md) | **Français** | [Deutsch](./README.de.md) | [Русский](./README.ru.md) | [Italiano](./README.it.md) | [Bahasa Indonesia](./README.id.md) | [ไทย](./README.th.md) | [Tiếng Việt](./README.vi.md)

> [!WARNING]
> **Aucune garantie contre le bannissement :** Ce plugin s'injecte dans le jeu à l'exécution et modifie le rendu, les paramètres et les entrées. **Rien ne garantit que son utilisation n'entraînera pas de bannissement ou de sanction sur votre compte.** Utilisation entièrement à vos propres risques.

Un plugin Mac Catalyst qui apporte **des graphismes de niveau PC, la mise à l'échelle MetalFX, le ray tracing matériel, les retours haptiques et gâchettes DualSense, un menu de paramètres PC natif et des contrôles bureau** à *Arknights: Endfield* (iOS, `com.gryphline.endfield.ios`) via PlayCover sur Mac Apple Silicon.

---

## Améliorations par rapport à la version iOS d'origine

| Domaine | iOS d'origine sur PlayCover | Avec Endfield PlayCover PC Plugin |
|---|---|---|
| **Fréquence d'images** | Plafond mobile (30 / 60 FPS) | **120+ FPS débloqués** (1–240 FPS configurables) + limite en arrière-plan et maintien actif |
| **Résolution et échelle** | Échelle mobile et réduction dynamique | **Résolution Retina native** (ex. `3024×1890`) + **suréchantillonnage 120 %**, blocage de la baisse dynamique |
| **Upscaling et netteté** | Pipeline mobile basique | **MetalFX Spatial** (recommandé) + **MetalFX Temporal** expérimental et **accentuation HDR FidelityFX RCAS** |
| **Génération d'images** | Indisponible sur iOS | **MetalFX Frame Generation (MetalFG)** — *expérimental / actuellement instable* (Endfield 1.7.2) |
| **Ray Tracing** | Désactivé (`boot.config` inactif et erreur MSL 2.3) | **Ray Tracing matériel Metal** (`metal-allow-ray-tracing=1` + mise à niveau auto MSL 2.3 → 2.4) |
| **Modèles, LOD et distance** | LOD mobile agressif et disparition au loin | **Actor LOD0** (personnages/ennemis + matériaux améliorés), **Scene LOD**, rayon de streaming jusqu'à 512 m, brouillard volumétrique et effets de scène PC |
| **Ombres et éclairage** | Portée d'ombres mobile courte | **Ombres CSM 2048 / 4096** (jusqu'à 240 m), **GTAO**, **ombres de contact**, textures et shaders Metal de **neige sur les personnages** PC |
| **Textures et terrain** | Limites de mip mobiles et streaming lent | Mipmaps complets (`masterTextureLimit=0`, budget 2048+ Mo, filtrage anisotrope) + **accélération du streaming Terrain VT** |
| **Menu de paramètres en jeu** | Options mobiles uniquement | **Menu graphique style PC Steam et 48 raccourcis clavier** injectés nativement, synchronisés dans les **14 langues du jeu** |
| **Manette DualSense** | Entrée manette basique | **Haptique USB 4 canaux Wwise PC**, **haut-parleur de la manette**, **gâchettes adaptatives PC**, barre lumineuse/LED, pavé tactile, IMU et icônes PS5 |
| **Clavier/souris et macOS** | Curseur tactile et décalages d'échelle | **Curseur PC personnalisé**, mode bureau Catalyst, garde d'échelle d'entrée, **Discord Rich Presence** et **lanceur natif SwiftUI** |

---

## Paramètres graphiques recommandés

- **Mode MetalFX :** **MetalFG (MetalFX Frame Generation)** et **MetalFX Temporal** sont actuellement **expérimentaux et instables**. **MetalFX `Spatial`** est recommandé pour un usage quotidien.
- **Meilleure netteté sur écran MacBook :** Avec **MetalFX Spatial** sur l'écran intégré d'un MacBook, la combinaison **résolution 120 % + palier Spatial 75 %** offre la meilleure netteté.

---

## Prérequis et environnement de développement

- **Mac Apple Silicon** (séries M1 / M2 / M3 / M4)
- **macOS 14+** (dernières versions de macOS et du SDK Xcode recommandées pour Metal 4 / MetalFX)
- **Xcode Command Line Tools** (`xcrun`, `clang++`, `codesign`) et **Python 3**
- **PlayCover** avec *Arknights: Endfield* Global iOS (`com.gryphline.endfield.ios`) installé
- **Machine de développement et de test :** Ce projet est développé et testé sur un **MacBook Pro M4 Pro (version complète) + 48 Go de mémoire unifiée**. Sur des configurations plus modestes, réduisez si besoin l'échelle de résolution, les ombres CSM ou le rayon de streaming.

---

## Compiler le `.dylib` depuis les sources et installer (commandes à copier-coller)

> **Important :** Quittez complètement le jeu avant toute installation ou modification de configuration, et lancez-le toujours depuis l'**interface PlayCover** (jamais via `open` sur le paquet `.app`).

### 1. Cloner le dépôt et compiler le `.dylib`

```bash
# 1. Installer les Xcode Command Line Tools (ignoré si déjà installés)
xcode-select --install 2>/dev/null || true

# 2. Télécharger ce dépôt
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. Compiler le .dylib principal (et le garde d'échelle d'entrée optionnel)
./build.sh
./build-resolution-guard.sh

# 4. Vérifier les fichiers .dylib générés à la racine
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **Note :** Sur un clone GitHub standard (sans le pack local optionnel de 1,9 Go `UFRPCTextures.part00..07.bin`), `./build.sh` compile automatiquement une version légère standard (~56 Mo) de `libUnityFPSResolutionUnlocker.dylib` incluant toutes les fonctionnalités principales.

### 2. Installer dans PlayCover

```bash
# Quittez complètement Endfield avant d'installer
./install.sh
./install-resolution-guard.sh
```

### 3. Appliquer un préréglage (optionnel)

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

Préréglages courants dans [`configs/`](../../configs/) : `max-quality.json` (haute qualité recommandée), `stable-core.json` (stabilité maximale), `metal-rt-performance.json` (Ray Tracing matériel) et `observe.json` (lecture seule).

### 4. Activer le Ray Tracing matériel Metal (optionnel)

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# Restaurer boot.config et les paramètres précédents :
./metal-rt.sh restore
```

### 5. Compiler le lanceur natif macOS (optionnel)

```bash
./build-launcher.sh
```

---

## Limitations connues et sécurité

- **MetalFG et MetalFX Temporal :** Actuellement expérimentaux et instables ; privilégiez **MetalFX Spatial** (recommandé sur MacBook : **résolution 120 % + palier 75 %**).
- **SSR (Screen-Space Reflections)** désactivé par défaut (`UFR_SSR=0`) : provoque un plantage différé à la sortie de scène sur Mac Catalyst.
- **Pack de textures PC optionnel (`UFRPCTextures.part*.bin`) :** Exclu de Git pour limite de taille ([docs/artifacts.md](../artifacts.md)).
- **Audio haptique et haut-parleur DualSense :** Connexion USB 4 canaux requise ; Bluetooth et DualSense Edge non vérifiés.
- **Mises à jour du jeu :** Peuvent écraser `Data/boot.config` ; relancez `./metal-rt.sh status` après une mise à jour.

---

## Documentation

- **[Référence technique (Anglais)](../TECHNICAL_REFERENCE.md)** · **[Journal des modifications](../../CHANGELOG.md)** · **[Guide de contribution](../../CONTRIBUTING.md)** · **[Politique de sécurité](../../SECURITY.md)**

---

## Licence et avertissement

Publié sous licence **[GNU General Public License v3.0](../../LICENSE)**.

Projet open source indépendant et non officiel, sans affiliation avec Hypergryph, Gryphline ou Apple. **Aucune garantie contre le bannissement ou les sanctions de compte** — utilisation strictement à vos propres risques.
