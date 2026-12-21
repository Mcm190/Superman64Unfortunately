# Third-party components

Superman 64 Recompiled is licensed under the GNU General Public License v3.0 (`LICENSE`). It contains no game
code or data: the game code is built on the player's machine from their own ROM.

| Component | Use | Licence |
|---|---|---|
| [N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime) | runtime (librecomp, ultramodern) | GPL-3.0 (`LICENSE`) |
| [Zelda64Recomp](https://github.com/Zelda64Recomp/Zelda64Recomp) | parts of the audio, window and renderer glue are adapted from it | GPL-3.0 (`LICENSE`) |
| [N64Recomp](https://github.com/N64Recomp/N64Recomp) | N64Recomp and RSPRecomp, shipped in `builder/` | MIT (`licenses/N64Recomp-MIT.txt`) |
| [RT64](https://github.com/rt64/rt64) | renderer | MIT (`licenses/RT64-MIT.txt`) |
| [SDL2](https://libsdl.org) | windowing, input, audio | zlib (`licenses/SDL2-zlib.txt`) |
| [nativefiledialog-extended](https://github.com/btzy/nativefiledialog-extended) | the ROM file picker | zlib (`licenses/nativefiledialog-extended-zlib.txt`) |
| [Recomp Achievements](https://github.com/RecompLauncher/RecompAchievements) | achievement SDK for RecompLauncher | Recomp Achievements License 1.0 (`licenses/RecompAchievements-License-1.0.txt`) |
| [rcheevos](https://github.com/RetroAchievements/rcheevos) | memory rule evaluation (bundled with Recomp Achievements) | MIT (`licenses/rcheevos-MIT.txt`) |
| [cJSON](https://github.com/DaveGamble/cJSON) | JSON parsing for the achievement channel | MIT (`licenses/cJSON-MIT.txt`) |
| [zig](https://ziglang.org) | compiles the game code, shipped in `builder/zig` with its own licence files | MIT (`licenses/zig-MIT.txt`); its bundled LLVM, libc and C++ runtime sources carry their own licences inside `builder/zig/lib` |

RT64 and N64Recomp include further third-party code under their own licences (see their repositories).
