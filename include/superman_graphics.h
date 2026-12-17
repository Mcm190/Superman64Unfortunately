#pragma once

#include <algorithm>
#include <filesystem>

namespace superman64::graphics {

struct WindowSettings {
    int width = 1920;
    int height = 1080;
};

// Game-side enhancements, applied by recompiler hooks (config/superman64.eu.toml).
struct Enhancements {
    bool remove_letterbox = true;
    bool rumble = true;
};

// Load graphics.json (creating it with defaults if needed) and apply it to the runtime.
// Call before the window is created.
void load(const std::filesystem::path& path);

const WindowSettings& window();
void set_fullscreen(bool fullscreen);
void set_window_size(int width, int height);
const Enhancements& enhancements_config();

} // namespace superman64::graphics
