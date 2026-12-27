# ProsperoFront

One place for all your emulators on a jailbroken PlayStation 5: pick a console, pick a game, and it starts in the right
emulator. When you leave the game you are back in the list, on the same game.

![The systems screen](docs/systems.jpg)
![A list of games](docs/games.jpg)
![The 3D theme](docs/3d.jpg)
![The themes that come with it](docs/themes.jpg)

- one screen for each console, with a real photograph of it
- box art or arcade cabinets, screenshots and descriptions, found by the name of the ROM or by the serial number of the disc
- [filters](#finding-a-game) by region, edition, drive, maker, year and more; search; favourites; recently played
- shows only the systems you have games for
- new emulators are added with a text file, without building anything
- a [3D look](#the-3d-theme) from the start: the consoles, boxes and cabinets stand on a stage, and the selected game's video fills the
  curved wall behind them
- [themes](#themes): colours, backgrounds, logo, fonts, buttons, and the icon on the home screen
- ProsperoArcade's [4K, CRT screen and bezels](#prosperoarcades-video-settings) chosen from here
- in English and Italian: it follows the console's language, or the one you choose in the [options](#options)

> **ProsperoFront includes no emulators, games, ROMs or BIOS files, and downloads none.** The emulators are separate apps
> by their own authors. Use only software you have the right to use.

## Contents

- [Requirements](#requirements)
- [Installation](#installation)
- [Supported emulators and folders](#supported-emulators-and-folders)
- [Setting up PlayStation 2](#setting-up-playstation-2)
- [Setting up PlayStation 3](#setting-up-playstation-3)
- [Controls](#controls)
- [Finding a game](#finding-a-game)
- [Options](#options)
- [ProsperoArcade's video settings](#prosperoarcades-video-settings)
- [Themes](#themes)
- [The 3D theme](#the-3d-theme)
- [Pictures](#pictures)
- [Adding an emulator](#adding-an-emulator)
- [Troubleshooting](#troubleshooting)
- [Building from source](#building-from-source)
- [Licence and credits](#licence-and-credits)

## Requirements

- A jailbroken PS5 that can start homebrew apps (title folders), with an ELF loader on port 9020 or 9021. Developed and
  tested on **firmware 11.40** with [OnionHEN](https://github.com/aydencharles/onionHEN).
- At least one of the emulators below, installed and working on its own.
- Your own games.

## Installation

1. Download `ProsperoFront-v1.3.0.zip` from the [Releases](../../releases) page and unpack it. You get a folder named
   `PPSA99290`.
2. Copy the whole folder to where your jailbreak looks for apps, for example `/data/homebrew/PPSA99290`.
3. Install the emulators you want, each following its own instructions, and **start each one once** to check that it works.
4. Copy your games to the folders in the table below.
5. Start the jailbreak, let it mount the app (ShadowMountPlus or your usual tool) and open **ProsperoFront**.

At start the app sends a small service, `service.elf`, to the console's ELF loader. The service lets the app see your
folders, starts the emulators and brings the frontend back after a game. It listens only to the console itself
(127.0.0.1, port 9147) and ends when the console is switched off.

To update, replace the `PPSA99290` folder. Favourites, settings and pictures are in `/data/prosperofront`.

## Supported emulators and folders

| Emulator | Title ID | Systems | Folders of the games |
| --- | --- | --- | --- |
| [ProsperoArcade](../../../ProsperoArcade) (MAME) | PPSA99289 | Arcade, Neo Geo, Capcom CPS, NAOMI, handhelds, consoles and computers | `/data/mame/roms`, `/data/roms`, `/mnt/usbN/mame/roms`, `/mnt/usbN/roms` |
| [FBNeo](https://github.com/MisterTemaki/fbneo-ps5) | PPSA99924 | Arcade | `/data/fbneo/roms` |
| [PS5SX2](https://github.com/Swordpdf/PS5SX2) | PPSA99203 | PlayStation 2 | `/data/PCSX2/games` |
| [PS5SX3](https://github.com/Swordpdf/PS5SX3) | PPSA99303 | PlayStation 3 | `/data/homebrew/PPSA99303/rpcs3/games`, and `PS3ISO`, `GAMES` or `PS3` in `/data` or on a USB drive |
| [Genesis Plus GX](https://github.com/MisterTemaki/genplusgxPS5) | PPSA99921 | Mega Drive / Genesis, Sega CD, Master System, Game Gear, SG-1000 | `/data/genplus/roms/<system>` |
| [Snes9x](https://github.com/MisterTemaki/snes9xPS5) | PPSA99922 | Super Nintendo | `/data/snes9x/roms` |
| [FCEUmm](https://github.com/MisterTemaki/fceummPS5) | PPSA99013 | NES, Famicom Disk System | `/data/fceumm/roms/<system>` |
| [Beetle PCE](https://github.com/MisterTemaki/beetlepcePS5) | PPSA99925 | PC Engine, SuperGrafx, PC Engine CD | `/data/pce/roms/<system>` |
| [Stella](https://github.com/MisterTemaki/stellaPS5) | PPSA99927 | Atari 2600, 5200, 7800, Lynx | `/data/stella/roms/<system>` |

- The same folders work on USB drives, for example `/mnt/usb0/genplus/roms/MegaDrive` (`usb0` to `usb8`).
- A folder with the name of the system in `/data/roms` works too, for example `/data/roms/SNES`.
- The names accepted for each system are the `folders` lines of the files in [emulators/](emulators).
- Games copied while ProsperoFront is open appear by themselves a few seconds after the copy ends. **OPTIONS → Look
  for games again** does it at once.
- A system without games is not shown.

## Setting up PlayStation 2

[PS5SX2](https://github.com/Swordpdf/PS5SX2) needs its own set-up first; follow its instructions. In short:

1. Install PS5SX2 and the helper it asks for, and put a PS2 BIOS dumped from your own console in `/data/PCSX2/bios`.
2. Put the games in `/data/PCSX2/games` or on a USB drive in `PCSX2/games`, `PS5SX2/games` or `games`. Formats: `.iso`,
   `.chd`, `.cso`, `.zso`.
3. Start one game from PS5SX2 itself. When that works, start it from ProsperoFront.

Covers are found by the serial number read from the disc image, so the name of the file does not matter.

PS5SX2 has its own way out of a game: it goes back to its own shelf. To return to ProsperoFront, close PS5SX2 from the
menu of the PS button.

## Setting up PlayStation 3

[PS5SX3](https://github.com/Swordpdf/PS5SX3) needs its own set-up first; follow its instructions. In short:

1. Copy PS5SX3 to `/data/homebrew/PPSA99303`, open it once, and let it install the PS3 firmware (`PS3UPDAT.PUP`, which you get
   from Sony).
2. Put the games in one of the folders of the table, **directly in it and not in a folder inside it**. A game is an `.iso`,
   with its `.dkey` beside it if it is encrypted, or a folder with `PS3_GAME` in it.
3. Start one game from PS5SX3 itself. When that works, start it from ProsperoFront.

- Games installed from packages (`.pkg`) are not shown here: PS5SX3 can't be asked to start them. Open them from its own menu.
- If you moved PS5SX3's data to another drive in its settings, ProsperoFront looks there too.
- PS5SX2 and PS5SX3 may share a `games` folder on a USB drive: PS2 and PS3 discs are told apart by what is in them.

At the end of a game PS5SX3 shows its own menu. Quit it, or close it from the menu of the PS button, and ProsperoFront comes
back.

## Controls

| Button | Systems | Games |
| --- | --- | --- |
| Cross | open the system | start the game |
| Left / right | change system | left: filters; right: [video settings](#prosperoarcades-video-settings) |
| L1 / R1 | five systems at a time | one page |
| L2 / R2 | five systems at a time | previous / next letter |
| Triangle | search all games | search this list |
| Square | | next picture; in the 3D theme, turn the box |
| OPTIONS | options | add to or remove from the favourites |
| Circle | quit | back to the systems |

How to leave a game depends on the emulator. In ProsperoArcade v1.2.0 or newer, OPTIONS +
touchpad click pauses the game and opens a menu: *Back to ProsperoFront* comes back here, *Change game* opens ProsperoArcade's
own list, which is quicker from one arcade game to another. In older versions the same buttons leave the game.

## Finding a game

**Lists of their own.** Beside the consoles, the first screen has *Played lately*, *Favourites* and *Every game*, with the
games of all systems together. They appear when there is something in them.

**Search.** Triangle opens a keyboard on the screen, for the title or the name of the ROM: in the first screen it looks through
every game, in a list through that list. The games found change as you type.

**Filters.** Press **left** in a list. Up and down choose a filter, left and right its value. Each list has those that make sense
for it, and they are remembered:

| List | Filters |
| --- | --- |
| ProsperoArcade's systems | games available or not, type, system, maker, year, emulation working or not, originals or clones, horizontal or vertical screen, disk (CHD), favourites |
| Consoles | favourites, region, edition, drive |
| FBNeo | favourites, system, maker, year, originals or clones, screen, drive |
| Lists of all systems | favourites, system, emulator, type, region, edition, drive |

An arcade game whose ROM is missing can be shown too, by changing the *Games* filter: ProsperoFront says which file it needs and
where it goes.

**Favourites.** OPTIONS on a game adds it or takes it away.

## Options

Press **OPTIONS** in the first screen; left, right or Cross change a line.

| Option | Meaning |
| --- | --- |
| Download covers and pictures | without it, nothing is downloaded: only pictures already on the console are shown |
| Come back here after a game | opens ProsperoFront again when the emulator closes |
| Language | the console's, English or Italian |
| Theme | [how the app looks](#themes) |
| Theme's icon on the home screen | uses the [theme's icon](#the-icon-on-the-home-screen) for the app, if it has one |
| Video of the selected game | only with the [3D theme](#the-3d-theme) |
| Look for games again | also reads your themes again |
| Information | emulators found or missing, how many games each has, state of the service, mistakes in your files |
| Credits | the people behind all this |

## ProsperoArcade's video settings

Press **right** in a list with ProsperoArcade games to choose, before starting one:

| Setting | Choices |
| --- | --- |
| Resolution | 4K, 1080p |
| Game picture | Sharp, Smooth, Rounded |
| Arcade screen | Off, Flat CRT, Curved CRT |
| Bezel | Off, On |

They count for all its games and are the same ones ProsperoArcade shows: they are kept in its `mame.ini`, so a change made
in a game (**OPTIONS + touchpad click**) is seen here too. Resolution and game picture need ProsperoArcade
v1.1.0 or newer, arcade screen and bezel v1.2.0 or newer. Other emulators do not have them.

## Themes

Choose one in **OPTIONS → Theme**, with left and right: the screen changes at once. Five come with the app: *3D*, *Neon*,
*Pocket Green*, *Amber Terminal* and *Daylight*. *3D* is the standard one, and *None* is the flat look of the first versions.
If you had saved options in an older version, your look stays as it was: choose *3D* to change it.

### Making your own

A theme is a folder in `/data/prosperofront/themes/`, copied there by FTP. Only `theme.ini` is needed; whatever is missing
stays as it is without a theme.

```
/data/prosperofront/themes/mytheme/
    theme.ini
    icon0.png                     the app's icon on the home screen, square, best at 512x512
    logo.png                      in place of the name at the top, up to 700x84 at 1080p
    regular.ttf  bold.ttf         fonts (.otf works too)
    backgrounds/megadrive.jpg     the background of a system (.jpg or .png, 1920x1080)
    backgrounds/default.jpg       that of all the others
    icons/megadrive.png           a picture in place of a system's label, up to 230x60
    buttons/cross.png             also circle, square and triangle, 42x42
```

```ini
[theme]
name       = My theme
author     = Me
logo       = MY GAME ROOM
corners    = 100
scan_lines = yes
stage      = no

[colors]
text       = #ffffff
soft       = #b9bdd0
ink        = #0b0c14
panel      = #12131e
shade      = #000000
star       = #ffd21f
alarm      = #ff5a5f
accent     = #ff3fb4
logo       = #7df9ff; #7f9cff; #ff3fb4
buttons    = #8fb6ff; #ff7b7b; #ffa8e0; #6fe7a0

[backgrounds]
dim        = 100
tint       = #b4cf3a

[system megadrive]
label      = GENESIS
color      = #ff0000
place      = hills
```

| Section | Key | Meaning |
| --- | --- | --- |
| `[theme]` | `name`, `author` | the name is what OPTIONS shows |
| | `logo` | the words at the top of the first screen |
| | `corners` | how round the corners are, from 0 (square) to 200; 100 is the original |
| | `scan_lines` | `yes` or `no`: the lines of an old television over the pictures of games |
| | `stage` | `yes` for the [3D stage](#the-3d-theme) in place of the flat screens |
| `[colors]` | `text`, `soft` | text, and less important text |
| | `accent` | the colour of what is selected. Without it, each system and game has its own |
| | `ink` | text on the accent colour |
| | `panel` | tiles and windows |
| | `shade` | what backgrounds fade into behind the text. With a light one, use a dark `text` |
| | `star`, `alarm` | favourites; warnings |
| | `logo` | one to seven colours for the big letters, from top to bottom |
| | `buttons` | cross, circle, square, triangle |
| `[backgrounds]` | `dim` | how much they are darkened behind the text, from 0 to 100 |
| | `tint` | all of them in the shades of one colour |
| | `colors` | one or two colours, top and bottom, in place of the photographs |
| `[system <id>]` | `label`, `color` | for one system |
| | `place` | what the wall of the 3D stage shows: `city`, `hills`, `sea` or `space` |

Colours are written `#rrggbb`. Comments go on a line of their own, after a `;`. The id of a system is the `id` in its emulator's file in [emulators/](emulators), and also `all`,
`recent` and `favourites`. A theme in your folder with the same name as one of the app's takes its place. The files of the five
themes in [themes/](themes) are good examples to start from.

What is wrong in a theme is left out, and said in **OPTIONS → Information** and in `/data/prosperofront/log.txt`. If the app
closes while it is starting with a theme, the next start is with *None*.

### The icon on the home screen

If the theme has an `icon0.png`, it becomes ProsperoFront's icon when you close the options, and the original comes back with
*3D*, *None* or by turning off **OPTIONS → Theme's icon on the home screen**.

- To change only the icon, make a theme with `icon0.png` and a `theme.ini` that has nothing but its `name`.
- The console keeps its own copy of the pictures: **the old icon may stay until you restart it**.
- Only ProsperoFront's own files are changed (`icon0.png` in `/user/appmeta/PPSA99290` and `/user/app/PPSA99290`). Installing the
  app again puts the original back; the theme's returns the next time you open the app.

## The 3D theme

This is the look ProsperoFront starts with. Another can be chosen in **OPTIONS → Theme**; for the simple flat screens, *None*.

- **Systems**: the consoles stand in a ring on a mirror floor, in front of a curved wall of lamps with an animated pixel-art
  landscape. Each system has its own.
- **Games**: console games are boxes, and **Square** turns the selected one to read its back. Arcade games are the photograph
  of their own cabinet, or, without one, a cabinet made with the game's marquee and screen.
- **Video**: stop on a game and its video is shown whole on the curved wall, without sound, and its colours go on to the edges
  of the screen. Games without a video have their screenshot there. Turn it off in **OPTIONS → Video of the selected game**.
- **Cabinets**: photographs of the real ones where ArcadeDB has them. The others are built from the game's own marquee or
  title screen, flyer and screenshot.

Videos of arcade games are downloaded from [ArcadeDB](https://adb.arcadeitalia.net), a few MB each, and kept with the
pictures. There is no such source for console games: add your own, as below.

If the console cannot keep up, the stage is drawn with less detail by itself.

## Pictures

They are downloaded for the selected game, and in the 3D theme for those next to it, and kept in `/data/prosperofront/media`. Downloads can be turned off in
OPTIONS. Only the name of the ROM or the serial number of the disc is sent, to
[ArcadeDB](https://adb.arcadeitalia.net), [libretro-thumbnails](https://github.com/libretro-thumbnails),
[ps2-covers](https://github.com/xlenore/ps2-covers) and [aldostools' Resources](https://github.com/aldostools/Resources).

Square goes through them. Console games have a box, a screenshot and a title screen; arcade games, which were never sold
in a box, have a screenshot, a title screen, the marquee, the cabinet and the flyer.

Your own pictures always come first:

| What | Where |
| --- | --- |
| Covers | `/data/prosperofront/media/<system id>/box/<name of the game's file>.png` (or `snap`, `title`) |
| Arcade games | `/data/prosperofront/media/mame/cabinet/<name of the ROM>.png` (or `snap`, `title`, `marquee`, `flyer`) |
| Videos | `/data/prosperofront/media/<system id>/video/<name of the game's file>.mp4`, `media/mame/video/<name of the ROM>.mp4` for arcade games: H.264, up to 96 MB, best below 720p |
| Consoles of the 3D theme | `/data/prosperofront/consoles/<system id>.png`, cut out on a transparent background |
| Backgrounds | `/data/prosperofront/backgrounds/<system id>.jpg` or `.png`, best at 1920x1080 |

The system id is the `id` in the emulator's file, for example `megadrive`.

## Adding an emulator

Write a text file in `/data/prosperofront/emulators/`, for example `mine.ini`, and start the app again. A file with the
same emulator `id` as one of the built-in ones replaces it.

```ini
[emulator]
id       = mine
name     = My emulator
title_id = PPSA12345
argument = {path}
folders  = /data/mine/roms; /mnt/usb*/mine/roms

[system]
id         = n64
name       = Nintendo 64
label      = N64
maker      = Nintendo
year       = 1996
color      = #40c060
folders    = N64; Nintendo 64
extensions = z64 n64 v64
thumbnails = Nintendo_-_Nintendo_64
```

The emulator has to start a game by itself: either it takes the path of the game as an argument, or it reads it from a
file. One that only has its own menu cannot be started on a game.

**`[emulator]`**

| Key | Meaning |
| --- | --- |
| `id`, `name` | a short name of your choice, and the name on the screen |
| `title_id` | the app to start |
| `argument` | what the app is started with; one line for each argument. `{path}` is the whole path of the game, `{rom}` and `{name}` its name without extension |
| `launch_file` | instead of an argument: file to write the path of the game in, before starting. With more than one, separated by `;`, the first whose folder exists is used |
| `launch_line` | what to write in that file when it is not just the path; one line for each. Besides the names above: `{file}` the game's file or folder, `{folder}` where it is, `{title}`, `{title_id}` the number of the disc, like `BLES00932` |
| `data`, `data_pointer` | folders where the emulator may keep its things, and a file with a `where = ` line that can name another. `{data}` at the start of `launch_file`, `folders` and `shared` stands for the first that exists |
| `restarts` | 1 if the emulator closes and opens itself again while it is in use |
| `folders` | folders searched with everything in them, separated by `;`. `/mnt/usb*` stands for every USB drive; `/.` at the end leaves out the subfolders |
| `shared` | folders of which only the subfolders named after a system are searched |

**`[system]`**, once for each system of the emulator

| Key | Meaning |
| --- | --- |
| `id`, `name`, `label`, `maker`, `year`, `color` | what the screen shows |
| `name_it` | the name when the app is in Italian, if it is another |
| `folders` | names of the folder of this system, separated by `;` |
| `extensions` | types of file, separated by spaces |
| `thumbnails` | name of a [libretro-thumbnails](https://github.com/libretro-thumbnails) repository, for the pictures |
| `serial_covers` | `https://` address of covers by disc serial number, with `{serial}` (`SLUS-20312`) or `{title_id}` (`SLUS20312`) in it |
| `game_folder` | a file, for example `PS3_GAME/PARAM.SFO`: a folder that has it is a game |
| `disc` | `ps3` if its `.iso` files are PlayStation 3 discs |
| `covers` | folders that already have covers |
| `background` | background to use, if not the one named after the `id` |
| `handheld` | 1 to keep the original proportions of the pictures |
| `order` | place among the systems |

## Troubleshooting

**No systems are shown.** No games were found. Check the folders above, then use OPTIONS → Look for games again.

**OPTIONS → Information says the service is missing.** The jailbreak was not running when the app started: start it, then
open the app again. If it goes on, add the title to `/data/OnionHEN/config.ini`, after the ones already there:

```ini
[app_jailbreak]
exact_title_ids=ITEM00001,NPXS39041,PKGI13337,PKGI12345,TOOL00001,PPSA99289,PPSA99290
```

The folders are then visible even without the service, but the frontend does not come back after a game.

**The emulator opens, but not the game.** Start the same game from the emulator itself. If it does not start there either,
the problem is the game or the emulator's set-up.

**No pictures.** The console needs an internet connection and the right date and time. Names close to the No-Intro and
Redump ones are found most often.

**Anything else.** The log is `/data/prosperofront/log.txt`: attach it when you open an issue here. Problems inside a game
belong to the emulator's own project.

## Building from source

Linux is needed; WSL works. ProsperoFront shares code and tools with ProsperoArcade, which is a submodule.

```bash
sudo apt-get install clang-18 lld-18 llvm-18 make python3 git wget unzip zlib1g-dev
git clone --recurse-submodules https://github.com/SlopRviju/ProsperoFront.git
cd ProsperoFront
QUICK=1 bash ProsperoArcade/tools/build.sh    # once: SDK, tools and libraries, with a tiny MAME
bash tools/build_frontend.sh                  # the app, in dist/PPSA99290
```

`bash tools/test_frontend.sh <folder>` runs the tests on a PC with made-up console folders, and leaves pictures of the
screens in the folder you name. `python3 tools/make_backgrounds.py <Edge or Chrome>` makes the backgrounds again,
with `consoles` in place of the browser the cut-out consoles of the 3D theme, and `python3 tools/make_themes.py` the icons of the
themes. `tools/build_ffmpeg.sh` downloads and builds the few parts of FFmpeg that are used; the other scripts call it when needed.

| Path | |
| --- | --- |
| `src/` | the app |
| `service/` | the service that starts the emulators |
| `emulators/` | the emulators it knows |
| `themes/` | the themes that come with it |
| `photos/`, `backgrounds/`, `consoles/` | photographs of the consoles, and the backgrounds and cut-outs made from them |
| `test/`, `tools/` | tests, build scripts |

## Licence and credits

ProsperoFront starts emulators written by other people and is built with other people's code. Thank you all.

### Emulators

They are not part of this project and are not included. Please support their authors.

| Emulator | PS5 port by | Original project |
| --- | --- | --- |
| [ProsperoArcade](https://github.com/SlopRviju/ProsperoArcade) | same author as this project | [MAME](https://github.com/mamedev/mame), by MAMEdev and contributors |
| [Genesis Plus GX](https://github.com/MisterTemaki/genplusgxPS5) | MisterTemaki | [Genesis Plus GX](https://github.com/ekeeke/Genesis-Plus-GX), by Eke-Eke, after Charles MacDonald's Genesis Plus |
| [Snes9x](https://github.com/MisterTemaki/snes9xPS5) | MisterTemaki | [Snes9x](https://github.com/snes9xgit/snes9x), by the Snes9x team |
| [FCEUmm](https://github.com/MisterTemaki/fceummPS5) | MisterTemaki | [FCEUmm](https://github.com/libretro/libretro-fceumm), by the FCEUmm and libretro teams |
| [Beetle PCE](https://github.com/MisterTemaki/beetlepcePS5) | MisterTemaki | [Mednafen](https://mednafen.github.io), and [Beetle PCE](https://github.com/libretro/beetle-pce-libretro) by libretro |
| [Stella](https://github.com/MisterTemaki/stellaPS5) | MisterTemaki | [Stella](https://github.com/stella-emu/stella), by the Stella team |
| [FBNeo](https://github.com/MisterTemaki/fbneo-ps5) | MisterTemaki | [FinalBurn Neo](https://github.com/finalburnneo/FBNeo), by the FBNeo team |
| [PS5SX2](https://github.com/Swordpdf/PS5SX2) | Swordpdf | [PCSX2](https://github.com/PCSX2/pcsx2), by the PCSX2 team |
| [PS5SX3](https://github.com/Swordpdf/PS5SX3) | Phillow, Bushigan and sword (Swordpdf) | [RPCS3](https://github.com/RPCS3/rpcs3), by the RPCS3 team |

### Code in the app

| Project | By | Used for | Licence |
| --- | --- | --- | --- |
| [MAME](https://github.com/mamedev/mame) | MAMEdev and contributors | reader of CHD discs, list of the arcade machines, pixel font | BSD-3-Clause files, CC0 font |
| [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) | John Törnblom and contributors | compiler set-up, C and C++ libraries, system library stubs | GPL-3.0-or-later |
| [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) | Mihawk-99 | converter from ELF to a PS5 module, signer, `libc.prx` generator | GPL-3.0-or-later |
| ps5-native-app-boilerplate, in PS5_Vulkan | BlackBearReloaded | the basis of the native app tooling | GPL-3.0-or-later |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) | the Mbed TLS contributors | HTTPS | Apache-2.0 or GPL-2.0-or-later |
| [LLVM](https://llvm.org) libc++, libc++abi, libunwind | the LLVM project | C++ library | Apache-2.0 with LLVM exception |
| [FFmpeg](https://ffmpeg.org) | the FFmpeg developers | videos of games | LGPL-2.1-or-later |
| [stb_image, stb_truetype](https://github.com/nothings/stb) | Sean Barrett | pictures and fonts | MIT or public domain |
| [RapidJSON](https://rapidjson.org) | Tencent and Milo Yip | JSON | MIT |
| [zlib](https://zlib.net) | Jean-loup Gailly and Mark Adler | zip files, discs, icons | zlib |
| [Zstandard](https://facebook.github.io/zstd) | Meta | discs | BSD-3-Clause |
| [FLAC](https://xiph.org/flac) | Josh Coalson and Xiph.Org | discs | BSD-3-Clause |
| [LZMA SDK](https://www.7-zip.org/sdk.html) | Igor Pavlov | discs | public domain |
| [utf8proc](https://juliastrings.github.io/utf8proc) | its contributors | text | MIT |
| [Roboto](https://github.com/googlefonts/roboto) | Google | font | Apache-2.0 |

### Pictures

- Consoles: photographs from Wikimedia Commons by **Evan-Amos**, Beeblebrox, Arcade Perfect, Joho345 and John Turner.
  [CREDITS.txt](CREDITS.txt) has the page and the licence of each one.
- Games, downloaded while you use the app: [ArcadeDB](https://adb.arcadeitalia.net) by Motoschifo (videos too),
  [libretro-thumbnails](https://github.com/libretro-thumbnails), [ps2-covers](https://github.com/xlenore/ps2-covers) by xlenore,
  [Resources for webMAN MOD](https://github.com/aldostools/Resources) by aldostools.

### Knowledge

- [OnionHEN](https://github.com/aydencharles/onionHEN) by aydencharles, and etaHEN by LightningMods and contributors: the
  jailbreak-on-demand request
- [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus) by drakmor, after VoidWhisper's ShadowMount: its sources show
  where the console keeps the icon of a title
- PS5SX2's and PS5SX3's sources show how they can be asked to start a game

### Licence

The sources are BSD-3-Clause. The compiled app also contains GPL-3.0-or-later code, so **the released builds are under
[GPL-3.0-or-later](LICENSE)**. [THIRD_PARTY.md](THIRD_PARTY.md) has the versions of everything, and every build has the licences
of its parts in `licenses/`. There is no warranty. The same credits are in the app, in OPTIONS → Credits.

Is your work here without your name, or with the wrong licence? Please open an issue and it will be corrected.
