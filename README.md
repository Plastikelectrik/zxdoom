<div align="center">

<img src="docs/img/menu.png" alt="ZX DOOM title screen with the animated fire menu" width="576">

# ZX DOOM

**Un shooter 3D al estilo DOOM para el ZX Spectrum 128K / 48K**
*A DOOM-style 3D shooter for the ZX Spectrum 128K / 48K*

**v1.1 · Ported by PLASTIKELECTRIK · 2026**

![Platform](https://img.shields.io/badge/platform-ZX%20Spectrum%2048K%20%2F%20128K-red)
![CPU](https://img.shields.io/badge/CPU-Z80%20%40%203.5%20MHz-yellow)
![Formats](https://img.shields.io/badge/formats-TAP%20%7C%20TZX%20%7C%20Z80-blue)
![Built with](https://img.shields.io/badge/built%20with-z88dk%20%2B%20Z80%20asm-orange)
![License](https://img.shields.io/badge/license-GPL--3.0-green)
[![Donate](https://img.shields.io/badge/PayPal-Dona%20%2F%20Donate-00457C?logo=paypal)](https://paypal.me/plastikelectrik)

[Descargar](#-descargar) · [Cómo jugar](#-cómo-jugar) · [Controles](#-controles) · [Cómo funciona](#-cómo-funciona) · [Compilar](#-compilar) · [Donar](#-apoya-el-proyecto) · [English](#-english)

</div>

---

## 🔥 Qué es

**ZX DOOM** lleva la experiencia de DOOM a un ordenador de 8 bits de 1982: un **motor 3D por raycasting** escrito en C y **ensamblador Z80**, que recorre el primer nivel (E1M1) de **[Freedoom](https://freedoom.github.io/)** (la versión libre de DOOM), con paredes texturizadas, zombis, dos armas, HUD con cara del marine y **color en todo**.

No es una conversión literal del motor de id Software (eso es imposible en 48 KB y 3,5 MHz): es un motor nuevo pensado para el Spectrum que convierte automáticamente mapas, texturas y sprites desde el WAD de Freedoom.

<div align="center">
<img src="docs/img/gameplay2.png" width="384" alt="Disparando la pistola">
<img src="docs/img/gameplay3.png" width="384" alt="Con la escopeta">
</div>

## ✨ Características

- 🧱 **Raycaster texturizado** de 64 columnas × 128 líneas, con tramado ordenado de 8 niveles, niebla por distancia que conserva el contraste, bordes marcados y suelo y techo con degradado.
- 🎨 **Color por atributos**: cada textura tiene su color, BRIGHT de cerca y apagado de lejos; zombis verdes que se vuelven rojos al caer; fogonazo amarillo; el borde parpadea al disparar y al recibir daño.
- 🗺️ **Mapa E1M1 de Freedoom** convertido a una rejilla de 64×56 con 29 zombis y el interruptor de salida.
- 🔫 **Dos armas**: pistola y escopeta (tecla **M** para cambiar).
- 🧟 **IA de enemigos**: te detectan, persiguen, disparan y sufren dolor.
- 😠 **HUD completo**: salud, munición, muertes, arma y la cara del marine que cambia con la salud.
- 🔥 **Menú con fuego animado** (el clásico efecto de fuego) detrás de las opciones.
- 🕹️ **Todos los joysticks**: Kempston, Sinclair 1, Sinclair 2, Cursor/Protek/AGF y Fuller, más **teclado redefinible**.
- 🔊 **Sonido AY** en 128K y **beeper** en 48K (detección automática), con opción de silenciar.
- 📼 Pantalla de carga propia y formatos **TAP**, **TZX** y **Z80**.

## 📥 Descargar

| Archivo | Para qué |
|---|---|
| [`release/zxdoom.tap`](release/zxdoom.tap) | El más compatible: cualquier emulador o cargadores tipo DivMMC/esxDOS |
| [`release/zxdoom.tzx`](release/zxdoom.tzx) | Para reproducir como audio en un Spectrum real (TZXDuino, CASDuino, PlayTZX…) |
| [`release/zxdoom.z80`](release/zxdoom.z80) | Snapshot instantáneo (arranca sin cargar cinta) |

## 🎮 Cómo jugar

1. Abre `zxdoom.tap` en tu emulador (Fuse, ZEsarUX, SpecEmu, Spectaculator, Retro Virtual Machine…) o en tu sistema.
2. En un **128K** elige *Tape Loader*; en un **48K** escribe `LOAD ""` y pulsa ENTER.
3. Verás la pantalla de carga y después el menú con el fuego.
4. Pulsa **1** o **FUEGO** para empezar. Encuentra el **interruptor de salida verde** para completar el nivel.

### Menú

| Tecla | Opción |
|---|---|
| **1** | Empezar partida |
| **2** | Control: Teclado · Kempston · Sinclair 1 · Sinclair 2 · Cursor · Fuller |
| **3** | Redefinir teclas |
| **4** | Sonido ON / OFF |

## ⌨️ Controles

| Acción | Teclado (por defecto) | Sinclair 1 | Sinclair 2 | Cursor | Kempston / Fuller |
|---|---|---|---|---|---|
| Girar izquierda | **O** | 6 | 1 | 5 | ← |
| Girar derecha | **P** | 7 | 2 | 8 | → |
| Avanzar | **Q** | 9 | 4 | 7 | ↑ |
| Retroceder | **A** | 8 | 3 | 6 | ↓ |
| Disparar | **SPACE** | 0 | 5 | 0 | Fuego |
| Cambiar arma | **M** | — | — | — | — |
| Paso lateral izq. / der. | **Z** / **X** | — | — | — | — |

Las teclas del teclado están siempre activas junto al joystick elegido, y se pueden redefinir desde el menú.

## 🧠 Cómo funciona

### Del WAD a la cinta

![Pipeline](docs/img/pipeline.png)

`tools/convert.py` lee `freedoom1.wad` y genera `src/assets.h`. El mapa vectorial se **rasteriza** a casillas de 64 unidades con un *flood fill* desde la posición del jugador, que cruza solo las líneas transitables; las puertas cerradas pasan a ser suelo.

![Mapa](docs/img/map.png)

### Assets convertidos

![Assets](docs/img/assets.png)

### Un frame, paso a paso

![Raycasting](docs/img/raycast.png)

1. **Raycasting DDA** en ensamblador con código automodificable: un rayo por cada columna de 4 píxeles.
2. **Columnas texturizadas** dibujadas por una rutina Z80 que trama cada téxel según su tono y la distancia, y remarca con una línea el borde superior e inferior de cada pared.
3. **Color**: cada celda de 8×8 toma el color de la pared más cercana (techo, pared o suelo).
4. **Sprites** con prueba de profundidad por columna, arma superpuesta con máscara, y volcado al vídeo.

La altura de las paredes sale de una tabla precalculada (sin divisiones), y el tiempo se mide con una interrupción IM2 a 50 Hz, así que la velocidad de juego no depende de los fps.

### Memoria

![Memoria](docs/img/memory.png)

### Rendimiento

En un Spectrum real el motor va a **unos 3 fotogramas por segundo** en las zonas abiertas (algo más en pasillos). Es lo que da de sí un Z80 a 3,5 MHz texturizando 8.192 píxeles por frame, y la lógica del juego compensa la velocidad usando el reloj de 50 Hz.

## 📝 Novedades

- **v1.1**: mejor visualización sin perder velocidad. Tramado ordenado de 8 niveles, niebla por distancia que mantiene visibles las paredes lejanas, bordes marcados en las paredes, techo azul y suelo gris con degradado.
- **v1.0**: primera versión jugable (E1M1).

## 🛠️ Compilar

Requisitos: [z88dk](https://github.com/z88dk/z88dk) (`zcc`, `z88dk-zx0`), Python 3 con Pillow y `freedoom1.wad` (incluido en la [versión de Freedoom](https://github.com/freedoom/freedoom/releases)).

```sh
make WAD=/ruta/a/freedoom1.wad   # genera build/zxdoom.tap, .tzx y .z80
make test                         # prueba automática sin pantalla y capturas en build/shots
```

El repositorio ya incluye `src/assets.h` generado, así que basta con z88dk para recompilar el motor.

```
src/main.c          motor: raycaster, sprites, IA, HUD, menú, fuego (C + Z80 inline)
src/assets.h        datos generados desde Freedoom
tools/convert.py    conversor WAD -> Spectrum
tools/mapconv.py    rasterizador de mapas Doom a rejilla
tools/title.py      pantalla de carga original (.SCR)
tools/font.py       fuente 8x8 propia
tools/mkformats.py  genera TZX y Z80 a partir del TAP
tools/emu.py        arnés de pruebas Z80 sin pantalla (perfilado y capturas)
tools/docs_images.py figuras de este README
```

## 💛 Apoya el proyecto

Si te ha gustado ZX DOOM y quieres que siga creciendo (más niveles, más enemigos, música AY…), puedes invitarme a un café:

<div align="center">

[![Dona con PayPal](https://img.shields.io/badge/Dona%20con-PayPal-00457C?style=for-the-badge&logo=paypal)](https://paypal.me/plastikelectrik)

**[paypal.me/plastikelectrik](https://paypal.me/plastikelectrik)**

</div>

¡Gracias! Las estrellas ⭐ en GitHub y compartir el juego también ayudan muchísimo.

## 📜 Licencias y créditos

- **Código de ZX DOOM**: © 2026 Plastikelectrik, bajo la **GNU GPL v3** ([LICENSE](LICENSE)).
- **Mapa, texturas y sprites**: convertidos desde **[Freedoom](https://freedoom.github.io/)**, © los contribuidores de Freedoom, licencia BSD ([COPYING.freedoom](COPYING.freedoom)).
- **Pantalla de título, logotipo "ZX DOOM" y fuente**: arte original creado para este proyecto.
- Compilado con **[z88dk](https://github.com/z88dk/z88dk)**; la portada se comprime con ZX0 de Einar Saukas.
- Inspirado por **DOOM** de id Software, cuyo código fuente se publicó bajo la GPL.

> DOOM es una marca registrada de id Software LLC / ZeniMax Media. ZX DOOM es un proyecto de aficionado sin ánimo de lucro, sin afiliación con id Software, ZeniMax ni Bethesda, y no usa ningún dato del juego comercial.

---

## 🇬🇧 English

**ZX DOOM** is a DOOM-style first-person shooter for the **ZX Spectrum 128K** (it also runs on 48K). It uses a brand new **Z80 raycasting engine** (C + hand-written assembly) and plays the first level (E1M1) of **[Freedoom](https://freedoom.github.io/)**, with textured walls, zombies, pistol and shotgun, a full colour HUD with the marine's face, an animated fire title menu, AY sound on 128K / beeper on 48K, and support for **Kempston, Sinclair 1 & 2, Cursor/Protek/AGF and Fuller** joysticks plus **redefinable keys**.

**Load** `release/zxdoom.tap` (or `.tzx` / `.z80`) in any emulator or on real hardware. Default keys: **O/P** turn, **Q/A** move, **Z/X** strafe, **SPACE** fire, **M** switch weapon. Find the green exit switch!

**Build** with `make WAD=path/to/freedoom1.wad` (needs z88dk and Python 3 + Pillow). Code is **GPL-3.0**; game data is converted from Freedoom (**BSD**). Expect around 3 frames per second on real hardware; game speed is driven by the 50 Hz interrupt.

If you enjoy it, you can **[support the project on PayPal](https://paypal.me/plastikelectrik)**. Thank you!

<div align="center"><sub>Made with ❤️ and Z80 opcodes by Plastikelectrik · 2026</sub></div>
