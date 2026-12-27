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
  - Draw distance: Game / 2x / 3x / Full
  - Display (letterbox): the game's own Normal/Cinema option. Respect it, and default to Normal.
  - Rumble
  - Controls: remap buttons, controller and keyboard+mouse
- Known issue: a light/glow flickers above the rings. Check again with interpolation off, then check
  depth/decal handling.

## Packaging (requested 2026-12-17)

AppImage (Linux) and a Windows .exe. Neither ships game code: on first run you point it at your ROM
and it builds the native game (see Distribution model). FASTFusion-Recomp builds Windows natively in
MSYS2 UCRT64 (`tools/setup_windows.ps1`, `tools/package_fast.sh`).

## PC OPTIONS menu: findings and hook plan (2026-12-17, in progress)

Release gate: this menu (resolution, frame rate, fog at least) ships before 1.0.0.

Pause menu = `func_800A4498` (8 item slots, jump table `jtbl_800DF35C` labels, `jtbl_800DF37C` confirm).
- Slots: 0 RESUME, 1 SOUND, 2 MUSIC, 3 DISPLAY, **4 unused (always skipped) -> becomes PC OPTIONS**, 5 RESTART, 6 STORY, 7 QUIT.
- Cursor `D_80144240` (s16); `D_80144244`/`D_80144242` vertical/horizontal stick debounce; held buttons `D_800EA3A8` (u16, N64 bits:
  A 0x8000, B 0x4000, START 0x1000, DU 0x800, DD 0x400, DL 0x200, DR 0x100); stick X/Y `D_800EA3A0`/`D_800EA3A4` (s8, /0x30, +Y = up).
  Actions fire on button release: `D_8014424A` latch, `D_80144246` held flag. Sub-state `D_80182CC4` (1-3 = dialogs). Frame counter `D_800D64E8`.
- Language `D_8017A628`; pause string table `D_8017A800 + lang*0x30` (12 ptrs: RESTART, SOUND, MUSIC, DISPLAY, STORY, QUIT, VERTICAL, HORIZONTAL, CINEMA, NORMAL, RESUME, 0).
- Text: `func_8009CB08(a0 str, a1 x, a2 y, a3 alpha, sp+0x10 f scale_x, sp+0x14 f scale_y, sp+0x18 1=centred)`; x 160 = centre;
  items drawn at y = sp+0x64 base (-16 in levels) + 0x40 + n*24; selected item blinks alpha 0xFF/0x7F on (frame & 0xF) >= 8.
  Before text the menu emits `E7000000 00000000` (pipesync) and `ED000000 005003C0` (scissor 320x240) at DL head `D_800F2D34`.
- Hooks (none in delay slots, checked):
  - entry (no before_vram): `if (superman64_pc_menu_frame(rdram, ctx)) return;` - draws/handles the sub-screen while active.
  - before 0x800A53F8: if slot (`MEM_H(0x6E, sp)`) == 4, write "PC OPTIONS" to sp+0x70 and `goto L_800A5474;` (draw path).
  - before 0x800A5094: `MEM_H(0x64, ctx->r29) -= 12;` (recentre 8 items).
  - before 0x800A5680: `goto L_800A56A0;` and before 0x800A5764: `goto L_800A5784;` (stop the cursor skipping slot 4).
  - before 0x800A5DC0 (slot 4 confirm): `superman64_pc_menu_open(); goto L_800A5E2C;`.
  - Close the sub-screen on button *release*, then zero `D_8014424A`/`D_80144246` and set cursor 4. Reset if `D_800D64E8` jumped (menu closed by START).
- Main-menu Options (strings at ROM 0x4876xx, data_1cd660) not yet located: needs the same entry, sharing the screen code.

Fog: `gSPFogPosition(D_800D69B4 min, D_800D69B8 max)` (990..1000 in the first level), colour `D_800D69BC/C0/C4` (also the sky fill).
FOG OFF = zero the fog word at its 7 stores: 0x8007B75C t7 (func_8007B25C), 0x8007BF28 t5 and 0x8007BFF4 t5 (func_8007BA18),
0x8009F528 t9 (func_8009E644), 0x800A958C t9 (func_800A8EF0), 0x800AB1EC t1 (func_800AAB80), 0x800B109C t8 (func_800B0590).

Draw distance FULL: hook `guPerspective` entry (0x800C3D80) and scale the far plane float at `MEM_W(0x14, ctx->r29)`; then check
whether the game also culls objects by distance.

Letterbox: `D_8017A698` (view mode, 0 = CINEMA, 1 = NORMAL) starts at 0 (bss). Replace the forced override in the view_setup hook with
a one-shot "start in NORMAL" so the game's own DISPLAY option works and shows the truth.

Resolution presets: runtime patch 0004 adds `GraphicsConfig::res_manual_height`; rt64_render_context maps it to Manual, h/240.
Planned items: RESOLUTION (AUTO/720P/1080P/1440P/4K), ASPECT (WIDE/ORIGINAL), FULLSCREEN, FRAME RATE (ORIGINAL/60/120),
ANTI ALIASING, FOG, DRAW DISTANCE (GAME/2X GAME/3X GAME/FULL), RUMBLE, BACK; controls remapping after. Uppercase only: lowercase glyphs are volume bars.

Also seen: with rumble on, boot still shows "INSERT THE CONTROLLER PAK" / "IF YOU WANT TO USE RUMBLE PAKS..." swap prompts; fix so both work silently.
Debug aid: `SUPERMAN64_RDRAM_DUMP="t1,t2"` writes big-endian RDRAM dumps (rdram_<t>.bin) at those seconds.

## World culling and draw distance (done: src/world_cull.cpp)

- `func_8000BF20` runs a frame's world culling. `func_8000B110` clears a 31x31 grid of 512-unit cells
  (`D_8013BA00`, centred on the camera cell) and casts 16 rays across at least +-62 degrees out to the view
  distance (`D_8013B92C`), plus one straight ahead at 1.25x. Ray endpoints: `x += cos(-yaw) * d`, `z += sin(-yaw) * d`
  (`func_800CFF00` is cos, `func_800BE680` is sin). A ray that crosses a tile with flag 4 or 8 marks the cells after
  it with 8 or 0x10; the passes for other floors only take those cells.
- `func_8000B294` turns one floor's marked cells into draw entries (tile id, distance^2, position relative to the
  camera cell), capped at 300 (`D_800D6794`). `func_8000B9A4` sorts by distance (`func_8000B8A0`, ascending) and
  draws: G_CLEARGEOMETRYMODE 0x3000, translate + Y-rotate matrices (guTranslate / guRotate), G_MTX load, view matrix
  `D_8013B990`, rotate, optional extra matrix `D_800D6780[desc[6]]`, G_DL tile display list.
- Per-frame buffers: `D_800F2D40 + n * 0x245E0`, matrices at +0x268 (0x18000 bytes), display list at +0x18268.
- The replacement casts a ray per half cell of arc, grows the marked area by one cell, sizes the grid to the
  distance, drops the 300 cap and writes its matrices and commands to RDRAM 0x80820000+ (4 regions of 0x1C0000, one
  per game frame buffer), reached by a G_DL branch from the frame's list and branching back.
  `SUPERMAN64_CULL_COMPARE=1` runs both and logs cells only the game would draw (expected: none);
  `SUPERMAN64_CULL_ORIGINAL=1` runs the game's own.
