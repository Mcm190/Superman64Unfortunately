#!/bin/sh
# Package a release from a finished build (used locally and by .github/workflows/release.yml).
#
#   tools/package.sh windows VERSION BUILD_DIR OUT_DIR
#       -> OUT_DIR/Superman64Recompiled-VERSION-windows-x64.zip (folder Superman64Recompiled/: the exe, its DLLs,
#          builder/ with N64Recomp.exe, RSPRecomp.exe and zig)
#   tools/package.sh linux VERSION BUILD_DIR OUT_DIR
#       -> OUT_DIR/Superman64Recompiled-VERSION-x86_64.AppImage (needs appimagetool on PATH or $APPIMAGETOOL)
#
# BUILD_DIR is the CMake build folder: it holds the program and builder/ (staged by the builder_files target, with
# zig as a link, which is copied for real here). Nothing from the game is in either package.
set -eu
platform="$1"; version="$2"; build="$(cd "$3" && pwd)"; out="$4"
root="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$out"; out="$(cd "$out" && pwd)"
stage="$out/stage-$platform"
rm -rf "$stage"; mkdir -p "$stage"

copy_common() { # $1 = folder that gets builder/, licences and readme
    cp -rL "$build/builder" "$1/builder"
    rm -rf "$1/builder/zig/doc"
    cp "$root/LICENSE" "$root/THIRD-PARTY-NOTICES.md" "$1/"
    cp -r "$root/licenses" "$1/licenses"
}

case "$platform" in
windows)
    app="$stage/Superman64Recompiled"
    mkdir -p "$app"
    cp "$build/Superman64Recompiled.exe" "$build/SDL2.dll" "$build/dxcompiler.dll" "$build/dxil.dll" "$app/"
    cp "$root/recomplauncher.json" "$app/"
    copy_common "$app"
    cat > "$app/README.txt" <<EOF
Superman 64 Recompiled $version

Run Superman64Recompiled.exe. The first time, it asks for your Superman (Europe) (En,Fr,De,Es,It,Nl) ROM
and builds the game code from it on this PC (a minute or so). After that it starts straight into the game.
Settings are in the game's own menus: OPTIONS > PC OPTIONS, or PC OPTIONS in the pause menu.
Saves and settings are kept in %APPDATA%\\Superman64Recompiled.
EOF
    zip="$out/Superman64Recompiled-$version-windows-x64.zip"
    rm -f "$zip"
    (cd "$stage" && zip -qr -9 "$zip" Superman64Recompiled)
    echo "$zip"
    ;;
linux)
    appdir="$stage/AppDir"
    mkdir -p "$appdir/usr/bin" "$appdir/usr/lib" "$appdir/usr/share/applications" "$appdir/usr/share/icons/hicolor/256x256/apps"
    cp "$build/Superman64Recompiled" "$appdir/usr/bin/"
    cp "$root/recomplauncher.json" "$appdir/"
    copy_common "$appdir/usr/bin"
    # SDL2 goes with it; the rest (GTK, X11, Vulkan, the C/C++ runtimes) comes from the system.
    sdl="$(ldd "$build/Superman64Recompiled" | awk '/libSDL2-2.0.so.0/ {print $3}')"
    cp -L "$sdl" "$appdir/usr/lib/"
    cp "$root/res/icon_256.png" "$appdir/superman64recompiled.png"
    cp "$root/res/icon_256.png" "$appdir/usr/share/icons/hicolor/256x256/apps/superman64recompiled.png"
    cat > "$appdir/superman64recompiled.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Superman 64 Recompiled
Comment=Superman 64, recompiled for PC from your own ROM
Exec=Superman64Recompiled
Icon=superman64recompiled
Categories=Game;
Terminal=false
EOF
    cp "$appdir/superman64recompiled.desktop" "$appdir/usr/share/applications/"
    cat > "$appdir/AppRun" <<'EOF'
#!/bin/sh
here="$(dirname "$(readlink -f "$0")")"
export LD_LIBRARY_PATH="$here/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$here/usr/bin/Superman64Recompiled" "$@"
EOF
    chmod +x "$appdir/AppRun"
    if [ -n "${APPDIR_ONLY:-}" ]; then echo "$appdir"; exit 0; fi  # (local tests: the AppDir, not packed)
    tool="${APPIMAGETOOL:-appimagetool}"
    image="$out/Superman64Recompiled-$version-x86_64.AppImage"
    rm -f "$image"
    # APPIMAGE_RUNTIME: a local copy of the AppImage runtime (CI pins it), instead of appimagetool fetching one.
    ARCH=x86_64 "$tool" ${APPIMAGE_RUNTIME:+--runtime-file "$APPIMAGE_RUNTIME"} --no-appstream "$appdir" "$image" >/dev/null
    echo "$image"
    ;;
*)
    echo "usage: $0 windows|linux VERSION BUILD_DIR OUT_DIR" >&2; exit 1 ;;
esac
