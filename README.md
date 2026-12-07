# ThunderMan

A native Windows port runtime for the **Sega Saturn release of Rayman (USA, T-17701G)**.

ThunderMan does not contain any game code, graphics, music or other data. You need
your own copy of the game as a CUE/BIN disc image. At start-up ThunderMan loads the
original program from that image and runs it on a native reimplementation of the
Saturn hardware (SH-2 CPUs, SCU, SMPC, CD block, VDP1, VDP2, SCSP), with a
high-level replacement for the BIOS. No BIOS image is needed.

> Not affiliated with, endorsed by or connected to Ubisoft or Sega. "Rayman" and
> "Sega Saturn" are trademarks of their respective owners and are used here only to
> identify the software this project is compatible with.

## Status

**Alpha.** The opening of the game plays well; later levels are still being tested.
Development is tracked in [CHANGELOG.md](CHANGELOG.md).

| Component | State |
|---|---|
| SH-2 interpreter (master and slave), on-chip DIVU/FRT/DMAC/INTC | done, unit-tested |
| HLE BIOS: boot, interrupt dispatch, system services, backup memory (saves) | done |
| CD block: commands, filters/partitions, ISO9660 file system, CD-DA playback | done |
| SCU: interrupts, DMA (direct/indirect), timers | done (DSP not yet) |
| SMPC: commands, INTBACK pad reading, RTC | done |
| VDP1: sprites, distorted quads, polygons, lines, colour calculation | done (software) |
| VDP2: NBG0-3 cell/bitmap, scroll/zoom, line scroll, priorities, colour calc/offset | done (software) |
| 68EC000 sound CPU (Musashi) + SCSP synthesis, effect DSP, CD-DA mix | done |
| VDP2 rotation layers, windows | planned |
| Launcher / in-game menu, input remapping, Xbox controllers, cheats, saves manager | done |
| Picture: Vulkan/D3D12/D3D11/OpenGL, sharp bilinear, Scale2x/3x/4x, scanlines, 4:3 | done |
| Enhancements: widescreen, high-resolution rendering, save states | planned |

Current progress: the game boots, plays its menus and the world map, and runs the
first level with music, sound and graphics. Only the opening of the game has been
tested so far.

## Usage

1. Download `ThunderMan-x.y.z-windows-x64.zip` from [Releases](../../releases) and extract it.
2. Run `ThunderMan.exe`. On **Home**, click *Choose disc...* and pick the game's
   `.cue` file (it is remembered), then press **Play**.
3. During play, **Esc** (keyboard) or **View** (Xbox controller) opens the menu and
   pauses the game. Press it again, or choose Resume, to go back.

Menu pages:

| Page | What it does |
|---|---|
| Home | Disc image, last session, Play / Resume / Reset / Quit game, quick filter choice |
| Settings | Window size, fullscreen, renderer (Vulkan by default), VSync, FPS counter, upscaling filter, aspect ratio, integer scaling, scanlines, volume, music volume, CD speed |
| Controls | Rebind every button for keyboard and controller, stick dead zone |
| Saves | Saves in the internal backup memory: delete, back up, restore |
| Cheats | Infinite lives, infinite health, super jump |

Settings live in `thunderman.ini` and saves in `saves\` next to `ThunderMan.exe`.

Command line: `ThunderMan.exe [disc.cue] [--play] [--scale N] [--fullscreen]
[--cd-speed X] [--saves DIR] [--headless N] [--log cd,hle,...]`.

### Default controls

| Saturn | In Rayman | Keyboard | Xbox controller |
|---|---|---|---|
| D-pad | Move | Arrow keys | D-pad / left stick |
| C | Jump | C | A |
| A | Punch | Z | X |
| B | | X | B |
| X / Y / Z | | A / S / D | LT / Y / RT |
| L / R | | Q / W | LB / RB |
| Start | Pause | Enter | Menu |
| *Menu* | ThunderMan menu | Esc | View |
| *Fast forward* | | Tab (hold) | Right stick press (hold) |

F11 or Alt+Enter toggles fullscreen.

## Building

Requirements: Visual Studio 2022 or newer (MSVC), CMake 3.24+, Ninja. SDL3, Dear ImGui
and Musashi are fetched automatically.

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

`build.ps1` does the same from a plain PowerShell prompt.

## Releases

Every version is published on the Releases page. To cut one, bump `VERSION`, add a
`CHANGELOG.md` entry, then tag `vX.Y.Z` and push the tag. CI builds, tests and
uploads the Windows package.

## Tools

- `tools/disc.py`: lists or extracts the ISO9660 file system of a Saturn CUE/BIN.
- `tools/sh2dis.py`: a small SH-2 disassembler used for reverse engineering.

## License

MIT for the ThunderMan source code. See [LICENSE](LICENSE).

## Third-party software

ThunderMan links [SDL3](https://github.com/libsdl-org/SDL) (zlib licence),
[Dear ImGui](https://github.com/ocornut/imgui) (MIT licence) and the
[Musashi](https://github.com/kstenerud/Musashi) 68000 core (MIT licence, includes
SoftFloat). See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md); the release zip
includes their original licence files in `licenses/`.
