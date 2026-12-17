// Program side of the game library (gamelib/gamelib_abi.h): loads it, hands it the runtime functions it calls,
// and stands in for the game symbols the runtime used to link to directly (the entry point, the code sections,
// the audio microcode, and the few game functions src/pc_menu.cpp and src/world_cull.cpp call).
#include <cstdio>
#include <cstring>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "gamelib_abi.h"
#include "gamelib_host.h"
#include "librecomp/overlays.hpp"
#include "librecomp/rsp.hpp"

// The runtime's side of every import.
#define SM64_STD(name) extern "C" void name(uint8_t* rdram, recomp_context* ctx);
#define SM64_FN(ret, name, params, args) extern "C" ret name params;
#define SM64_VFN(name, params, args) extern "C" void name params;
#include "gamelib_imports.inc"
#undef SM64_STD
#undef SM64_FN
#undef SM64_VFN

extern uint8_t dmem[];

namespace {
Superman64Exports game{};
bool loaded = false;
#ifdef _WIN32
HMODULE handle = nullptr;
#else
void* handle = nullptr;
#endif
}

// Stand-ins for the game symbols.
extern "C" void recomp_entrypoint(uint8_t* rdram, recomp_context* ctx) {
    game.entrypoint(rdram, ctx);
}

gpr get_entrypoint_address() {
    return (gpr)(int32_t)0x80000400u;
}

#define SM64_GAMEFN(name) extern "C" void name(uint8_t* rdram, recomp_context* ctx) { game.name(rdram, ctx); }
#include "gamelib_exports.inc"
#undef SM64_GAMEFN

// The audio microcode works on the game library's own copy of the RSP data memory: copy the task in and the
// results back out.
RspExitReason aspMain(uint8_t* rdram, uint32_t ucode_addr) {
    std::memcpy(game.dmem, dmem, 0x1000);
    RspExitReason ret = (RspExitReason)game.asp_main(rdram, ucode_addr);
    std::memcpy(dmem, game.dmem, 0x1000);
    return ret;
}

namespace superman64 {

void register_overlays() {
    recomp::overlays::overlay_section_table_data_t sections{
        .code_sections = game.section_table,
        .num_code_sections = game.num_code_sections,
        .total_num_sections = game.total_num_sections,
    };
    recomp::overlays::overlays_by_index_t overlays{
        .table = game.overlay_sections_by_index,
        .len = game.num_overlays,
    };
    recomp::overlays::register_overlays(sections, overlays);
}

bool gamelib::load(const std::filesystem::path& path, std::string& error) {
    if (loaded) return true;
#ifdef _WIN32
    handle = LoadLibraryW(path.wstring().c_str());
    if (handle == nullptr) {
        error = "couldn't load " + path.string() + " (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    auto init = reinterpret_cast<Superman64GamelibInit>(GetProcAddress(handle, SUPERMAN64_GAMELIB_INIT_NAME));
#else
    handle = dlopen(path.string().c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        const char* why = dlerror();
        error = std::string("couldn't load ") + path.string() + ": " + (why ? why : "unknown error");
        return false;
    }
    auto init = reinterpret_cast<Superman64GamelibInit>(dlsym(handle, SUPERMAN64_GAMELIB_INIT_NAME));
#endif
    if (init == nullptr) {
        error = path.string() + " isn't a Superman 64 game library";
        unload();
        return false;
    }

    Superman64Imports imports{};
    imports.abi = SUPERMAN64_GAMELIB_ABI;
    imports.size = sizeof(imports);
#define SM64_STD(name) imports.name = name;
#define SM64_FN(ret, name, params, args) imports.name = name;
#define SM64_VFN(name, params, args) imports.name = name;
#include "gamelib_imports.inc"
#undef SM64_STD
#undef SM64_FN
#undef SM64_VFN

    game = Superman64Exports{};
    game.abi = SUPERMAN64_GAMELIB_ABI;
    game.size = sizeof(game);
    if (!init(&imports, &game)) {
        error = path.string() + " was built for a different version";
        unload();
        return false;
    }
    loaded = true;
    return true;
}

void gamelib::unload() {
    if (handle == nullptr) return;
#ifdef _WIN32
    FreeLibrary(handle);
#else
    dlclose(handle);
#endif
    handle = nullptr;
    loaded = false;
}

} // namespace superman64
