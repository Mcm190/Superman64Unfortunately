cmake_minimum_required(VERSION 3.20)
project(Superman64Recompiled LANGUAGES C CXX)

# Generated sources must exist before configuring:
#   lib/N64Recomp/build/N64Recomp config/superman64.eu.toml   -> generated/RecompiledFuncs
#   lib/N64Recomp/build/RSPRecomp rsp/aspMain.eu.toml         -> generated/rsp/aspMain.cpp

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
target_include_directories(rt64 PRIVATE ${CMAKE_BINARY_DIR}/rt64/src)

# fmt 10.2.2 (bundled via the pinned N64Recomp) forces consteval format strings in C++20, which
# newer clang rejects in fmt's own sources. Building just that target as C++17 disables it.
set_target_properties(fmt PROPERTIES CXX_STANDARD 17)
# RT64 builds with -Werror; newer clang adds warnings in its bundled third-party code (imgui).
target_compile_options(rt64 PRIVATE -Wno-error)

set(GENERATED_DIR ${CMAKE_SOURCE_DIR}/generated)

# Recompiled game code
add_library(RecompiledFuncs STATIC)
target_compile_options(RecompiledFuncs PRIVATE
    -fno-strict-aliasing
    -Wno-unused-variable
    -Wno-implicit-function-declaration
)
target_include_directories(RecompiledFuncs PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/ultramodern/include
    ${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/librecomp/include
    ${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/N64Recomp/include
)
file(GLOB FUNC_C_SOURCES CONFIGURE_DEPENDS ${GENERATED_DIR}/RecompiledFuncs/*.c)
file(GLOB FUNC_CXX_SOURCES CONFIGURE_DEPENDS ${GENERATED_DIR}/RecompiledFuncs/*.cpp)
target_sources(RecompiledFuncs PRIVATE ${FUNC_C_SOURCES} ${FUNC_CXX_SOURCES})

# Host executable
add_executable(Superman64Recompiled
    src/main.cpp
    src/rt64_render_context.cpp
    src/register_overlays.cpp
    src/host_funcs.cpp
    src/graphics_config.cpp
    ${GENERATED_DIR}/rsp/aspMain.cpp
)
target_include_directories(Superman64Recompiled PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${GENERATED_DIR}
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
    RecompiledFuncs
    librecomp
    ultramodern
    rt64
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
    target_link_libraries(Superman64Recompiled PRIVATE Winmm.lib)
endif()
