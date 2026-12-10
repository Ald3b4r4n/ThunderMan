# ThunderMan

A native Windows and Android port runtime for the **Sega Saturn release of Rayman (USA, T-17701G)**.

ThunderMan does not contain any game code, graphics, music or other data. You need
your own copy of the game as a CUE/BIN disc image. At start-up ThunderMan loads the
original program from that image and runs it on a native reimplementation of the
Saturn hardware (SH-2 CPUs, SCU, SMPC, CD block, VDP1, VDP2, SCSP), with a
high-level replacement for the BIOS. No BIOS image is needed.

> Not affiliated with, endorsed by or connected to Ubisoft or Sega. "Rayman" and
> "Sega Saturn" are trademarks of their respective owners and are used here only to
> identify the software this project is compatible with.

## Status

**1.0.** The game plays from the start through the levels tested so far (The Dream
Forest included) on Windows and Android. Development is tracked in
[CHANGELOG.md](CHANGELOG.md).

| Component | State |
|---|---|
| SH-2 interpreter (master and slave), on-chip DIVU/FRT/DMAC/INTC | done, unit-tested |
| HLE BIOS: boot, interrupt dispatch, system services, backup memory (saves) | done |
| CD block: commands, filters/partitions, ISO9660 file system, CD-DA playback | done |
| SCU: interrupts, DMA (direct/indirect), timers | done (DSP not yet) |
| SMPC: commands, INTBACK pad reading, RTC | done |
| VDP1: sprites, distorted quads, polygons, lines, colour calculation | done (software) |
| VDP2: NBG0-3 cell/bitmap, scroll/zoom, line and vertical cell scroll, mosaic, windows (rectangle, line, sprite), shadows, priorities, colour calc/offset | done (software, unit-tested) |
| 68EC000 sound CPU (Musashi) + SCSP synthesis, effect DSP, CD-DA mix | done |
| VDP2 rotation layers, line colour screen | planned (Rayman does not use them in the parts tested) |
| Launcher / in-game menu, input remapping, Xbox controllers, cheats, saves manager | done |
| Android (arm64): touch controls, Bluetooth/USB controllers, the same menu and options | done (beta) |
| Picture: Vulkan/D3D12/D3D11/OpenGL, sharp bilinear, Scale2x/3x/4x, scanlines, 4:3 | done |
| GPU shader filters: xBR, AMD FSR 1 (EASU + RCAS), CRT | done (Vulkan) |
| Save states (8 slots + automatic resume point + the start of each map), whole level maps, live minimap, world map, Electoon cage tracker, arrow to the next cage | done |
| Progress: cages, 1-ups, maps finished, deaths, map timer and best times, restart map | done |
| Rewind (up to 60 s), run-ahead (1 frame), vibration on hits, screenshots | done |
| Enhancements: widescreen, high-resolution rendering | planned |

Current progress: the game boots, plays its menus and the world map, and runs its
levels with music, sound and graphics. Not every level has been played through yet:
please report anything that looks or sounds wrong.

## Usage

1. Download `ThunderMan-x.y.z-windows-x64.zip` from [Releases](../../releases) and extract it.
2. Run `ThunderMan.exe`. On **Home**, click *Choose disc...* and pick the game's
   `.cue` file (it is remembered), then press **Play**.
3. During play, **Esc** (keyboard) or **View** (Xbox controller) opens the menu and
   pauses the game. Press it again, or choose Resume, to go back.

Menu pages:

| Page | What it does |
|---|---|
| Home | Disc image, last session, Play / Continue / Resume / Reset / Quit game / Screenshot, quick filter choice |
| Save states | Resume point and 8 slots with pictures: save, load, delete; the start of each map, with its picture |
| Map | The whole map of the level being played (zoom with the wheel, the triggers or the + and - buttons, pan, camera and Rayman marker), its Electoon cages (opened or still to find, marked on the map), photographers, magicians, exit signs, 1-ups, power-ups and golden fists, *Play from the start of this map*, the world map with every map drawn so far and the cages of each level, and a Progress tab (cages, 1-ups, maps finished, best times, deaths, per level and per map) |
| Cheats | God mode, infinite lives, infinite health, all powers, golden fist, screen follows Rayman, safe spikes, walk through walls, infinite helicopter, double jump, super jump (1.2x / 1.5x / 2x / 3x) |
| Saves | Saves in the internal backup memory: delete, back up, restore |
| Controls | Rebind every button for keyboard and controller, stick dead zone |
| Settings | Window size, fullscreen, renderer (GPU/Vulkan by default), VSync, FPS counter, upscaling filter, FSR sharpness, CRT mask, aspect ratio, integer scaling, scanlines, volume, music volume, rewind and its length, run-ahead, vibration on hits, power saver and half frame rate (Android), frame skip, CD speed, resume point, start of each map, map markers, arrow to the nearest cage, map timer |

Settings live in `thunderman.ini` and saves in `saves\` next to `ThunderMan.exe`:
game saves (backup memory), `saves\states\` (save states; `saves\states\maps\`
holds the start of each map), `saves\maps\` (one PNG per level map) and
`saves\screenshots\`.

### Picture filters

| Filter | Renderer | What it does |
|---|---|---|
| Pixel | any | Nearest neighbour: hard square pixels |
| Smooth | any | Bilinear |
| Sharp | any | Sharp bilinear: whole-pixel scaling, soft edges only between pixels (default) |
| Scale2x / 3x / 4x | any | Pixel-art upscalers (EPX family), done on the CPU |
| xBR | GPU | xBR level 2 edge interpolation, a shader on the graphics card |
| FSR | GPU | AMD FidelityFX Super Resolution 1: EASU upscaling, then RCAS sharpening (sharpness in Settings) |
| CRT | GPU | Scanlines and an aperture-grille mask (strength in Settings) |

The GPU filters run as Vulkan shaders through SDL's GPU renderer. Choosing one
switches the renderer to *gpu* automatically. If Vulkan is not available the picture
falls back to sharp bilinear. DLSS is not supported: it needs NVIDIA's SDK and is
made for 3D games with motion vectors, which a 2D Saturn game does not have.

### Save states and maps

- **F5** saves a state in the current slot, **F9** loads it, **M** opens the map.
  Controller buttons for them can be set on the Controls page.
- When you leave a game (Quit game, closing the window) ThunderMan stores a
  *resume point*. Home then shows **Continue**, which starts the disc and puts you
  back at that exact moment. It can be turned off in Settings.
- The level map is drawn whole a moment after a level map starts, from the game's
  own block map, so it is complete before you explore it. Maps are kept across
  sessions; maps saved by versions before 1.1 (drawn as you explored) are replaced
  by the whole map the next time you enter them.
- The map page counts the level's six Electoon cages: how many are opened, and one
  chip per cage saying which map of the level it is in and where (a tap centres the
  map on it). Cages are marked on the map: closed ones pulse in yellow, opened ones
  have a green tick. The world map shows the count for every level and every map.
  Where the cages are comes from the disc's level files; which are opened, from the
  game's own memory: the cage objects of the map being played (so a cage shows as
  opened the moment it breaks) and the bits the game keeps for every map.
- While you play, a **minimap** in the top right corner of the picture shows the
  whole map with Rayman moving on it live, the part of the level on screen and the
  map's cages, with the level's cage count under it. A long level shows the part
  around Rayman. A click or a tap on it opens the map page. Settings > Display >
  Minimap turns it off or changes its size; **N** (or a controller button bound in
  Controls) shows or hides it while playing, and so does holding the touch **MAP**
  button for half a second.
- The map and the minimap also mark the photographers (checkpoints, blue camera),
  the magician who opens a bonus level (purple hat) and the exit sign at the end of
  each map (orange "!"). They come from the disc's level files too.
- They can also show the 1-ups (green heart; the ones already taken are left out),
  the power-ups (red cross; the big one that adds a hit point has a gold ring) and
  the golden fists (gold). Each kind has a switch: tap its name under the map, or
  Settings > Display.
- **Start of each map**: entering a map keeps a state of its start (packed, about
  1.5 MB each, one per map, replaced each time). The map page then has *Play from
  the start of this map*, also for a map opened from the world map (its picture
  has a green play badge): to go back for a missed cage or practise a hard part.
  Settings > Save states turns it off or deletes them. The Save states page lists
  them with their pictures.
- **F6** (or a bound controller button, or holding the touch **LOAD** button for
  0.6 s, or *Restart this map* on Home) restarts the map being played from its start.
- While a map still has a closed cage, an **arrow** at the edge of the picture points
  to the nearest one ("3 screens"); on screen it gets a pulsing ring. Settings >
  Display > *Arrow to the nearest cage* turns it off.
- **Progress** (a tab of the map page): cages, 1-ups taken, maps visited and
  finished, deaths, and per level and per map the best time. Every visit to a map
  is timed in game time; it is finished when the game goes on to the next map or
  you leave it at its exit sign. A run that used rewind or a save state is not a
  best time. Settings > Display > *Map timer* shows the clock while you play. The
  numbers are kept in `saves\stats.txt`.
- **Backspace** (hold) rewinds: the last 20 seconds of play are kept (10 to 60 in
  Settings > Play) and the game runs backwards, twice as fast, while you hold it.
  A fall into a pit is undone in a second. Rewind can be turned off in Settings.
- **F12** saves the game picture as a PNG in `saves\screenshots\` (the in-game
  menu's Home page has a *Screenshot* button too).
- Settings > Play > *Run-ahead* shows the frame the game would draw next and rolls
  back, which removes one frame of input lag. It runs every frame about two and a
  half times, so it is off by default, and it turns itself off (with a message)
  when the device cannot keep up.
- *Vibration on hits* shakes the controller (or the phone) when Rayman is hit, and
  harder when he loses a life.
- The resume point is also refreshed every 5 minutes of play.
- Save states are packed (about a third of their 5 MB); states saved by older
  versions still load.

Command line: `ThunderMan.exe [disc.cue] [--play] [--scale N] [--fullscreen]
[--cd-speed X] [--saves DIR] [--headless N] [--log cd,hle,...]`.

### Default controls

| Saturn | In Rayman | Keyboard | Xbox controller |
|---|---|---|---|
| D-pad | Move | Arrow keys | D-pad / left stick |
| C | Jump | C | A |
| B | Punch (hold to charge) | X | X |
| A | Action (plant a seed) | Z | B |
| X / Y / Z | | A / S / D | LT / Y / RT |
| L / R | | Q / W | LB / RB |
| Start | Pause | Enter | Menu |
| *Menu* | ThunderMan menu | Esc | View |
| *Fast forward* | | Tab (hold) | Right stick press (hold) |
| *Save state / load state* | | F5 / F9 | (unbound) |
| *Restart map* | | F6 | (unbound) |
| *Map* | | M | (unbound) |
| *Rewind* | | Backspace (hold) | Left stick press (hold) |
| *Screenshot* | | F12 | (unbound) |

F11 or Alt+Enter toggles fullscreen.

### Android

1. Install `ThunderMan-x.y.z-android-arm64.apk` (Android 8.0 or newer, 64-bit ARM).
2. Copy the game's `.cue` and `.bin` files to one folder of the phone's storage.
3. Open ThunderMan, tap *Choose disc...*, allow access to files when asked (Android
   shows its "All files access" screen), then pick the `.cue` file.
4. Play with the on-screen controls or a Bluetooth/USB controller. The D-pad is on
   the left, in its place; a thumb anywhere around it steers it (Settings > Touch
   controls > Floating D-pad makes it go where the thumb lands instead). The six
   buttons are in two rows on the right (X Y Z over A B C, as on the Saturn pad), L and R above
   them, START under the picture; Menu, quick save and quick load ("SAVE 1" / "LOAD 1"
   under them name the slot; the button turns green or blue with a tick, and the
   phone buzzes, when it worked; holding LOAD for 0.6 s restarts the map) are in the top-left corner, rewind (hold it), picture mode and fast
   forward in the top-right one. The touch controls hide while a controller is used
   and come back on a touch. Size (overall, and for the D-pad, the buttons and the
   small buttons on their own), opacity, lighting, height, vibration and a
   drag-and-drop layout editor are in Settings > Touch controls. The Back button
   opens the menu. The **MAP** button (after quick load) opens the level map with
   its cages; held for half a second it shows or hides the minimap. It can be turned
   off in Settings > Touch controls. Screenshots
   (Home > Screenshot in the in-game menu) go to the phone's gallery, in
   Pictures/ThunderMan.

New versions install from inside the app: at start it looks at this project's
GitHub releases, and Home shows a card with *Download and install* when a newer APK
is out (About > Updates checks by hand). Android asks once to allow ThunderMan to
install apps, then asks to confirm each update. Nothing else goes online.

Settings, saves, save states and maps are kept in
`Android/data/io.github.ald3b4r4n.thunderman/files` (removed if the app is
uninstalled). Leaving the app keeps a resume point, so Android closing it in the
background loses nothing.

**Power saver** (Settings > Play): when the phone gets hot (battery at 43 °C or
more, or Android saying it is heating up) run-ahead is turned off and the light
Sharp filter replaces the heavier ones until it is back under 40 °C; a message says
when it starts and stops. It can also be Off or Always on. With *Show FPS* on, the
battery temperature is shown next to the frame rate, with ECO while the saver is on.
*Half frame rate* goes further when the phone is very hot (46 °C, or Android saying
the heat is severe): every other frame is emulated but not drawn, so the GPU does
half the work while the game keeps its speed and sound (ECO ½). It can also be
Never, or on whenever the saver is.

**Frame skip** (Settings > Play, Auto by default): on a phone too slow to emulate
and draw 60 frames a second, the game would slow down and its sound stutter.
Instead, when most frames of 2 seconds take too long, only 1 picture in 2 (then 1
in 3 if still needed) is drawn; the game keeps its full speed and smooth sound,
and the pictures that are drawn are exactly the normal ones. It goes back to
every picture when the device can afford it again. Off keeps every picture.

## Building

Requirements: Visual Studio 2022 or newer (MSVC), CMake 3.24+, Ninja. SDL3, Dear ImGui
and Musashi are fetched automatically.

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

`build.ps1` does the same from a plain PowerShell prompt.

Android APK: JDK 17 and the Android SDK with platform 35, build tools 35.0.0,
NDK 28.2.13676358 and CMake 3.31.6 (`ANDROID_HOME` / `android/local.properties`).
Build the Windows version first: its `build\m68kmake.exe` generates the 68000
tables and its downloaded sources are reused. Then:

```
cd android
gradlew assembleRelease
```

The APK lands in `android/app/build/outputs/apk/release`. It is signed with the key
named in `%USERPROFILE%\.android\thunderman-signing.properties` (`storeFile`,
`storePassword`, `keyAlias`, `keyPassword`), or with the debug key when that file
is missing. Keys never go in the repository.

## Releases

Every version is published on the Releases page. To cut one, bump `VERSION`, add a
`CHANGELOG.md` entry, then tag `vX.Y.Z` and push the tag. CI builds, tests and
uploads the Windows package. If a run fails for reasons outside the project, run
the *build* workflow again by hand (Actions > build > Run workflow) with the tag: it
builds that tag and creates the release, or replaces its Windows zip if the release
is already there. The Android APK is attached to the same release with a
`ThunderMan-x.y.z-android-arm64.apk.sha256` file next to it: the in-app updater
picks the newest release with an APK and checks the download against that file.

## Tools

- `tools/disc.py`: lists or extracts the ISO9660 file system of a Saturn CUE/BIN.
- `tools/sh2dis.py`: a small SH-2 disassembler used for reverse engineering.
- `tools/build_shaders.py`: compiles `shaders/*.frag` (GLSL) to SPIR-V and writes
  `src/frontend/gpu_shaders.h`. The generated header is committed, so a normal build
  needs no shader compiler. It works with `glslangValidator`, `glslc` or `impellerc`.

## License

MIT for the ThunderMan source code. See [LICENSE](LICENSE).

## Third-party software

ThunderMan links [SDL3](https://github.com/libsdl-org/SDL) (zlib licence),
[Dear ImGui](https://github.com/ocornut/imgui) (MIT licence) and the
[Musashi](https://github.com/kstenerud/Musashi) 68000 core (MIT licence, includes
SoftFloat). The FSR shader is a port of AMD FidelityFX Super Resolution 1 (MIT) and
the xBR shader follows Hyllian's xBR algorithm (MIT). See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md); the release zip
includes their original licence files in `licenses/`.
