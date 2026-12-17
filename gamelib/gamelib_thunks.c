// Game library side: the runtime functions the recompiled code calls, each forwarding through the imports table
// the program passed to superman64_gamelib_init (gamelib/gamelib.cpp).
#include "gamelib_abi.h"

Superman64Imports superman64_imports;

#define SM64_STD(name) void name(uint8_t* rdram, recomp_context* ctx) { superman64_imports.name(rdram, ctx); }
#define SM64_FN(ret, name, params, args) ret name params { return superman64_imports.name args; }
#define SM64_VFN(name, params, args) void name params { superman64_imports.name args; }
#include "gamelib_imports.inc"
