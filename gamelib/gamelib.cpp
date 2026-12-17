// Game library side: the entry point the program calls after loading the library, and the RSP data memory the
// recompiled audio microcode (aspMain) works on. The code sections come from the generated recomp_overlays.inl.
#include <cstring>

#include "gamelib_abi.h"
#include "librecomp/rsp.hpp"
#include "RecompiledFuncs/recomp_overlays.inl"

#if defined(_WIN32)
#define SM64_EXPORT __declspec(dllexport)
#else
#define SM64_EXPORT __attribute__((visibility("default")))
#endif

uint8_t dmem[0x1000];

RspExitReason aspMain(uint8_t* rdram, uint32_t ucode_addr);

extern "C" Superman64Imports superman64_imports;
extern "C" void recomp_entrypoint(uint8_t* rdram, recomp_context* ctx);
#define SM64_GAMEFN(name) extern "C" void name(uint8_t* rdram, recomp_context* ctx);
#include "gamelib_exports.inc"
#undef SM64_GAMEFN

static uint32_t asp_main(uint8_t* rdram, uint32_t ucode_addr) {
    return (uint32_t)aspMain(rdram, ucode_addr);
}

extern "C" SM64_EXPORT int superman64_gamelib_init(const Superman64Imports* imports, Superman64Exports* exports) {
    if (imports->abi != SUPERMAN64_GAMELIB_ABI || imports->size != sizeof(Superman64Imports) ||
        exports->abi != SUPERMAN64_GAMELIB_ABI || exports->size != sizeof(Superman64Exports)) {
        return 0;
    }
    std::memcpy(&superman64_imports, imports, sizeof(Superman64Imports));

    exports->entrypoint = recomp_entrypoint;
    exports->section_table = section_table;
    exports->num_code_sections = ARRLEN(section_table);
    exports->total_num_sections = num_sections;
    exports->overlay_sections_by_index = overlay_sections_by_index;
    exports->num_overlays = ARRLEN(overlay_sections_by_index);
    exports->asp_main = asp_main;
    exports->dmem = dmem;
#define SM64_GAMEFN(name) exports->name = name;
#include "gamelib_exports.inc"
#undef SM64_GAMEFN
    return 1;
}
