# Third-party software and credits

ProsperoFront is an independent project. It is not made, endorsed or supported by Sony, by the MAME team or by the
authors of the emulators it starts. **It contains none of those emulators**: each is installed on its own, from its own
author, under its own licence.

## Licence of the whole

| Part | Licence |
| --- | --- |
| The sources in this repository, unless a file says otherwise | BSD-3-Clause |
| **The compiled program (`eboot.bin`, `service.elf`)** | **GPL-3.0-or-later**, because of the SDK and of the title runtime |
| Pictures of the consoles (`photos/`, `backgrounds/`, `consoles/`) | see [CREDITS.txt](CREDITS.txt): public domain, CC BY 2.0 or CC BY-SA 3.0, one by one |

The text of GPL-3.0 is in [LICENSE](LICENSE), that of BSD-3-Clause in `LICENSE-BSD-3-Clause.txt`. Every build has the
licences of its parts in its `licenses/` folder.

**Source code of a released build**: <https://github.com/SlopRviju/ProsperoFront> at the tag of that release, with the ProsperoArcade
submodule it names. The build script of ProsperoArcade downloads everything else at the versions below.

## What it is built from

| Project | Used for | Version | Licence |
| --- | --- | --- | --- |
| [ProsperoArcade](https://github.com/SlopRviju/ProsperoArcade) | screens, drawing, HTTPS client, title runtime | the submodule's commit | BSD-3-Clause, GPL-3.0-or-later (runtime) |
| [MAME](https://github.com/mamedev/mame), © 1997-2026 MAMEdev and contributors | reader of CHD disc images; `mame.tsv`, the list of its machines | tag `mame0289`, commit `f34f02505e32c1993c6a782b6814232cbfc74e36` | GPL-2.0-or-later as a whole; the files used are BSD-3-Clause |
| [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) by John Törnblom and contributors | compiler set-up, C and C++ libraries, system library stubs | v0.45 | GPL-3.0-or-later |
| [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) by Mihawk-99, with ps5-native-app-boilerplate code by BlackBearReloaded | converter from ELF to a PS5 module, signer, generator of `libc.prx`; no Sony file is used | commit `f410e67a0241b3e8edcdbcd2a9b285dfc4a412ed` | GPL-3.0-or-later |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) | HTTPS | 3.6.8 | Apache-2.0 or GPL-2.0-or-later |
| [FFmpeg](https://ffmpeg.org) by the FFmpeg developers: libavformat, libavcodec, libavutil, unmodified | videos of games | 8.1.4, built by `tools/build_ffmpeg.sh` without its GPL and non-free parts | LGPL-2.1-or-later |
| libc++, libc++abi, libunwind ([LLVM](https://llvm.org)), from the SDK | C++ library | SDK v0.45 | Apache-2.0 with LLVM exception |
| [Roboto](https://github.com/googlefonts/roboto), © Google | font | from MAME's sources | Apache-2.0 |
| uismall, MAME's pixel font | font | from MAME's sources | CC0 |
| [stb_image, stb_truetype](https://github.com/nothings/stb) by Sean Barrett | pictures and fonts | from MAME's sources | MIT or public domain |
| [RapidJSON](https://rapidjson.org), © THL A29 Limited, a Tencent company, and Milo Yip | JSON | from MAME's sources | MIT |
| [zlib](https://zlib.net) by Jean-loup Gailly and Mark Adler | zip files and discs | from MAME's sources | zlib |
| [Zstandard](https://facebook.github.io/zstd), © Meta Platforms | discs | from MAME's sources | BSD-3-Clause |
| [FLAC](https://xiph.org/flac), © Josh Coalson and Xiph.Org Foundation | discs | from MAME's sources | BSD-3-Clause |
| [LZMA SDK](https://www.7-zip.org/sdk.html) by Igor Pavlov | discs | from MAME's sources | public domain |
| [utf8proc](https://juliastrings.github.io/utf8proc) | text | from MAME's sources | MIT |

## Services used while running

Pictures and videos are downloaded one at a time, for the selected game and those next to it, and kept on the console. They belong to their authors and
publishers and are not part of this project.

- [ArcadeDB](https://adb.arcadeitalia.net) by Motoschifo: arcade pictures, videos and descriptions
- [libretro-thumbnails](https://github.com/libretro-thumbnails): console pictures
- [ps2-covers](https://github.com/xlenore/ps2-covers) by xlenore: PlayStation 2 covers
- [Resources](https://github.com/aldostools/Resources) for webMAN MOD and IRISMAN, by aldostools: PlayStation 3 covers

## The emulators it knows

| Emulator | PS5 port | Original project |
| --- | --- | --- |
| ProsperoArcade | same author as this project | [MAME](https://github.com/mamedev/mame) |
| Genesis Plus GX | [genplusgxPS5](https://github.com/MisterTemaki/genplusgxPS5) by MisterTemaki | [Genesis Plus GX](https://github.com/ekeeke/Genesis-Plus-GX) |
| Snes9x | [snes9xPS5](https://github.com/MisterTemaki/snes9xPS5) by MisterTemaki | [Snes9x](https://github.com/snes9xgit/snes9x) |
| FCEUmm | [fceummPS5](https://github.com/MisterTemaki/fceummPS5) by MisterTemaki | [FCEUmm](https://github.com/libretro/libretro-fceumm) |
| Beetle PCE | [beetlepcePS5](https://github.com/MisterTemaki/beetlepcePS5) by MisterTemaki | [Mednafen](https://mednafen.github.io) / [Beetle PCE](https://github.com/libretro/beetle-pce-libretro) |
| Stella | [stellaPS5](https://github.com/MisterTemaki/stellaPS5) by MisterTemaki | [Stella](https://github.com/stella-emu/stella) |
| FBNeo | [fbneo-ps5](https://github.com/MisterTemaki/fbneo-ps5) by MisterTemaki | [FinalBurn Neo](https://github.com/finalburnneo/FBNeo) |
| PS5SX2 | [PS5SX2](https://github.com/Swordpdf/PS5SX2) by Swordpdf | [PCSX2](https://github.com/PCSX2/pcsx2) |
| PS5SX3 | [PS5SX3](https://github.com/Swordpdf/PS5SX3) by Phillow, Bushigan and sword (Swordpdf) | [RPCS3](https://github.com/RPCS3/rpcs3) |

## Thanks

To Evan-Amos and the other photographers of Wikimedia Commons; to John Törnblom, Mihawk-99 and BlackBearReloaded for the
tools homebrew is made with; to aydencharles for [OnionHEN](https://github.com/aydencharles/onionHEN), to LightningMods and
the etaHEN contributors; to drakmor for [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus), whose sources show where the
console keeps a title's icon; to MisterTemaki, Phillow, Bushigan and sword for their emulators.

## Trademarks

PlayStation, PS2, PS3, PS5 and DualSense are trademarks of Sony Interactive Entertainment. MAME® is a registered trademark of
Gregory Ember. Names and pictures of consoles, games and companies belong to their owners, and are used only to say what
is what.
