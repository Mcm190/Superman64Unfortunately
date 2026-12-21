#pragma once
// Loading the game library (src/gamelib_host.cpp) and building it from the player's ROM (src/launcher.cpp).
#include <filesystem>
#include <string>

namespace superman64 {

void register_overlays();

namespace gamelib {
bool load(const std::filesystem::path& path, std::string& error);
void unload();
}

namespace launcher {
// Makes sure there's a valid stored ROM and a game library built from it for this version of the program,
// showing the setup window (pick the ROM, build progress) when there's work to do. rom_arg: a ROM path from the
// command line, or empty. Returns false if the player gave up or it failed (after telling them why).
bool prepare(const std::filesystem::path& app_folder, const std::filesystem::path& rom_arg);

// Headless setup for RecompLauncher Easy Setup (--prepare / --recomplauncher): validates the ROM, builds
// the game library without opening a window, and reports progress lines to stdout.
bool prepare_headless(const std::filesystem::path& app_folder, const std::filesystem::path& rom_arg);
}

}
