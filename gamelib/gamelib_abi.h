// The interface between the runtime (the program) and the game library, the recompiled game code that the
// program builds on the player's machine from their own ROM (src/launcher.cpp).
//
// The game library has no other link to the program: every runtime function it calls goes through the imports
// table the program hands it (gamelib/gamelib_imports.inc), and everything the program needs from it comes back
// in the exports table. That works the same for a Linux .so and a Windows .dll, which can't link back to the exe.
#ifndef SUPERMAN64_GAMELIB_ABI_H
#define SUPERMAN64_GAMELIB_ABI_H

#include <stddef.h>
#include <stdint.h>

#include "recomp.h"
#include "librecomp/sections.h"

// Raise when either table changes other than by appending, or the meaning of an entry changes.
#define SUPERMAN64_GAMELIB_ABI 1

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Superman64Imports {
    uint32_t abi;
    uint32_t size;
#define SM64_STD(name) recomp_func_t* name;
#define SM64_FN(ret, name, params, args) ret (*name) params;
#define SM64_VFN(name, params, args) void (*name) params;
#include "gamelib_imports.inc"
#undef SM64_STD
#undef SM64_FN
#undef SM64_VFN
} Superman64Imports;

typedef struct Superman64Exports {
    uint32_t abi;
    uint32_t size;
    recomp_func_t* entrypoint;
    SectionTableEntry* section_table;
    size_t num_code_sections;
    size_t total_num_sections;
    int* overlay_sections_by_index;
    size_t num_overlays;
    uint32_t (*asp_main)(uint8_t* rdram, uint32_t ucode_addr); // RspUcodeFunc; returns RspExitReason
    uint8_t* dmem;                                              // the RSP data memory asp_main works on
#define SM64_GAMEFN(name) recomp_func_t* name;
#include "gamelib_exports.inc"
#undef SM64_GAMEFN
} Superman64Exports;

// Exported by the game library. Returns 1 on success, 0 if the tables don't match (different ABI).
typedef int (*Superman64GamelibInit)(const Superman64Imports* imports, Superman64Exports* exports);
#define SUPERMAN64_GAMELIB_INIT_NAME "superman64_gamelib_init"

#ifdef __cplusplus
}
#endif

#endif
