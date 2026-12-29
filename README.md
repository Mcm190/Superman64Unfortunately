# Superman 64 Recompiled 

*It's a bird. It's a plane. It's an awful, awwwwwwful game.*

A fan\*-made recompilation project for **Superman: The New Superman Adventures** (1999), originally developed by Titus Software. It is not a good game. I cannot stress that enough. You should not have played it in 1999. You should not play it today. 4k, 120fps, ultra-wide support does nothing to improve this. Nothing can improve this.

**Why Recompile Superman 64?**

Because video game preservation shouldn't be reserved exclusively for good games.

**Critical Acclaim**

Here is what the critics had to say about the original game:

> *“This is easily the worst game I’ve ever played.”*
>
> ***— Joe Fielder, [GameSpot](https://www.gamespot.com/reviews/superman-review/1900-2545277/), 1999 — 1.3/10***

> *“Do not buy this piece of garbage.”*
>
> ***— Matt Casamassina, IGN, 1999 — 3.4/10*** *(quoted by Looper)*

> *“An utterly hopeless, consistently appalling leper of a ‘game’, Bordering on the illegal.”*
>
> ***— Tim Weaver, N64 Magazine, issue 31, 1999 — 14%*** *([archived review verdict](https://archive.org/download/n64magazineukcollection/N64%20Magazine%2031%20-%20August%201999%20%28UK%29%20%28preliminary%20version%29.pdf))*

> *“Even Lex Luthor wouldn’t enforce a fate like this on Supes.”*
>
> ***— Game Informer, 1999 — 1.25/10*** *(review archive; reproduced quotation)*

## A Legacy That Endures

Time has done remarkably little to rehabilitate its reputation.

> *“Awkward, ugly and almost physically painful to play”*
>
> ***— The Guardian, 2018***

> *“polygonal dog feces”*
>
> ***— GamesRadar+***, *describing the game's visual presentation*

> *“Superman for N64 is a video game, I guess”*
>
> ***— [Destructoid](https://www.destructoid.com/?p=284693), 2021***, *article headline*

## Review Scores

| Publication | Original score |
|---|---:|
| Game Informer | [1.25/10](https://en.wikipedia.org/wiki/Superman_64#Reception) |
| GameSpot | [1.3/10](https://www.gamespot.com/reviews/superman-review/1900-2545277/) |
| N64 Magazine | [14%](https://archive.org/download/n64magazineukcollection/N64%20Magazine%2031%20-%20August%201999%20%28UK%29%20%28preliminary%20version%29.pdf) |
| IGN | [3.4/10](https://en.wikipedia.org/wiki/Superman_64#Reception) |
| **GameRankings aggregate (15 reviews)** | **[22.9%](https://www.guinnessworldrecords.com/world-records/89089-lowest-rated-superhero-videogame)** |

Sources: the reviews and archives linked above, contemporary score listings ([Wikipedia: Superman 64 – Reception](https://en.wikipedia.org/wiki/Superman_64#Reception)), and [Guinness World Records](https://www.guinnessworldrecords.com/world-records/89089-lowest-rated-superhero-videogame).

## An Official World Record

Not content with merely receiving terrible reviews, Superman 64 earned official recognition from **Guinness World Records** as the **lowest-rated superhero videogame**, with a GameRankings average of **22.9% across 15 reviews**.

[View the official Guinness World Records entry.](https://www.guinnessworldrecords.com/world-records/89089-lowest-rated-superhero-videogame)

## Screenshots

Metropolis, now with a horizon. The draw distance goes up to the whole map, and the fog is optional.

![Superman on a rooftop with the full Metropolis skyline visible across the water, at 16:9](docs/images/metropolis-skyline.jpg)

![Superman flying through the rings in the first mission](docs/images/rings.jpg)

Ultrawide is supported: the picture widens instead of stretching, and the black bars are gone.

![The same rooftop in an ultrawide window](docs/images/ultrawide.jpg)

![The main menu](docs/images/title-menu.jpg)

The first time it starts, it asks for your ROM and builds the game from it:

![The setup window asking for the Superman (Europe) ROM, with a Browse button](docs/images/setup.png)

The PC options live in the game's own menus (OPTIONS on the main menu, and the pause menu), look like the rest of the game, and change things instantly:

![The PC OPTIONS screen: resolution, aspect ratio, fullscreen, frame rate, anti-aliasing, fog, draw distance and rumble](docs/images/pc-options.jpg)

## Download and play

1. Get the latest release from the [Releases page](../../releases/latest):
   - **Windows:** `Superman64Recompiled-<version>-windows-x64.zip`. Unzip it anywhere and run `Superman64Recompiled.exe`.
   - **Linux:** `Superman64Recompiled-<version>-x86_64.AppImage`. Make it executable (`chmod +x`) and run it.
2. The first time, it asks for your ROM: click **Browse...** or drop the file on the window. It needs **Superman (Europe) (En,Fr,De,Es,It,Nl)**, as `.z64`, `.n64` or `.v64`. The US version isn't supported yet.
3. It then translates and compiles the game code for your PC. That takes 15 seconds to a few minutes, once. After that it goes straight into the game.

No game code or data comes with the download. Everything is built on your machine from the ROM you provide, so you need your own copy of the game.

Saves (Controller Pak) and settings are kept in `%APPDATA%\Superman64Recompiled` on Windows and `~/.local/share/Superman64Recompiled` on Linux.

On Linux, use the AppImage rather than running the Windows version under Wine or Proton. The compiler that builds the game code can't run under Wine yet.

## Features

- Native Windows and Linux builds of the game, made by static recompilation ([N64Recomp](https://github.com/N64Recomp/N64Recomp)), rendered with [RT64](https://github.com/rt64/rt64) (Direct3D 12 or Vulkan).
- Any resolution up to 4K, with up to 8x MSAA.
- 16:9 by default, plus ultrawide. The HUD stays in a 16:9 frame, and the letterbox bars are removed.
- Frame rate: 60 fps by default, or the original 25 or 120.
- Fog on or off.
- Draw distance in four steps: the game's own, twice that, three times that, or **FULL**, which draws the whole map. The further it goes, the more your PC has to draw, so go down a step if the frame rate drops.
- Controller support with rumble, plus keyboard and mouse.
- Controller Pak saves.
- A native **PC OPTIONS** menu in both the main menu and the pause menu, sharing the same settings. Changes apply instantly with no restart.
- RecompLauncher Easy Setup (`recomplauncher.json`, headless `--prepare`, `RECOMPLAUNCHER_DATA`) and Recomp Achievements support.
- F11 or Alt+Enter toggles fullscreen.

### Default controls

| N64 | Controller | Keyboard |
|---|---|---|
| Stick | Left stick | W A S D |
| A | A / Cross | Space |
| B | X / Square | Left Shift |
| Z | Left trigger | Q |
| R | Right trigger | E |
| L | Left shoulder | R |
| Start | Start | Enter |
| C buttons | Right stick | Arrow keys |
| D-pad | D-pad | 1 2 3 4 |

Remappable controls are on the [roadmap](docs/ROADMAP.md).

## Building from source

You need CMake, Ninja, clang, SDL2, and GTK 3 (for the file picker on Linux). The [release workflow](.github/workflows/release.yml) shows the full set of steps for both platforms.

```sh
git clone --recursive https://github.com/Mcm190/Superman64Unfortunately.git
cd Superman64Unfortunately
tools/apply_patches.sh
cmake -S tools/recomp-tools -B build/recomp-tools -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/recomp-tools --target N64RecompCLI RSPRecomp
# zig 0.17.0 in build/zig (from https://ziglang.org/download/)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
      -DSUPERMAN64_RECOMP_TOOLS=$PWD/build/recomp-tools/N64Recomp
cmake --build build
./build/Superman64Recompiled
```

The Windows build is cross-compiled from Linux with zig (`cmake/zig-windows.cmake`, plus `tools/fetch_win_deps.sh` for SDL2).

## Licence

GPL-3.0 (see `LICENSE`), because parts of the runtime are adapted from [Zelda64Recomp](https://github.com/Zelda64Recomp/Zelda64Recomp) and use [N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime). The bundled components and their licences are listed in `THIRD-PARTY-NOTICES.md`. Superman 64 itself is not included and is not covered by this licence.

---

*All review quotations refer to the original Nintendo 64 release, not this recompilation project. This is an unofficial fan project and is not affiliated with or endorsed by the original rights holders.*

*\*I am not a fan*
