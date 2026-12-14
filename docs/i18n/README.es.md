# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](../../LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#requisitos-y-entorno-de-desarrollo)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#requisitos-y-entorno-de-desarrollo)

[English](../../README.md) | [简体中文](./README.zh-CN.md) | [繁體中文](./README.zh-TW.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | **Español** | [Português (Brasil)](./README.pt-BR.md) | [Français](./README.fr.md) | [Deutsch](./README.de.md) | [Русский](./README.ru.md) | [Italiano](./README.it.md) | [Bahasa Indonesia](./README.id.md) | [ไทย](./README.th.md) | [Tiếng Việt](./README.vi.md)

> [!WARNING]
> **Sin garantía contra baneos:** Este complemento se inyecta en tiempo de ejecución y modifica el renderizado, los ajustes y la entrada del juego. **No existe ninguna garantía de que su uso no provoque suspensiones, bloqueos o sanciones en tu cuenta.** Úsalo completamente bajo tu responsabilidad.

Un complemento para Mac Catalyst que lleva **gráficos de nivel PC, escalado MetalFX, trazado de rayos por hardware, háptica y gatillos DualSense, menú nativo de ajustes de PC y controles de escritorio** a *Arknights: Endfield* (iOS, `com.gryphline.endfield.ios`) ejecutado con PlayCover en Mac con Apple Silicon.

---

## Qué mejora frente a la versión original de iOS

| Área | iOS original en PlayCover | Con Endfield PlayCover PC Plugin |
|---|---|---|
| **Tasa de fotogramas** | Límite móvil (30 / 60 FPS) | **120+ FPS desbloqueados** (1–240 FPS configurables) + límite en segundo plano y ejecución continua |
| **Resolución y escala** | Escala interna móvil y reducción dinámica | **Resolución Retina nativa** (p. ej. `3024×1890`) + **supermuestreo al 120%** sin reducción dinámica |
| **Escalado y nitidez** | Ruta móvil básica | **MetalFX Spatial** (recomendado) + **MetalFX Temporal** experimental y **nitidez HDR FidelityFX RCAS** |
| **Generación de fotogramas** | No disponible en iOS | **MetalFX Frame Generation (MetalFG)** — *experimental / actualmente inestable* (Endfield 1.7.2) |
| **Trazado de rayos** | Desactivado (`boot.config` apagado y error MSL 2.3) | **Ray Tracing por hardware en Metal** (`metal-allow-ray-tracing=1` + actualización automática MSL 2.3 → 2.4) |
| **Modelos, LOD y distancia** | LOD móvil agresivo y pop-in lejano | **Actor LOD0** (personajes/enemigos + mejoras de materiales), **Scene LOD**, radio de streaming hasta 512 m, niebla volumétrica y funciones de escena de PC |
| **Sombras e iluminación** | Distancia de sombras móvil | **Sombras CSM 2048 / 4096** (hasta 240 m), **GTAO**, **sombras de contacto**, texturas y shaders Metal de **nieve en personajes** de PC |
| **Texturas y terreno** | Límite de mips móvil y carga lenta | Mipmaps completos (`masterTextureLimit=0`, presupuesto 2048+ MB, filtrado anisotrópico) + **aceleración de streaming Terrain VT** |
| **Menú de ajustes en el juego** | Solo opciones móviles | **Menú gráfico estilo PC Steam y 48 atajos de teclado** inyectados de forma nativa, sincronizados en los **14 idiomas oficiales** |
| **Control DualSense** | Entrada básica de mando | **Háptica USB de 4 canales Wwise de PC**, **altavoz del mando**, **gatillos adaptativos de PC**, barra de luz/LED, panel táctil, IMU e iconos de PS5 |
| **Ratón, teclado y macOS** | Cursor táctil y desajuste de escala | **Cursor personalizado de PC**, modo escritorio Catalyst, corrector de escala de entrada, **Discord Rich Presence** y **lanzador nativo SwiftUI** |

---

## Ajustes gráficos recomendados

- **Modo MetalFX:** Tanto **MetalFG (MetalFX Frame Generation)** como **MetalFX Temporal** son actualmente **experimentales e inestables**. Para uso diario se recomienda **MetalFX `Spatial`**.
- **Mejor nitidez en pantallas de MacBook:** Al usar **MetalFX Spatial** en la pantalla integrada de un MacBook, combinar **resolución de renderizado al 120% + nivel Spatial al 75%** ofrece la mayor claridad visual.

---

## Requisitos y entorno de desarrollo

- **Mac con Apple Silicon** (serie M1 / M2 / M3 / M4)
- **macOS 14+** (se recomienda la última versión de macOS y Xcode SDK para Metal 4 / MetalFX)
- **Xcode Command Line Tools** (`xcrun`, `clang++`, `codesign`) y **Python 3**
- **PlayCover** con *Arknights: Endfield* Global iOS (`com.gryphline.endfield.ios`) instalado
- **Equipo de desarrollo y pruebas:** Todo el proyecto se desarrolla y verifica en un **MacBook Pro M4 Pro (versión completa) + 48 GB de memoria unificada**. En equipos con menor potencia o menos RAM, considera reducir la escala de resolución, sombras CSM o radio de streaming.

---

## Compilar `.dylib` desde el código fuente e instalar (comandos listos para copiar)

> **Importante:** Cierra completamente el juego antes de instalar o modificar configuraciones, y ábrelo siempre desde la **interfaz de PlayCover** (nunca mediante `open` sobre el paquete `.app`).

### 1. Descargar el repositorio y compilar el `.dylib`

```bash
# 1. Instalar Xcode Command Line Tools (se omite si ya está instalado)
xcode-select --install 2>/dev/null || true

# 2. Clonar este repositorio
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. Compilar el .dylib principal (y el complemento opcional de escala de entrada)
./build.sh
./build-resolution-guard.sh

# 4. Verificar los .dylib compilados en la raíz del proyecto
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **Nota:** En un clon limpio de GitHub (sin los archivos opcionales locales de 1,9 GB `UFRPCTextures.part00..07.bin`), `./build.sh` compila automáticamente una versión estándar ligera de `libUnityFPSResolutionUnlocker.dylib` (~56 MB) con todas las funciones principales habilitadas.

### 2. Instalar en PlayCover

```bash
# Cierra Endfield por completo antes de instalar
./install.sh
./install-resolution-guard.sh
```

`install.sh` valida el manifiesto y la firma, respalda la versión previa en `.ufr-backups/` e instala `libUnityFPSResolutionUnlocker.dylib` de forma atómica en `UserPlugins` (conservando cualquier `libUnityDesktopMode.dylib` existente).

### 3. Aplicar un perfil de configuración (opcional)

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

Perfiles principales en [`configs/`](../../configs/): `max-quality.json` (alta calidad recomendada), `stable-core.json` (máxima estabilidad), `metal-rt-performance.json` (Ray Tracing hardware) y `observe.json` (solo lectura).

### 4. Activar Ray Tracing por hardware en Metal (opcional)

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# Revertir boot.config y ajustes RT:
./metal-rt.sh restore
```

### 5. Compilar el lanzador nativo de macOS (opcional)

```bash
./build-launcher.sh
```

---

## Limitaciones conocidas y seguridad

- **MetalFG y MetalFX Temporal:** Actualmente experimentales e inestables; usa **MetalFX Spatial** (en MacBook se recomienda **120% de resolución + nivel 75%**) para el día a día.
- **SSR (Screen-Space Reflections)** desactivado por defecto (`UFR_SSR=0`): activarlo en Mac Catalyst provoca cierres al salir de escena.
- **Paquete opcional de texturas de PC (`UFRPCTextures.part*.bin`):** Excluido de Git por tamaño ([docs/artifacts.md](../artifacts.md)).
- **Háptica de audio y altavoz DualSense:** Requiere USB de 4 canales; Bluetooth y DualSense Edge sin verificar.
- **Actualizaciones del juego:** Pueden sobrescribir `Data/boot.config`; vuelve a ejecutar `./metal-rt.sh status` tras actualizar.

---

## Documentación

- **[Referencia técnica (Inglés)](../TECHNICAL_REFERENCE.md)** · **[Historial de cambios](../../CHANGELOG.md)** · **[Guía de contribución](../../CONTRIBUTING.md)** · **[Política de seguridad](../../SECURITY.md)**

---

## Licencia y aviso legal

Distribuido bajo **[GNU General Public License v3.0](../../LICENSE)**.

Proyecto independiente y no oficial sin afiliación con Hypergryph, Gryphline ni Apple. **No existe garantía alguna contra baneos ni sanciones de cuenta**: úsalo estrictamente bajo tu responsabilidad.
