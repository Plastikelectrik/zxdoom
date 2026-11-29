<div align="center">

<img src="docs/img/menu.png" alt="ZX DOOM title screen with the animated fire menu" width="576">

# ZX DOOM

**A DOOM-style 3D shooter for the ZX Spectrum 128K / 48K**

**v1.1 · Ported by PLASTIKELECTRIK · 2026**

![Platform](https://img.shields.io/badge/platform-ZX%20Spectrum%2048K%20%2F%20128K-red)
![CPU](https://img.shields.io/badge/CPU-Z80%20%40%203.5%20MHz-yellow)
![Formats](https://img.shields.io/badge/formats-TAP%20%7C%20TZX%20%7C%20Z80-blue)
![Built with](https://img.shields.io/badge/built%20with-z88dk%20%2B%20Z80%20asm-orange)
![License](https://img.shields.io/badge/license-GPL--3.0-green)
[![Donate](https://img.shields.io/badge/PayPal-Donate-00457C?logo=paypal)](https://paypal.me/plastikelectrik)

[Download](#-download) · [How to play](#-how-to-play) · [Controls](#%EF%B8%8F-controls) · [How it works](#-how-it-works) · [Building](#%EF%B8%8F-building) · [Donate](#-support-the-project)

</div>

---

## 🔥 What is it

**ZX DOOM** brings the DOOM experience to a 1982 8-bit home computer: a **raycasting 3D engine** written in C and **Z80 assembly** that plays the first level (E1M1) of **[Freedoom](https://freedoom.github.io/)** (the free version of DOOM), with textured walls, zombies, two weapons, a HUD with the marine's face and **colour everywhere**.

It is not a literal port of id Software's engine (that is impossible in 48 KB at 3.5 MHz). It is a new engine designed for the Spectrum that automatically converts maps, textures and sprites from the Freedoom WAD.

<div align="center">
<img src="docs/img/gameplay2.png" width="384" alt="Firing the pistol">
<img src="docs/img/gameplay3.png" width="384" alt="With the shotgun">
</div>

## ✨ Features

- 🧱 **Textured raycaster**, 64 columns × 128 lines, with 8-level ordered dithering, distance fog that keeps contrast, outlined wall edges, and gradient floor and ceiling.
- 🎨 **Attribute colour**: every texture has its own colour, BRIGHT up close and dim far away; green zombies turn red when they go down; yellow muzzle flash; the border flashes when you fire or take damage.
- 🗺️ **Freedoom E1M1 map** converted to a 64×56 grid with 29 zombies and the exit switch.
- 🔫 **Two weapons**: pistol and shotgun (press **M** to switch).
- 🧟 **Enemy AI**: zombies spot you, chase you, shoot back and react to pain.
- 😠 **Full HUD**: health, ammo, kills, weapon and the marine's face, which changes with your health.
- 🔥 **Animated fire menu** (the classic fire effect) behind the options.
- 🕹️ **Every joystick**: Kempston, Sinclair 1, Sinclair 2, Cursor/Protek/AGF and Fuller, plus **redefinable keys**.
- 🔊 **AY sound** on 128K and **beeper** on 48K (auto-detected), with a mute option.
- 📼 Custom loading screen and **TAP**, **TZX** and **Z80** formats.

## 📥 Download

| File | Use it for |
|---|---|
| [`release/zxdoom.tap`](release/zxdoom.tap) | Most compatible: any emulator, or DivMMC/esxDOS style loaders |
| [`release/zxdoom.tzx`](release/zxdoom.tzx) | Playing as audio into a real Spectrum (TZXDuino, CASDuino, PlayTZX…) |
| [`release/zxdoom.z80`](release/zxdoom.z80) | Instant snapshot (starts without loading from tape) |

## 🎮 How to play

1. Open `zxdoom.tap` in your emulator (Fuse, ZEsarUX, SpecEmu, Spectaculator, Retro Virtual Machine…) or on your system.
2. On a **128K** choose *Tape Loader*; on a **48K** type `LOAD ""` and press ENTER.
3. You will see the loading screen, then the fire menu.
4. Press **1** or **FIRE** to start. Find the **green exit switch** to finish the level.

### Menu

| Key | Option |
|---|---|
| **1** | Start game |
| **2** | Control: Keyboard · Kempston · Sinclair 1 · Sinclair 2 · Cursor · Fuller |
| **3** | Redefine keys |
| **4** | Sound ON / OFF |

## ⌨️ Controls

| Action | Keyboard (default) | Sinclair 1 | Sinclair 2 | Cursor | Kempston / Fuller |
|---|---|---|---|---|---|
| Turn left | **O** | 6 | 1 | 5 | ← |
| Turn right | **P** | 7 | 2 | 8 | → |
| Forward | **Q** | 9 | 4 | 7 | ↑ |
| Back | **A** | 8 | 3 | 6 | ↓ |
| Fire | **SPACE** | 0 | 5 | 0 | Fire |
| Switch weapon | **M** | — | — | — | — |
| Strafe left / right | **Z** / **X** | — | — | — | — |

The keyboard keys always work alongside the selected joystick, and you can redefine them from the menu.

## 🧠 How it works

### From WAD to tape

![Pipeline](docs/img/pipeline.png)

`tools/convert.py` reads `freedoom1.wad` and generates `src/assets.h`. The vector map is **rasterised** into 64-unit cells using a *flood fill* from the player start that only crosses passable lines; closed doors become floor.

![Map](docs/img/map.png)

### Converted assets

![Assets](docs/img/assets.png)

### One frame, step by step

![Raycasting](docs/img/raycast.png)

1. **DDA raycasting** in assembly with self-modifying code: one ray per 4-pixel column.
2. **Textured columns** drawn by a Z80 routine that dithers each texel by its shade and distance, and outlines the top and bottom edge of every wall.
3. **Colour**: each 8×8 cell takes the colour of what fills it (ceiling, the nearest wall, or floor).
4. **Sprites** with a per-column depth test, the weapon overlaid with a mask, then the frame is copied to video memory.

Wall heights come from a precalculated table (no divisions), and time is measured with a 50 Hz IM2 interrupt, so game speed does not depend on the frame rate.

### Memory

![Memory](docs/img/memory.png)

### Performance

On a real Spectrum the engine runs at **about 3 frames per second** in open areas (a little more in corridors). That is what a 3.5 MHz Z80 can do while texturing 8,192 pixels per frame, and the game logic makes up for it by running on the 50 Hz clock.

## 📝 Changelog

- **v1.1**: better visuals at the same speed. 8-level ordered dithering, distance fog that keeps far walls visible, outlined wall edges, blue ceiling and grey floor with gradients.
- **v1.0**: first playable release (E1M1).

## 🛠️ Building

Requirements: [z88dk](https://github.com/z88dk/z88dk) (`zcc`, `z88dk-zx0`), Python 3 with Pillow, and `freedoom1.wad` (included in the [Freedoom release](https://github.com/freedoom/freedoom/releases)).

```sh
make WAD=/path/to/freedoom1.wad   # builds build/zxdoom.tap, .tzx and .z80
make test                          # headless automated test, screenshots in build/shots
```

The repository already includes the generated `src/assets.h`, so z88dk alone is enough to rebuild the engine.

```
src/main.c           engine: raycaster, sprites, AI, HUD, menu, fire (C + inline Z80)
src/assets.h         data generated from Freedoom
tools/convert.py     WAD -> Spectrum converter
tools/mapconv.py     Doom map to grid rasteriser
tools/title.py       original loading screen (.SCR)
tools/font.py        custom 8x8 font
tools/mkformats.py   builds TZX and Z80 from the TAP
tools/emu.py         headless Z80 test harness (profiling and screenshots)
tools/docs_images.py figures for this README
```

## 💛 Support the project

If you enjoyed ZX DOOM and want to see it grow (more levels, more enemies, AY music…), you can buy me a coffee:

<div align="center">

[![Donate with PayPal](https://img.shields.io/badge/Donate%20with-PayPal-00457C?style=for-the-badge&logo=paypal)](https://paypal.me/plastikelectrik)

**[paypal.me/plastikelectrik](https://paypal.me/plastikelectrik)**

</div>

Thank you! GitHub stars ⭐ and sharing the game help a lot too.

## 📜 Licences and credits

- **ZX DOOM code**: © 2026 Plastikelectrik, under the **GNU GPL v3** ([LICENSE](LICENSE)).
- **Map, textures and sprites**: converted from **[Freedoom](https://freedoom.github.io/)**, © the Freedoom contributors, BSD licence ([COPYING.freedoom](COPYING.freedoom)).
- **Title screen, "ZX DOOM" lettering and font**: original artwork made for this project.
- Built with **[z88dk](https://github.com/z88dk/z88dk)**; the title screen is compressed with ZX0 by Einar Saukas.
- Inspired by id Software's **DOOM**, whose source code was released under the GPL.

> DOOM is a registered trademark of id Software LLC / ZeniMax Media. ZX DOOM is a non-profit fan project, not affiliated with id Software, ZeniMax or Bethesda, and uses no data from the commercial game.

<div align="center"><sub>Made with ❤️ and Z80 opcodes by Plastikelectrik · 2026</sub></div>
