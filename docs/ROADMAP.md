# Superman 64 Recomp — Roadmap & Notes

Static recompilation of *Superman* (N64, Titus 1999) to native C for Linux and Windows,
using N64Recomp + N64ModernRuntime + RT64. Users supply their own ROM; no game data is
ever committed (see `.gitignore`).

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
5. [ ] Boot (OS calls, memory, threads)
6. [ ] Title screen (RSP microcode compatibility with RT64, audio)
7. [ ] Gameplay (overlays, indirect calls)
8. [ ] Enhancements (below)

## Pipeline (from the repo root)

```sh
(cd config && ../.venv/bin/python -m splat split superman64.eu.yaml)   # -> build/splat/asm
.venv/bin/python -I tools/gen_symbols.py                                # -> symbols/superman64.eu.syms.toml
lib/N64Recomp/build/N64Recomp config/superman64.eu.toml                 # -> build/RecompiledFuncs
```

## Enhancement goals

| Feature | Mechanism | Difficulty |
|---|---|---|
| High resolution and widescreen | RT64 (built-in) | Low, once rendering works |
| High framerate | RT64 frame interpolation, plus game patches tagging matrices and DLs (Zelda64Recomp patches are the template) | Medium–High |
| Remove fog | Patch the game's fog setup (`G_SETFOGCOLOR`/`gSPFogPosition` and geometry-mode `G_FOG`), or add an RT64-side option | Low to disable |
| Extended draw distance | Fog hides the short draw distance, so patch culling and draw-distance limits too, otherwise there is pop-in | Medium–High |
| PC controls | Keyboard and gamepad remapping via the runtime's SDL input. Mouse-look needs camera patches | Low (remap) / Medium (mouse) |
| Options menu | RecompUI (RmlUi) config menu, as in Zelda64Recomp | Medium |
