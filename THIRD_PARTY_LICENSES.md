# Third-party licenses and credits

The project as a whole is distributed under the [PolyForm Noncommercial License 1.0.0](LICENSE). The parts below keep their own terms. The full texts are in [`licenses/`](licenses/) and, for source code, also beside each part.

Required Notice: Copyright (c) 2026 Matthew Stanley (gbarecomp, https://1379.tech)

## Not included

No ROM, BIOS, hack or mod is distributed here. The launcher can use a mod file the player downloaded, and recommends one with a link to its author's page (<https://www.romhacking.net/hacks/10314/>). That work belongs to its author, and this project's license grants no rights over it.

## Compiled into the program

| Component | Copyright | License | Text |
|---|---|---|---|
| gbarecomp (`engine/`) | Matthew Stanley and contributors | PolyForm Noncommercial 1.0.0, plus additional permissions | `LICENSE`, `licenses/gbarecomp-PERMISSIONS.md` |
| BIOS routines and e-Reader ported from mGBA (`engine/src/runtime/bios_hle.*`, `engine/src/gba/gba_ereader.cpp`) | Jeffrey Pfau and contributors | MPL-2.0. These files stay under MPL-2.0 and their source is in this repository | `licenses/MPL-2.0.txt` |
| Parts ported from JRickey/gba-recomp (list in `engine/THIRD_PARTY_ATTRIBUTION.md`) | Jrickey | MIT OR Apache-2.0 (MIT chosen here) | `licenses/MIT.txt` |
| recomp-net (`engine/external/recomp-net`) | recomp-net contributors | MIT | `licenses/recomp-net-LICENSE.txt` |
| rbengine (`engine/external/rbengine`) | retcomm-rbengine contributors | MIT | `licenses/rbengine-LICENSE.txt` |
| arm-recomp-core and the shared cores (`engine/external/`) | Matthew Stanley | MIT | `licenses/shared-cores-LICENSE.txt` |
| recomp-ui, the launcher (`recomp-ui/`) | recomp-ui contributors | MIT | `licenses/recomp-ui-LICENSE.txt` |
| libsodium 1.0.22 | Frank Denis | ISC | `licenses/libsodium-LICENSE.txt` |
| CPace | Frank Denis | BSD-2-Clause | `licenses/cpace-LICENSE.txt` |
| Dear ImGui 1.91.9b | Omar Cornut | MIT | `licenses/imgui-LICENSE.txt` |
| toml++ 3.4.0 (`engine/third_party/tomlpp`) | Mark Gillard | MIT | `licenses/MIT.txt` |
| stb_image, stb_image_write, stb_truetype | Sean Barrett | MIT or public domain | in each file |
| tinyfiledialogs | Guillaume Vareille | zlib | in the file |

## Libraries shipped beside the program (.dll)

They come unmodified from [MSYS2](https://packages.msys2.org/), which also publishes their source, and can be replaced by any compatible version.

| File | Copyright | License | Text |
|---|---|---|---|
| `SDL2.dll` (sdl2-compat), `SDL3.dll` | Sam Lantinga and contributors | zlib | `licenses/SDL3-LICENSE.txt`, `licenses/sdl2-compat-LICENSE.txt` |
| `libstdc++-6.dll`, `libgcc_s_seh-1.dll` | Free Software Foundation | GPL-3.0 with the GCC Runtime Library Exception | `licenses/GCC-RUNTIME-EXCEPTION.txt`, `licenses/GPL-3.0.txt` |
| `libwinpthread-1.dll` | mingw-w64 project | MIT and BSD-3-Clause | `licenses/winpthreads-COPYING.txt` |
| `libiconv-2.dll` | Free Software Foundation | LGPL-2.1-or-later. Source: <https://packages.msys2.org/base/mingw-w64-libiconv> | `licenses/libiconv-COPYING.LIB.txt` |

## Portable compiler (`compiler/` in the package)

The launcher runs these **separate programs** to compile the player's game on the player's PC. They are unmodified files from [MSYS2](https://packages.msys2.org/) (UCRT64) and are not linked into this project, which only starts them. `compiler/SOURCES.txt`, written when the package is made, lists the exact version of every one and the address of its complete corresponding source.

| Component | Copyright | License | Text |
|---|---|---|---|
| GCC (`cc1plus.exe`) | Free Software Foundation | GPL-3.0-or-later | `licenses/GPL-3.0.txt` |
| C++ library headers and GCC headers (`compiler/include`) | Free Software Foundation | GPL-3.0-or-later with the GCC Runtime Library Exception | `licenses/GCC-RUNTIME-EXCEPTION.txt` |
| GNU binutils (`as.exe`, `ld.exe`) | Free Software Foundation | GPL-3.0-or-later | `licenses/GPL-3.0.txt` |
| GMP, MPFR, MPC (`libgmp-10.dll`, `libmpfr-6.dll`, `libmpc-3.dll`) | Free Software Foundation and contributors | LGPL-3.0-or-later (GMP also GPL-2.0-or-later) | `licenses/LGPL-3.0.txt` |
| isl (`libisl-23.dll`) | Sven Verdoolaege and contributors | MIT | `licenses/MIT.txt` |
| Zstandard (`libzstd.dll`) | Meta Platforms, Inc. and affiliates | BSD-3-Clause (or GPL-2.0) | `licenses/zstd-LICENSE.txt` |
| zlib (`libz-1.dll`) | Jean-loup Gailly and Mark Adler | zlib | `licenses/zlib-LICENSE.txt` |
| gettext runtime (`libintl-8.dll`), libiconv (`libiconv-2.dll`) | Free Software Foundation | LGPL-2.1-or-later | `licenses/libiconv-COPYING.LIB.txt` |
| mingw-w64 headers, winpthreads | mingw-w64 project | public domain, MIT and BSD-style | `licenses/mingw-w64-COPYING.txt`, `licenses/winpthreads-COPYING.txt` |

The GCC Runtime Library Exception lets the compiled game keep its own terms: using this compiler does not put the result under the GPL.

## Fonts and pictures

| Asset | Copyright | License |
|---|---|---|
| Lato (`LatoLatin-*.ttf`) | Łukasz Dziedzic, Reserved Font Name "Lato" | SIL OFL 1.1, `licenses/OFL-1.1.txt` |
| Noto Sans Symbols 2 | The Noto Project Authors | SIL OFL 1.1, `licenses/OFL-1.1.txt` |
| Flags (`flags.png`, from Noto Color Emoji) | The Noto Project Authors | SIL OFL 1.1, `licenses/OFL-1.1.txt` |
| OpenMoji (`OpenMoji-black-glyf.ttf`) | OpenMoji Project | CC BY-SA 4.0, `licenses/CC-BY-SA-4.0.txt` |
| Launcher background, cover, logo, console and mark (`launcher/img`, `pad_gba.tga`, `brand_mark.tga`) | This project | PolyForm Noncommercial 1.0.0. Drawn from scratch by `tools/art.py` |

## Compatibility

- MIT, BSD, ISC, zlib and MPL-2.0 code may be part of a larger work under other terms, as long as notices stay and MPL-2.0 files stay available under MPL-2.0. Both conditions are met here.
- The LGPL and GPL-with-exception libraries are separate, replaceable `.dll` files.
- The engine's license allows noncommercial use only, so the combined project cannot be sold and cannot be relicensed as MIT or GPL.
- The compiler is under the GPL and LGPL. It is a set of separate programs shipped side by side with this project, not part of it. Whoever redistributes the package must keep `licenses/` and `compiler/SOURCES.txt` with it.
- No GPL-only code is part of the program itself. The optional GPL audio backend, the optional LGPL hqx filter and the mGBA test oracle of the upstream projects were left out of this repository.
