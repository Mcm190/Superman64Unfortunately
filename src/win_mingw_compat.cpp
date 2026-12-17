// MinGW builds only. MinGW resolves __uuidof(T) through __mingw_uuidof<T>(), which needs each interface's
// GUID declared with __CRT_UUID_DECL. The DXC headers RT64 uses only declare them for MSVC
// (__declspec(uuid)), so provide the three RT64 asks for. Values from lib/rt64/src/contrib/dxc/inc/dxcapi.h.
#ifdef __MINGW32__
#include <windows.h>
#include <unknwn.h>
#include <objidl.h>
#include "dxcapi.h"

template <> const GUID& __mingw_uuidof<IDxcCompiler>() {
    static const GUID g = { 0x8c210bf3, 0x011f, 0x4422, { 0x8d, 0x70, 0x6f, 0x9a, 0xcb, 0x8d, 0xb6, 0x17 } };
    return g;
}
template <> const GUID& __mingw_uuidof<IDxcLinker>() {
    static const GUID g = { 0xf1b5be2a, 0x62dd, 0x4327, { 0xa1, 0xc2, 0x42, 0xac, 0x1e, 0x1e, 0x78, 0xe6 } };
    return g;
}
template <> const GUID& __mingw_uuidof<IDxcUtils>() {
    static const GUID g = { 0x4605c4cb, 0x2019, 0x492a, { 0xad, 0xa4, 0x65, 0xf2, 0x0b, 0xb7, 0xd6, 0x7f } };
    return g;
}
#endif
