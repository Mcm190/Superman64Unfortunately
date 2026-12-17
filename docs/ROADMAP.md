# Superman 64 Recomp — Roadmap & Notes

Static recompilation of *Superman* (N64, Titus 1999) to native C for Linux and Windows,
using N64Recomp + N64ModernRuntime + RT64. Users supply their own ROM; no game data is
ever committed (see `.gitignore`).

## Distribution model (decided 2026-12-17)

Same model as FASTFusion-Recomp: **no game code is shipped**, in the repo or in releases.

1. The user opens the exe (Windows) or AppImage (Linux) and points it at their ROM.
2. The app checks the ROM's hash (XXH3-64 `0x3E8B510170497993` for EU).
3. It recompiles the ROM to C in-process with N64Recomp (linked as a library) and RSPRecomp, using our committed symbol, config and patch files.
4. It compiles that C with a bundled **Zig** (`zig cc`) into a game module (`.so`/`.dll`) in the app's data folder.
5. The host (runtime + RT64 + UI) loads the module and starts the game. Later runs skip straight to step 5.

For developers, the build statically links `generated/` into the exe (current CMake), which is faster to iterate on.

## Target ROM

| ROM | Size | SHA-1 | Notes |
|---|---|---|---|
| Superman (Europe) (En,Fr,De,Es,It,Nl) | 8 MiB | `326378f4c05ca48b69d29ca1c72ab8e19b6ee10d` | **Primary target** (final retail code) |
| Superman (USA) (Beta) (1998-09-06) | 12 MiB | `2b12793230e8a3add22619f51075cb7ca9fc5e2e` | Reference only / cross-checking |

USA retail (`NSPE`) is not available locally. If obtained, it could become the primary target.

## Initial ROM analysis (EU)

- Big-endian `.z64`, CIC-6102 boot code (crc32 of 0x40..0x1000 = `0x90bb6cb5`).
- Header entry point `0x80000400`, ROM `0x1000`.
- Entry stub clears BSS `0x800E0CC0` with size `0x67520`, sets `sp = 0x800EC3B0`, jumps to `0x80004820`.
  - The main segment is ROM `0x1000`–`0xE18C0`. CPU code ends at ROM `0xD4C50` (VRAM `0x800D4050`). RSP microcode text follows (including **F3DEX 1.23**, which RT64 supports), then `.data`.
- No MIO0/Yay0/Yaz0 compression headers. There are 28 `78 DA` (zlib) signatures, so check later for zlib-packed assets or overlays.
- High-entropy region at ~`0x340000`–`0x7C0000` is probably compressed assets or audio.
- No `@(#)` libultra version strings. Identify the libultra version by signature matching (e.g. from `ultralib` builds).
- USA beta: BSS `0x800D4350`/`0xD5AD0`, entry `0x800045F0` (a different layout, so its symbols don't transfer directly).

## Code segments (confirmed)

| Segment | ROM | VRAM | Notes |
|---|---|---|---|
| main | `0x1000`–`0xE18C0` | `0x80000400` | BSS `0x800E0CC0`+`0x67520` |
| seg2 | `0xE18C0`–`0xF47A0` | `0x801481E0` | DMA'd at boot (`0x80004A20`), right after main BSS |
| ovl_8026B000 | `0x1CA4F0`–`0x1CD660` | `0x8026B000` | DMA'd at `0x8001C05C`, entered via `jal 0x8026CBA0` |

- `func_80000FC0` = `dma_copy(rom_start, vram, size)`.
- Segment table at VRAM `0x8016035C` (ROM `0x104F4C`, inside the blob loaded to `0x8015EBA0`) holds `{rom_start, rom_end, vram_start, vram_end}` entries. All other entries are data: segmented `0x02xxxxxx`/`0x06xxxxxx` level and object data, plus RAM buffers.
- No other ROM region contains CPU code (checked via `jr $ra` clusters).

## No existing decomp

No Superman 64 decompilation exists, so all symbols must be generated from scratch.
VPW64 Recomp (`reference/vpw64recomp`, local-only, unlicensed, so read but do not copy) followed the same route (splat → symbols), so it is our closest template.

## Milestones

1. [~] Toolchain: N64Recomp built (clang/Ninja). A full existing recomp has not been built yet.
2. [x] splat config for EU ROM (`config/superman64.eu.yaml`): 3 code segments, 1086 functions
3. [~] Function symbols: splat boundaries done (`tools/gen_symbols.py`). **Next: libultra identification** (renames)
4. [x] N64Recomp runs clean (`config/superman64.eu.toml`), and all generated C compiles with clang.
   17 privileged-instruction functions are *temporarily* stubbed, pending libultra names.
5. [x] Boot (OS calls, memory, threads). Fixes needed:
   - The EU code region-locks on `osTvType` and spins unless it reads PAL (0), so `on_game_init` writes 0.
   - The VI clock runs at 50 Hz: `patches/N64ModernRuntime-0001-configurable-vi-rate.patch` adds `ultramodern::set_vi_rate`. At 60 Hz the audio manager over-produces until its signed frame size goes negative.
   - `dma_copy` throttles large reads with a flag the retrace thread clears. Its busy-wait got an N64Recomp hook that yields (`[[patches.hook]]` in the config).
   - The game starts only after the VI thread has set `VI_ORIGIN_REG`.
6. [x] Title screen, language select, intro cutscene (2026-12-17)
7a. [x] First level playable: Controller Pak emulated (game's own PFS code over a host .mpk), rumble + saves on one port, letterbox removable, 16:9/ultrawide via RT64 Expand, window-resolution rendering (RSP microcode compatibility with RT64, audio)
7. [ ] Gameplay (overlays, indirect calls)
8. [ ] First-run builder: in-process N64Recomp → Zig → game module, plus a loader in the host
9. [ ] Enhancements (below)
10. [ ] Packaging: Windows exe + Linux AppImage, with Zig bundled

## Pipeline (from the repo root)

```sh
(cd config && ../.venv/bin/python -m splat split superman64.eu.yaml)   # -> build/splat/asm
.venv/bin/python -I tools/gen_symbols.py                                # -> symbols/superman64.eu.syms.toml
lib/N64Recomp/build/N64Recomp config/superman64.eu.toml                 # -> build/RecompiledFuncs
```

## Enhancement goals

| Feature | Mechanism | Difficulty |
|---|---|---|
| High resolution | RT64 resolution scaling and MSAA | Low |
| **16:9 and ultrawide (21:9, 32:9)** | RT64 `aspectRatio = Expand` widens the viewport. Then patch the game so wider views work: the projection (`guPerspective` aspect), frustum/object culling so nothing pops at the screen edges, and HUD anchoring (score, timer, health) to the left and right edges. 2D screens (menus, FMV-like stills) stay pillarboxed | Medium |
| **High framerate (60 / 120 fps and uncapped)** | The game logic runs at 25 fps or less on a 50 Hz VI. RT64 interpolates extra frames between game frames; set the target rate in RT64 (`targetFPS`, or the display refresh rate). Smooth results need game patches that tag matrices and display lists so RT64 can match objects between frames (Zelda64Recomp patches are the template). 120 fps works the same way, with more interpolated frames per game frame | Medium–High |
| Remove fog | Patch the game's fog setup (`G_SETFOGCOLOR`/`gSPFogPosition` and geometry-mode `G_FOG`), or add an RT64-side option | Low to disable |
| Extended draw distance | Fog hides the short draw distance, so patch culling and draw-distance limits too, otherwise there is pop-in | Medium–High |
| PC controls | Keyboard and gamepad via SDL. Mouse-look needs camera patches | Low / Medium (mouse) |
| **Remappable controls** | The input layer is already a binding table (`src/main.cpp`, `input::button_map`). Add a rebinding UI and a saved bindings file | Low–Medium |
| **Save support** | The game saves to the Controller Pak (`osPfs*`); it has no EEPROM. Implement a file-backed Controller Pak in the runtime (the pinned `pak.cpp` reports no pak), drop the `osPfsIsPlug`/`osPfsGetLabel`/`__osGetId` host stubs, report `Pak::ControllerPak` for port 1, and store `<appdata>/saves/superman64.eu.mpk` (standard 32 KiB .mpk, so it is interchangeable with emulators) | Medium |
| Options menu | RecompUI (RmlUi) config menu, as in Zelda64Recomp | Medium |

## In-game PC options (requested 2026-12-17)

Native-looking options inside the game's own menus. Both menus must show the same settings: a change
in one carries over to the other, applies instantly with no restart, and is saved.

- Where they go: the main-menu Options screen (Sound volume, Music volume, Language) and the pause
  menu that START opens (Resume, Restart Mission, Sound, Music, Display: Normal/Cinema,
  Story and Controls, Quit). Text tables: ROM `0x122E80` (pause, 6 languages), `0x487600` (main menu).
- Design: add a "PC OPTIONS" entry to both menus. A host-side menu (C++) draws with the game's own
  text and box routines, so it looks native, and writes to one settings store (graphics.json plus
  controls) that RT64 and the hooks read live.
- Items:
  - Resolution / window size, aspect ratio (Expand handles ultrawide, with no bars), fullscreen
  - Frame rate: Original / 60 / 120. Needs matrix tagging first, because untagged RT64 interpolation
    flickers, so the default is Original.
  - MSAA
  - Fog on/off
  - Draw distance: Game / Full
  - Display (letterbox): the game's own Normal/Cinema option. Respect it, and default to Normal.
  - Rumble
  - Controls: remap buttons, controller and keyboard+mouse
- Known issue: a light/glow flickers above the rings. Check again with interpolation off, then check
  depth/decal handling.

## Packaging (requested 2026-12-17)

AppImage (Linux) and a Windows .exe. Neither ships game code: on first run you point it at your ROM
and it builds the native game (see Distribution model). FASTFusion-Recomp builds Windows natively in
MSYS2 UCRT64 (`tools/setup_windows.ps1`, `tools/package_fast.sh`).
