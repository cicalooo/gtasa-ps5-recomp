# The PlayStation 5 layer: where its parts come from

Adapted from [griches/PS5_Burnout3](https://github.com/griches/PS5_Burnout3)
(its `ps5/` folder and `ps5/patches/xboxrecomp.patch`), under the licences
that project gives them:

| Here | There | Licence |
| --- | --- | --- |
| `src/platform.c`, `src/platform.h` | `ps5/src/` (Copyright (C) 2026 Mihawk) | MIT |
| `src/shims.c`, `src/paths.c`, `src/codecopy.c`, `src/startup.c` (rewritten for this game) | `ps5/src/` | MIT |
| `stubs/libSceMouse_stub.c`, `include/alloca.h` | `ps5/stubs/`, `ps5/include/` | MIT |
| `cmake/ps5-game.cmake`, `cmake/sdl2/`, `cmake/glslang/` | `ps5/cmake/` | MIT |
| `tools/setup-sdk.sh`, `setup-sdl.sh`, `setup-glslang.sh`, `cc-init-array.sh`, `link-title.sh`, `build.sh` | `ps5/tools/` | MIT |
| `sdl/*.c`, `patches/sdl.patch` | `ps5/sdl/`, `ps5/patches/sdl.patch` | Zlib, as SDL |
| `patches/xboxrecomp/0020-*`, `0021-*` (register file, FreeBSD fault decoding, direct memory) | `ps5/patches/xboxrecomp.patch` | MIT, as xboxrecomp |

Written here: `include/malloc.h`, `tools/deps.sh`, `tools/vk-trampolines.py`,
`tools/deploy.sh`, `tools/package.sh`, `tools/make-title-art.py` and the art it made
(`sce_sys/icon0.png`, `pic0.dds`, `pic1.dds`: original, no game art), `sce_sys/param.json`
(from the reference's layout), `src/install.c`, `src/install_screen.c`, `src/screen_vk.c`
the installer payload `payload/installer/`, the bundle payload `payload/bundle/` (its
deflate decoder written from RFC 1951; ShadowMountPlus's scan request from that
project's API documentation, no code from it), `payload/common/` and
`tools/make_bundle.py` (MIT; the launch calls are the console's, as payloads that start
titles use them; the install screen draws with SDL's 8x8 test font, zlib,
`src/hostui/font8x8.h`).

MIT licence text, for the parts above under it:

> Permission is hereby granted, free of charge, to any person obtaining a copy
> of this software and associated documentation files (the "Software"), to deal
> in the Software without restriction, including without limitation the rights
> to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
> copies of the Software, and to permit persons to whom the Software is
> furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all
> copies or substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
> IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
> FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
> AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
> LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
> OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
> SOFTWARE.

## What a built title links

The title links GPL-3.0-or-later parts: the payload SDK's platform layer
(`libps5platform.a`, mihawk-99/PS5_PayloadSDK) and PS5_Vulkan's generated
`libc.prx` and link recipe. A built `eboot.bin` is therefore GPL-3.0 as
built; `link-title.sh` puts the licences and a `SOURCE.txt` beside it. The
translated game code comes from the player's own `default.xbe` and is not
part of any source here.
