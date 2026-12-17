# Cross-compile for 64-bit Windows from Linux with zig (tools/fetch_win_deps.sh sets it up).
#   cmake -S . -B build-win -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/zig-windows.cmake
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(_w "${_root}/build/zig-win")
set(CMAKE_C_COMPILER "${_w}/cc")
set(CMAKE_CXX_COMPILER "${_w}/c++")
set(CMAKE_AR "${_w}/ar" CACHE FILEPATH "" FORCE)
set(CMAKE_RANLIB "${_w}/ranlib" CACHE FILEPATH "" FORCE)
set(CMAKE_RC_COMPILER "${_w}/rc")
# Programs the build makes and then runs (RT64's file_to_c) are Windows programs: run them under Wine.
set(CMAKE_CROSSCOMPILING_EMULATOR "${_w}/wine-run")
set(CMAKE_FIND_ROOT_PATH "${_root}/build/win-deps/SDL2")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
