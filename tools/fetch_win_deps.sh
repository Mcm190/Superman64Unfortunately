#!/bin/bash
# Fetch the pinned cross toolchain and Windows libraries into build/:
#   build/zig/            zig 0.17.0 (x86_64-linux host): `zig cc/c++ -target x86_64-windows-gnu` (MIT; its LLVM
#                         parts Apache-2.0 with LLVM exception). Same pin as FASTFusion-Recomp.
#   build/win-deps/SDL2/  SDL2 2.32.10 MinGW development package (zlib licence)
# Each download is checked against its sha256 before use. Safe to re-run.
set -euo pipefail
cd "$(dirname "$0")/.."
DL=build/dl
mkdir -p "$DL" build/win-deps

fetch() {  # url sha256 file
    [ -f "$DL/$3" ] || { curl -fsSL --proto '=https' -o "$DL/$3.part" "$1" && mv "$DL/$3.part" "$DL/$3"; }
    echo "$2  $DL/$3" | sha256sum -c --quiet
}

tools/fetch_zig.sh linux

SDL=SDL2-devel-2.32.10-mingw
fetch "https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/$SDL.tar.gz" \
      83a5d74012311edc3c0d40ea6faecbe57ad692aa033fa5dc273cc937e3938ff2 "$SDL.tar.gz"
if [ ! -d build/win-deps/SDL2 ]; then
    tar -xzf "$DL/$SDL.tar.gz" -C "$DL" && mv "$DL/SDL2-2.32.10/x86_64-w64-mingw32" build/win-deps/SDL2
fi

# Compiler wrappers: CMake wants one program per tool.
W=build/zig-win
mkdir -p "$W"
Z="$PWD/build/zig/zig"
# -nostdlib is dropped: GCC applies it only when linking, but zig also drops the libc headers for it
# (RT64's bundled nativefiledialog passes it at compile time).
for t in cc c++; do
    cat > "$W/$t" <<WRAP
#!/bin/sh
EXTRA=""; [ $t = c++ ] && EXTRA="-include $PWD/$W/include/superman64_libcxx_compat.h"
# Windows system libraries RT64 names MSVC-style are lowercased: MinGW's import libraries are lowercase.
for a; do
    shift
    case "\$a" in
        -nostdlib) ;;
        -lD3D12|-lDXGI|-lShcore|-lD3DCompiler|-lWinmm) set -- "\$@" "\$(printf %s "\$a" | tr A-Z a-z)" ;;
        *) set -- "\$@" "\$a" ;;
    esac
done
exec "$Z" $t -target x86_64-windows-gnu -isystem "$PWD/$W/include" \$EXTRA "\$@"
WRAP
done
# libc++ 19+ removed the generic std::char_traits, and RT64's bundled nlohmann/json 3.9.1 uses
# char_traits<unsigned char>. Restore it from libc++'s own base, for the C++ wrapper only.
mkdir -p "$W/include"
cat > "$W/include/superman64_libcxx_compat.h" <<'HDR'
#pragma once
#ifdef __cplusplus
#include <string>
_LIBCPP_BEGIN_NAMESPACE_STD
template <> struct char_traits<unsigned char> : __char_traits_base<unsigned char, int, EOF> {};
_LIBCPP_END_NAMESPACE_STD
#endif
HDR
# Windows headers are case-insensitive and code spells them as MSVC does (Windows.h): forwarders for
# mixed-case names that MinGW ships in lowercase.
mkdir -p "$W/include"
for h in Windows.h Mmsystem.h ShlObj.h Shlobj.h WinUser.h Psapi.h DbgHelp.h VersionHelpers.h ShellScalingApi.h ShellScalingAPI.h; do
    echo "#include <$(echo "$h" | tr 'A-Z' 'a-z')>" > "$W/include/$h"
done
printf '#!/bin/sh\nexec "%s" ar "$@"\n' "$Z" > "$W/ar"
printf '#!/bin/sh\nexec "%s" ranlib "$@"\n' "$Z" > "$W/ranlib"
printf '#!/bin/sh\nexec "%s" rc "$@"\n' "$Z" > "$W/rc"
# Runs the build's own helper programs (RT64's file_to_c) under Wine.
printf '#!/bin/sh\nWINEDEBUG=-all exec wine "$@"\n' > "$W/wine-run"
chmod +x "$W"/*
# Import library for D3DCompiler_47.dll (the one every Windows 10/11 has). zig's MinGW stops at _46, and the
# exports match, so build it from that .def with the DLL name changed.
mkdir -p build/win-deps/lib
if [ ! -f build/win-deps/lib/libd3dcompiler_47.a ]; then
    sed 's/^LIBRARY.*/LIBRARY "D3DCompiler_47.dll"/' build/zig/lib/libc/mingw/lib64/d3dcompiler_46.def > build/win-deps/lib/d3dcompiler_47.def
    build/zig/zig dlltool -d build/win-deps/lib/d3dcompiler_47.def -l build/win-deps/lib/libd3dcompiler_47.a -m i386:x86-64
fi
echo "ok: build/zig, build/win-deps/SDL2, build/win-deps/lib, build/zig-win"
