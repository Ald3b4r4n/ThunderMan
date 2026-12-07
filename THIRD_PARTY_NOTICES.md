# Third-party notices

ThunderMan's own code is under the MIT licence (see LICENSE). The Windows build also
contains the following components. Their original licence texts are copied into the
`licenses/` folder of every release zip by the CI build.

| Component | Version | Licence | Source |
|---|---|---|---|
| SDL3 | release-3.4.22 | zlib | https://github.com/libsdl-org/SDL (the Android Java files in `android/app/src/main/java/org/libsdl/app` are SDL's, unchanged) |
| Musashi 68000 emulator | 313ebf1 | MIT | https://github.com/kstenerud/Musashi |
| SoftFloat (bundled with Musashi) | release 2 | SoftFloat licence (permissive) | https://github.com/kstenerud/Musashi/tree/master/softfloat |
| Dear ImGui | v1.92.9 | MIT | https://github.com/ocornut/imgui |
| AMD FidelityFX Super Resolution 1 (EASU, RCAS), ported to GLSL | 1.0 | MIT | https://github.com/GPUOpen-Effects/FidelityFX-FSR |
| xBR algorithm by Hyllian, reimplemented in GLSL | level 2 | MIT | https://github.com/libretro/glsl-shaders/tree/master/xbr |

The FSR and xBR licence texts are in the `licenses/` folder of this repository.

The shaders are compiled to SPIR-V ahead of time with `tools/build_shaders.py`; the
result (`src/frontend/gpu_shaders.h`) is part of the source tree. The shader compiler
is a build tool only and is not distributed with ThunderMan.

The menu uses the Segoe UI fonts installed with Windows; they are loaded from the
system at run time and are not distributed with ThunderMan.
