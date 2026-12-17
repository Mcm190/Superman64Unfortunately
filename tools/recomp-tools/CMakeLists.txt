# Builds N64Recomp and RSPRecomp (the game code builder's tools, shipped in builder/) for the release:
#   cmake -S tools/recomp-tools -B build/recomp-tools -G Ninja -DCMAKE_BUILD_TYPE=Release [-DCMAKE_TOOLCHAIN_FILE=...]
#   cmake --build build/recomp-tools --target N64RecompCLI RSPRecomp
cmake_minimum_required(VERSION 3.20)
project(Superman64RecompTools LANGUAGES C CXX)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../lib/N64Recomp ${CMAKE_BINARY_DIR}/N64Recomp)
# fmt 10.2.2 forces consteval format strings in C++20, which newer clang rejects in fmt's own sources.
set_target_properties(fmt PROPERTIES CXX_STANDARD 17)
if (WIN32 AND NOT MSVC)
    # One self-contained exe each.
    target_link_options(N64RecompCLI PRIVATE -static)
    target_link_options(RSPRecomp PRIVATE -static)
endif()
