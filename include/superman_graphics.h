#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>

#include "ultramodern/config.hpp"

namespace superman64::graphics {

// How far the levels are drawn: the game's own distance, twice or three times that, or the whole map.
enum class DrawDistance { Game, X2, X3, Full, Count };

struct WindowSettings {
    int width = 1920;
    int height = 1080;
};

// Game-side enhancements, applied by recompiler hooks (config/superman64.eu.toml).
struct Enhancements {
    bool remove_letterbox = true;     // start gameplay in the game's DISPLAY NORMAL (full 16:9) view, not CINEMA
    bool rumble = true;
    bool fog = true;                  // the game's distance fog
    DrawDistance draw_distance = DrawDistance::Game;  // moves the 3D far plane, the fog and the culling with it
};

// Load graphics.json (creating it with defaults if needed) and apply it to the runtime.
// Call before the window is created.
void load(const std::filesystem::path& path);

const WindowSettings& window();
void set_fullscreen(bool fullscreen);
void set_window_size(int width, int height);
const Enhancements& enhancements_config();

// Live changes from the in-game PC OPTIONS menu: apply immediately and save graphics.json.
void apply_graphics(const ultramodern::renderer::GraphicsConfig& config);
void apply_enhancements(const Enhancements& e);

// The view distance the level should use now (0 before a level has set one).
int32_t current_view_distance();

} // namespace superman64::graphics
