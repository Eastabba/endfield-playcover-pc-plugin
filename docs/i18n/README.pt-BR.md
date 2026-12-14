# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](../../LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#requisitos-e-ambiente-de-desenvolvimento)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#requisitos-e-ambiente-de-desenvolvimento)

[English](../../README.md) | [简体中文](./README.zh-CN.md) | [繁體中文](./README.zh-TW.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | **Português (Brasil)** | [Français](./README.fr.md) | [Deutsch](./README.de.md) | [Русский](./README.ru.md) | [Italiano](./README.it.md) | [Bahasa Indonesia](./README.id.md) | [ไทย](./README.th.md) | [Tiếng Việt](./README.vi.md)

> [!WARNING]
> **Sem garantia contra banimento:** Este plugin faz injeção em tempo de execução e altera o comportamento de renderização, configurações e entrada do jogo. **Não há garantia alguma de que o uso não resulte em banimento, suspensão ou penalidade de conta.** Utilize totalmente por sua conta e risco.

Um plugin Mac Catalyst que traz **gráficos de nível PC, upscaling MetalFX, ray tracing por hardware, háptica e gatilhos DualSense, menu nativo de configurações de PC e controles de desktop** para *Arknights: Endfield* (iOS, `com.gryphline.endfield.ios`) rodando via PlayCover em Macs Apple Silicon.

---

## Melhorias em relação ao iOS padrão

| Área | iOS padrão no PlayCover | Com Endfield PlayCover PC Plugin |
|---|---|---|
| **Taxa de quadros (FPS)** | Limite móvel (30 / 60 FPS) | **120+ FPS desbloqueados** (1–240 FPS configuráveis) + limite em segundo plano e execução contínua |
| **Resolução e escala** | Escala móvel e redução dinâmica | **Resolução Retina nativa** (ex.: `3024×1890`) + **supersampling 120%**, bloqueio contra queda dinâmica |
| **Upscaling e nitidez** | Caminho móvel básico | **MetalFX Spatial** (recomendado) + **MetalFX Temporal** experimental e **nitidez HDR FidelityFX RCAS** |
| **Geração de quadros** | Indisponível no iOS | **MetalFX Frame Generation (MetalFG)** — *experimental / atualmente instável* (Endfield 1.7.2) |
| **Ray Tracing** | Desativado (`boot.config` off e erro MSL 2.3) | **Ray Tracing por hardware Metal** (`metal-allow-ray-tracing=1` + atualização automática MSL 2.3 → 2.4) |
| **Modelos, LOD e alcance** | LOD móvel agressivo e pop-in à distância | **Actor LOD0** (personagens/inimigos + melhorias de materiais), **Scene LOD**, raio de streaming até 512 m, névoa volumétrica e recursos de cena de PC |
| **Sombras e iluminação** | Alcance curto de sombras móveis | **Sombras CSM 2048 / 4096** (até 240 m), **GTAO**, **sombras de contato**, texturas e shaders Metal de **neve nos personagens** de PC |
| **Texturas e terreno** | Limite de mips móvel e streaming lento | Mipmaps completos (`masterTextureLimit=0`, orçamento 2048+ MB, filtro anisotrópico) + **aceleração de streaming Terrain VT** |
| **Menu de configurações** | Apenas opções móveis | **Menu gráfico estilo PC Steam e 48 atalhos de teclado** injetados nativamente, sincronizados nos **14 idiomas do jogo** |
| **Controle DualSense** | Entrada básica de gamepad | **Háptica USB 4 canais Wwise de PC**, **alto-falante do controle**, **gatilhos adaptáveis de PC**, barra de luz/LEDs, touchpad, IMU e ícones de PS5 |
| **Mouse, teclado e macOS** | Cursor voltado ao toque e desvio de escala | **Cursor personalizado de PC**, modo desktop Catalyst, corretor de escala de entrada, **Discord Rich Presence** e **launcher nativo SwiftUI** |

---

## Configurações gráficas recomendadas

- **Modo MetalFX:** Tanto o **MetalFG (MetalFX Frame Generation)** quanto o **MetalFX Temporal** são atualmente **experimentais e instáveis**. Para uso diário, recomenda-se **MetalFX `Spatial`**.
- **Melhor nitidez em telas de MacBook:** Ao usar **MetalFX Spatial** na tela integrada de um MacBook, combinar **resolução de 120% + nível Spatial de 75%** oferece a melhor nitidez.

---

## Requisitos e ambiente de desenvolvimento

- **Mac com Apple Silicon** (séries M1 / M2 / M3 / M4)
- **macOS 14+** (macOS e Xcode SDK recentes recomendados para Metal 4 / MetalFX)
- **Xcode Command Line Tools** (`xcrun`, `clang++`, `codesign`) e **Python 3**
- **PlayCover** com *Arknights: Endfield* Global iOS (`com.gryphline.endfield.ios`) instalado
- **Máquina de desenvolvimento e testes:** Este projeto é desenvolvido e validado em um **MacBook Pro M4 Pro (versão completa) + 48 GB de memória unificada**. Em chips inferiores ou com menos memória, reduza a escala de resolução, sombras CSM ou raio de streaming conforme necessário.

---

## Compilar `.dylib` do código-fonte e instalar (comandos para copiar)

> **Importante:** Feche o jogo completamente antes de instalar ou alterar configurações e inicie-o sempre pela **interface do PlayCover** (nunca via `open` no pacote `.app`).

### 1. Baixar o repositório e compilar o `.dylib`

```bash
# 1. Instalar Xcode Command Line Tools (ignorado se já instalado)
xcode-select --install 2>/dev/null || true

# 2. Clonar este repositório
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. Compilar o .dylib principal (e o guarda opcional de escala de entrada)
./build.sh
./build-resolution-guard.sh

# 4. Conferir os arquivos .dylib gerados na raiz do repositório
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **Observação:** Em um clone direto do GitHub (sem o pacote local opcional de 1,9 GB `UFRPCTextures.part00..07.bin`), o `./build.sh` gera automaticamente a compilação padrão leve (~56 MB) de `libUnityFPSResolutionUnlocker.dylib` com todos os recursos principais habilitados.

### 2. Instalar no PlayCover

```bash
# Feche o Endfield completamente antes de instalar
./install.sh
./install-resolution-guard.sh
```

### 3. Aplicar um perfil de configuração (opcional)

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

Perfis principais em [`configs/`](../../configs/): `max-quality.json` (alta qualidade recomendada), `stable-core.json` (estabilidade máxima), `metal-rt-performance.json` (Ray Tracing hardware) e `observe.json` (diagnóstico somente leitura).

### 4. Ativar Ray Tracing por hardware Metal (opcional)

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# Restaurar boot.config e ajustes anteriores:
./metal-rt.sh restore
```

### 5. Compilar o launcher nativo para macOS (opcional)

```bash
./build-launcher.sh
```

---

## Limitações conhecidas e segurança

- **MetalFG e MetalFX Temporal:** Experimentais e instáveis no momento; use **MetalFX Spatial** (em MacBook recomenda-se **resolução de 120% + nível 75%**).
- **SSR (Screen-Space Reflections)** desativado por padrão (`UFR_SSR=0`): ativá-lo no Mac Catalyst causa travamento ao sair de cenas.
- **Pacote opcional de texturas de PC (`UFRPCTextures.part*.bin`):** Excluído do Git por limite de tamanho ([docs/artifacts.md](../artifacts.md)).
- **Háptica de áudio e alto-falante DualSense:** Requer USB 4 canais; Bluetooth e DualSense Edge não verificados.
- **Atualizações do jogo:** Podem sobrescrever `Data/boot.config`; execute `./metal-rt.sh status` após atualizar.

---

## Documentação

- **[Referência técnica (Inglês)](../TECHNICAL_REFERENCE.md)** · **[Changelog](../../CHANGELOG.md)** · **[Guia de contribuição](../../CONTRIBUTING.md)** · **[Política de segurança](../../SECURITY.md)**

---

## Licença e aviso

Licenciado sob **[GNU General Public License v3.0](../../LICENSE)**.

Projeto independente e não oficial, sem vínculo com Hypergryph, Gryphline ou Apple. **Não há qualquer garantia contra banimento ou punição de conta** — utilize estritamente por sua conta e risco.
