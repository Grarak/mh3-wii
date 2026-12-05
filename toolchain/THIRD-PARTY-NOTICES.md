# Third-Party Notices

This project's translator and WiiCompiled-derived runtime are licensed under the GNU General
Public License v3.0 (see [`../LICENSE`](../LICENSE)). The embedded multiplayer server
(`runtime/src/net/local_server*`) is licensed under the GNU Affero General Public License v3.0 or
later (see [`../LICENSE-AGPL-3.0`](../LICENSE-AGPL-3.0)). The repository incorporates, links
against, or derives from the third-party components listed below; each remains under its own
license and copyright.

Nothing listed here is Nintendo or Capcom intellectual property. This project ships no game code,
assets, or data of any kind — see the [README](../README.md).

---

## Bundled or derived in this repository

### MH3 Server Project (MH3SP) - AGPL-3.0-or-later

Copyright (C) 2021-2025 MH3SP Server Project.
The embedded ad hoc / local multiplayer server (`runtime/src/net/local_server.h`,
`local_server.cpp`, `local_server_ids.inc`, `local_server_natneg.cpp`, `local_server_posix.cpp`)
is a C++ port of MH3SP's OPN, LMP, and FMP servers and stays under `AGPL-3.0-or-later`
(full license text in [`../LICENSE-AGPL-3.0`](../LICENSE-AGPL-3.0)). The community server CA
certificate (`runtime/src/net/mh3sp_ca.inc`) also comes from MH3SP.
Source: <https://github.com/sepalani/MH3SP>

### aurora - MIT

Copyright (c) 2022 Luke Street.
Source: <https://github.com/encounter/aurora> — vendored in `aurora-main/`, license text at
`aurora-main/LICENSE`.

Aurora itself vendors:

- **magic_enum** 0.7.2 — MIT, Copyright (c) 2019-2021 Daniil Goncharov.
  `aurora-main/include/magic_enum.hpp`.
  Source: <https://github.com/Neargye/magic_enum>
- **libogc-derived SRAM structures** — zlib-style license, Copyright (c) Michael Wiedenbauer
  (shagkur) and Dave Murphy (WinterMute). `aurora-main/lib/card/SRAM.hpp`.
  Source: <https://github.com/devkitPro/libogc>

### Dolphin Emulator - GPL-2.0-or-later and reference

Copyright (c) Dolphin Emulator Project.
Source: <https://github.com/dolphin-emu/dolphin>

- `runtime/include/isa/ppc_isa_float.h` and `runtime/native/mh3_model_view.c` contain
  Dolphin-derived routines marked `SPDX-License-Identifier: GPL-2.0-or-later`.
- Dolphin was also used extensively as a behavioural reference for Wii hardware, IOS, RSO, and
  RVZ/WIA handling.

### Azahar (PS Vita Clang toolchain) - GPL-2.0-or-later

`cmake/toolchains/vita-clang.cmake` is adapted from Azahar's
`CMakeModules/toolchain-vita-clang.cmake`.

### GNU Binutils / VitaSDK linker script - FSF permissive notice

Copyright (C) 2014-2024 Free Software Foundation, Inc.
`runtime/vita/ldscript.ld` is derived from VitaSDK's `armelf.xc` (GNU binutils) with changes for
LLD and `vita-elf-create`.

### stb_dxt.h & stb_truetype.h - Public Domain / MIT

- `stb_dxt.h` (v1.12) — Fabian Giesen and Sean Barrett (used offline by `scripts/vita_texture_pack.cpp`).
- `stb_truetype.h` (v1.26) — Sean Barrett / RAD Game Tools (used for launcher and custom translation font rasterization).
Source: <https://github.com/nothings/stb>

### libbzip2 1.0.8 - bzip2 license (BSD-style)

Copyright (C) 1996-2019 Julian R Seward.
The disc image decoder (`runtime/src/rom_decoder.cpp`) decompresses bzip2 RVZ/WIA groups with
the library sources of the official `bzip2-1.0.8.tar.gz` (SHA-256
`ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269`), unmodified, vendored in
`runtime/third_party/bzip2`.
Source: <https://sourceware.org/bzip2/>. Full license text: `runtime/third_party/bzip2/LICENSE`.

### LZMA SDK 25.01 decoders - Public Domain

Igor Pavlov. The disc image decoder's LZMA and LZMA2 decompression uses `LzmaDec` and `Lzma2Dec`
with their headers from the 7-Zip 25.01 source release (`7z2501-src.tar.xz`, SHA-256
`ed087f83ee789c1ea5f39c464c55a5c9d4008deb0efe900814f2df262b82c36e`), unmodified, vendored in
`runtime/third_party/lzma`. Each file states that it is in the public domain.
Source: <https://www.7-zip.org/sdk.html>

### compiler-builtins 0.1.160 memory helpers - MIT AND Apache-2.0 WITH LLVM-exception

Copyright (c) The Rust Project contributors.
`runtime/vita/aeabi_memory.c` is a C port of the ARM EABI memory helpers (`src/arm.rs`) and
generic memory routines (`src/mem/impls.rs`).
Source and license texts: <https://github.com/rust-lang/compiler-builtins> (`LICENSE.txt`).

### YamlDotNet - MIT

Copyright (c) Antoine Aubry and contributors.
Referenced by `toolchain/translator/src/Translator.Core` and `Translator.Cli`.
Source: <https://github.com/aaubry/YamlDotNet>

### nod - MIT OR Apache-2.0 (reference & build tool)

Copyright (c) Luke Street.
The disc image decoder reproduces nod's disc/partition stream reads without linking nod; `nodtool`
is used at build time to extract the disc for translation. The RVZ junk generator follows
Dolphin's `docs/WiaAndRvz.md` (CC0-1.0).
Source: <https://github.com/encounter/nod>

---

## Fetched at build time

These are pinned in `aurora-main/extern/CMakeLists.txt` and `aurora-main/cmake/AuroraSDL3Provider.cmake`
with checked SHA-256 hashes (not stored in this repository):

| Component | Version | License | Upstream |
| --- | --- | --- | --- |
| SDL | 3.4.4 | zlib | <https://github.com/libsdl-org/SDL> |
| Dear ImGui | 1.91.9b-docking | MIT | <https://github.com/ocornut/imgui> |
| {fmt} | 11.1.4 | MIT | <https://github.com/fmtlib/fmt> |
| xxHash | 0.8.3 | BSD-2-Clause | <https://github.com/Cyan4973/xxHash> |
| zlib | 1.3.2 | zlib | <https://github.com/madler/zlib> |
| libpng | 1.6.58 | PNG Reference Library License v2 | <https://github.com/pnggroup/libpng> |
| FreeType | 2.14.3 | **FreeType License (FTL)** — see below | <https://freetype.org/> |
| Zstandard | 1.5.7 | **BSD-3-Clause** — see below | <https://github.com/facebook/zstd> |
| SQLite | 3.51.3 amalgamation | Public domain | <https://sqlite.org/> |

### Dual-licensed components — elections made by this project

- **FreeType** is offered under the FreeType License (FTL) or GPL-2.0. **This project elects the
  FreeType License.**

  > Portions of this software are copyright © 2026 The FreeType Project (www.freetype.org).
  > All rights reserved.

- **Zstandard** is offered under BSD-3-Clause or GPL-2.0. **This project elects BSD-3-Clause.**
  Copyright (c) Meta Platforms, Inc. and affiliates.

---

## Development and test dependencies

Not redistributed in release builds:

| Component | License |
| --- | --- |
| GoogleTest 1.17.0 (Aurora unit tests) | BSD-3-Clause |
| xUnit.net 2.4.2, xunit.runner.visualstudio 2.4.5 | Apache-2.0 |
| Microsoft.NET.Test.Sdk 17.6.0 | MIT |
| coverlet.collector 6.0.0 | MIT |
| .NET 8 SDK | MIT |

---

## Reference material

- [WiiBrew](https://wiibrew.org/wiki/) — Wii hardware and IOS documentation.

---

If you believe a component is missing or misattributed here, please open an issue.
