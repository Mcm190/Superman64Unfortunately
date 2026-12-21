cmake_minimum_required(VERSION 3.20)
project(Superman64Recompiled LANGUAGES C CXX)

# The program contains no game code. On first run it builds the game library from the player's ROM with the
# files staged into <build>/builder next to it (src/launcher.cpp): N64Recomp and RSPRecomp, zig, the configs,
# symbols, gamelib/ and the runtime headers the generated code includes.
#   SUPERMAN64_RECOMP_TOOLS  folder with N64Recomp and RSPRecomp built for the target (default lib/N64Recomp/build)
#   SUPERMAN64_ZIG_DIR       zig for the target (default build/zig); linked into builder/, packaging copies it

set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# The RSP vector unit implementation (librecomp/rsp_vu_impl.hpp) needs SSE4.1 on x86-64.
if (CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64" AND NOT MSVC)
    add_compile_options(-msse4.1)
endif()

set(RT64_STATIC TRUE)
set(RT64_SDL_WINDOW_VULKAN TRUE)
add_compile_definitions(HLSL_CPU)

add_subdirectory(${CMAKE_SOURCE_DIR}/lib/rt64 ${CMAKE_BINARY_DIR}/rt64)
add_subdirectory(${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime)
set(RL_ACH_RETROACHIEVEMENTS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_SOURCE_DIR}/lib/recomp_achievements)
target_include_directories(rt64 PRIVATE ${CMAKE_BINARY_DIR}/rt64/src)

# fmt 10.2.2 (bundled via the pinned N64Recomp) forces consteval format strings in C++20, which
# newer clang rejects in fmt's own sources. Building just that target as C++17 disables it.
set_target_properties(fmt PROPERTIES CXX_STANDARD 17)
# RT64 builds with -Werror; newer clang adds warnings in its bundled third-party code (imgui).
target_compile_options(rt64 PRIVATE -Wno-error)

# Host executable
add_executable(Superman64Recompiled
    src/main.cpp
    src/rt64_render_context.cpp
    src/gamelib_host.cpp
    src/launcher.cpp
    src/host_funcs.cpp
    src/graphics_config.cpp
    src/pc_menu.cpp
    src/world_cull.cpp
)
target_include_directories(Superman64Recompiled PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/gamelib
    ${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/N64Recomp/include
    ${CMAKE_SOURCE_DIR}/lib/rt64/src
    ${CMAKE_SOURCE_DIR}/lib/rt64/src/rhi
    ${CMAKE_SOURCE_DIR}/lib/rt64/src/render
    ${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib
    ${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/hlslpp/include
    ${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/dxc/inc
    ${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/plume
    ${CMAKE_BINARY_DIR}/rt64/src
)

find_package(SDL2 REQUIRED)
find_package(Threads REQUIRED)
target_include_directories(Superman64Recompiled PRIVATE ${SDL2_INCLUDE_DIRS})

target_link_libraries(Superman64Recompiled PRIVATE
    librecomp
    nfd
    ultramodern
    rt64
    rl_achievements
    SDL2::SDL2
    Threads::Threads
    ${CMAKE_DL_LIBS}
)

if (UNIX AND NOT APPLE)
    add_compile_definitions(RT64_SDL_WINDOW_VULKAN)
    find_package(X11 REQUIRED)
    target_link_libraries(Superman64Recompiled PRIVATE -latomic X11::X11)
endif()

if (WIN32)
    target_link_libraries(Superman64Recompiled PRIVATE winmm)
    # main.cpp defines SDL_MAIN_HANDLED, so SDL2main (and its WinMain link flags) isn't used.
    enable_language(RC)
    target_sources(Superman64Recompiled PRIVATE res/superman64.rc)
    if (NOT MSVC)
        # Static C/C++ runtimes, so the exe needs only SDL2.dll beside it.
        target_link_options(Superman64Recompiled PRIVATE -static)
        target_sources(Superman64Recompiled PRIVATE src/win_mingw_compat.cpp)
        # System libraries MSVC pulls in through #pragma comment(lib) in RT64's dependencies (imgui, SDL, D3D12).
        target_link_libraries(Superman64Recompiled PRIVATE dwmapi imm32 setupapi cfgmgr32 version
            ${CMAKE_SOURCE_DIR}/build/win-deps/lib/libd3dcompiler_47.a)
    endif()
    # SDL2.dll beside the exe.
    add_custom_command(TARGET Superman64Recompiled POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:Superman64Recompiled>
        # RT64's shader compiler for D3D12 (MSVC builds delay-load it; this build imports it directly).
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/dxc/bin/x64/dxcompiler.dll
            ${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/dxc/bin/x64/dxil.dll
            $<TARGET_FILE_DIR:Superman64Recompiled>)
endif()

# The game code builder's files, next to the program.
set(SUPERMAN64_RECOMP_TOOLS "${CMAKE_SOURCE_DIR}/lib/N64Recomp/build" CACHE PATH "N64Recomp and RSPRecomp for the target")
set(SUPERMAN64_ZIG_DIR "${CMAKE_SOURCE_DIR}/build/zig" CACHE PATH "zig for the target")
if (WIN32)
    set(_exe ".exe")
else()
    set(_exe "")
endif()
set(_b "${CMAKE_BINARY_DIR}/builder")
set(_rt "${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime")
add_custom_target(builder_files ALL
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${_b}/config" "${_b}/symbols" "${_b}/rsp" "${_b}/gamelib" "${_b}/include"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${_b}/config" "${_b}/rsp" "${_b}/include"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/config/superman64.eu.toml" "${_b}/config/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/rsp/aspMain.eu.toml" "${_b}/rsp/"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/symbols" "${_b}/symbols"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/gamelib" "${_b}/gamelib"
    COMMAND ${CMAKE_COMMAND} -E copy "${_rt}/N64Recomp/include/recomp.h" "${_b}/include/"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${_rt}/librecomp/include" "${_b}/include"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${_rt}/ultramodern/include" "${_b}/include"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SUPERMAN64_RECOMP_TOOLS}/N64Recomp${_exe}" "${SUPERMAN64_RECOMP_TOOLS}/RSPRecomp${_exe}" "${_b}/"
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${_b}/zig"
    COMMAND ${CMAKE_COMMAND} -E create_symlink "${SUPERMAN64_ZIG_DIR}" "${_b}/zig"
    COMMENT "Staging the game code builder"
    VERBATIM)
add_dependencies(Superman64Recompiled builder_files)
