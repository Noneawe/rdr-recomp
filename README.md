# Red Dead Revolver, recompiled for Linux and Android

An unofficial native port of the Xbox version of Red Dead Revolver (Europe disc, En/Fr/De/Es/It), made by static recompilation: the game's machine code is translated to C and compiled for x86-64 and arm64. No emulator.

![Chapter 1 on Linux](docs/screenshots/linux-story.jpg)

| Linux | Android |
|---|---|
| ![](docs/screenshots/linux-menu.jpg) | ![](docs/screenshots/android-menu.jpg) |
| ![](docs/screenshots/linux-journal.jpg) | ![](docs/screenshots/android-scene.jpg) |
| ![](docs/screenshots/linux-showdown.jpg) | ![](docs/screenshots/android-story.jpg) |

The red bar shows only during automated tests. The first chapter is dark by design.

## State

Works on Linux: films, menus, cut scenes, walking and shooting in the first chapter, Showdown for two players on a split screen (four of its maps tried), and the settings menu (F1, or Back+Start on a pad). The picture is the game's own 16:9; 4:3 is in the settings menu.

Works on Android: films, menus, cut scenes and the first chapter, with touch controls.

Averages over 10 s at render scale 1x; the game's limit is 60 fps, and 30 in cut scenes:

| Device | First chapter, on foot | Split screen |
|---|---|---|
| PC with an Intel Pentium N6000 | 44-57 | 45-57 |
| Redmi Note 11 Pro (Helio G96, Mali-G57) | 40-58 | not tried |
| Xiaomi phone with a Snapdragon SM7635 | 59-60 | not tried |

Not checked: story chapters after the first, the other Showdown maps, saves with progress, long sessions, a real pad, real touches, other editions of the disc. There is no online play.

A later chapter may reach a function the analysis did not find; the game then stops with a line `[ICALL] Failed` in its log.

## Install on Android

1. Install the APK from Releases (Android 13 or newer, arm64, Vulkan 1.1).
2. Unpack the disc image of **your own** copy into a folder named `game_files` (`default.xbe` directly inside). `bik50`, `dashupdate.xbe` and `update.xbe` may be left out: 3.0 GB remain.
3. **Start the app once first**, so that it makes its own folder, then copy the files:
   `adb push game_files /sdcard/Android/data/local.rdr/files/`

No game data is in this repository or in the APK. Saves are in `saves/` beside `game_files`.

Touch: a floating stick on each half (move, camera), LT aims, RT fires, and every other button of the pad. Pause, the settings menu and BACK are at the bottom.

## Build

You need your own disc in `game_files/`, Python with `capstone`, CMake and Ninja.

1. `./regen.sh --disasm` translates `default.xbe` to C in `src/recomp/gen/`, which is not in the repository.
2. Linux: put SDL2, Vulkan and glslang (static) in `deps/{include,lib}`, then
   `cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release && ninja -C build/linux rdr`, and run `./build/bin/rdr` from this folder.
3. Android: SDL2 and glslang come from Takedawn's `tools/android/fetch-deps.sh`; then `android/build-apk.sh`.

`RDR_PGO=gen` builds a version that records a profile, `use` (the default) compiles after one. The Android profile is `pgo/android.profdata`; the one for GCC belongs to one machine's folders, so make your own.

`run-test.sh` (Linux) plays on a copy of the saves; `android/bench.sh` plays the first chapter on the phone and measures it, with saves of its own.

`RDR_ARGS="unlockall"` hands the game its own start parameters, which the console never gave it: it opens characters and the journal, not later chapters.

## What the game needed

- The 4-sample back buffer: the game switches its ordinary buffer to 4 samples a pixel to fill the screen with a quarter of the coordinates. Without it there is a ghost picture over the scene (`aa4()` in `xboxrecomp/src/d3d/nv2a_pb_vulkan.c`).
- Jump tables of up to 2048 entries: the level scripts are one `switch` with 575 cases.
- The controllers' real port numbers, or the first pad is player 3.
- A lock for the game's sound thread, which relied on the console having one processor.
- Speed: the guest's registers in one structure, the x87 stack behind a pointer, and a profile recorded in play on each platform.
- Functions the analysis does not find (`config/seed_functions.json`, `config/extra_functions.json`).

The game, the renderer, the vertex work and the sound run on separate cores. The renderer sets the pace.

## Thanks to

This port exists because of:

- **[xboxrecomp](https://github.com/sp00nznet/xboxrecomp)** by sp00nznet and its [contributors](xboxrecomp/CONTRIBUTORS.md): the Xbox recompiler and runtime.
- **[Takedawn](https://github.com/xenophobentx/takedawn)** by xenophobentx and contributors: the Burnout 3 port that showed the way, and [its fork of xboxrecomp](https://github.com/xenophobentx/xboxrecomp) with the Vulkan renderer, settings menu, touch controls and Android support used here.
- **[xemu](https://github.com/xemu-project/xemu)**: the sound processor and GPU register code.
- **SDL2, glslang, Dear ImGui**: window, input, shaders and the menu.
- **Rockstar San Diego**: the game.

Written with AI assistance (Claude).

## Licence

MIT, as xboxrecomp ([LICENSE](LICENSE)); the parts from xemu are LGPL-2.1-or-later ([NOTICE](NOTICE)). Not affiliated with or endorsed by Rockstar Games or Microsoft. Red Dead Revolver is a trademark of its owner.
