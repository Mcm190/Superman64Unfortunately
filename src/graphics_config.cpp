// Graphics settings, stored as <app data>/graphics.json. Missing or invalid keys fall back to the
// defaults below, and the file is rewritten so every option is visible and editable.
#include <cstdio>
#include <fstream>
#include <string>

#include "json/json.hpp"
#include "ultramodern/config.hpp"

#include "superman_graphics.h"

namespace {

using namespace ultramodern::renderer;
using json = nlohmann::json;
using superman64::graphics::DrawDistance;

std::filesystem::path config_path;
superman64::graphics::WindowSettings window_settings{};
superman64::graphics::Enhancements enhancements{};

// High-end defaults: render at the window's resolution (4K on a 4K display), widen the 3D view to the
// window's shape (16:9, 21:9, 32:9), 4x MSAA, 60 fps (interpolated from the game's own 25).
GraphicsConfig defaults() {
    GraphicsConfig c{};
    c.developer_mode = false;
    c.res_option = Resolution::Auto;
    c.res_manual_height = 0;
    c.wm_option = WindowMode::Windowed;
    c.hr_option = HUDRatioMode::Clamp16x9;
    c.api_option = GraphicsApi::Auto;
    c.ar_option = AspectRatio::Expand;
    c.msaa_option = Antialiasing::MSAA4X;
    c.rr_option = RefreshRate::Manual;    // Display/Manual interpolate between the game's own frames
    c.hpfb_option = HighPrecisionFramebuffer::On;  // no 16-bit colour banding
    c.rr_manual_value = 60;
    c.ds_option = 1;
    return c;
}

// "draw_distance" in graphics.json.
constexpr const char* kDrawDistanceNames[] = { "Game", "2x", "3x", "Full" };

template <typename T>
void read(const json& j, const char* key, T& out) {
    auto it = j.find(key);
    if (it == j.end()) return;
    try {
        T value = it->template get<T>();
        out = value;
    } catch (const json::exception&) {
        std::fprintf(stderr, "graphics.json: ignoring invalid value for \"%s\"\n", key);
    }
}

void save(const GraphicsConfig& c) {
    json j = {
        { "resolution", c.res_option },               // Original, Original2x, Auto (= window resolution)
        { "supersampling", c.ds_option },             // 1-4: render N times larger and downsample (Original modes)
        { "window_mode", c.wm_option },               // Windowed, Fullscreen
        { "aspect_ratio", c.ar_option },              // Original (4:3), Expand (match window), Manual
        { "hud_ratio", c.hr_option },                 // Original, Clamp16x9, Full
        { "antialiasing", c.msaa_option },            // None, MSAA2X, MSAA4X, MSAA8X
        { "refresh_rate", c.rr_option },              // Original, Display, Manual
        { "refresh_rate_manual", c.rr_manual_value },
        { "high_precision_framebuffer", c.hpfb_option },
        { "graphics_api", c.api_option },
        { "window_width", window_settings.width },
        { "window_height", window_settings.height },
        { "developer_mode", c.developer_mode },
        { "render_height", c.res_manual_height },     // 0 = window resolution; else 720, 1080, 1440, 2160
        { "remove_letterbox", enhancements.remove_letterbox }, // start in DISPLAY NORMAL (no cinema bars)
        { "fog", enhancements.fog },
        { "draw_distance", kDrawDistanceNames[(int)enhancements.draw_distance] }, // Game, 2x, 3x, Full
        { "rumble", enhancements.rumble },                     // controller rumble (saves still work)
    };
    std::ofstream out(config_path);
    out << j.dump(4) << "\n";
}

} // namespace

void superman64::graphics::load(const std::filesystem::path& path) {
    config_path = path;
    GraphicsConfig c = defaults();
    std::ifstream in(path);
    if (in) {
        try {
            json j = json::parse(in);
            read(j, "resolution", c.res_option);
            read(j, "supersampling", c.ds_option);
            read(j, "window_mode", c.wm_option);
            read(j, "aspect_ratio", c.ar_option);
            read(j, "hud_ratio", c.hr_option);
            read(j, "antialiasing", c.msaa_option);
            read(j, "refresh_rate", c.rr_option);
            read(j, "refresh_rate_manual", c.rr_manual_value);
            read(j, "high_precision_framebuffer", c.hpfb_option);
            read(j, "graphics_api", c.api_option);
            read(j, "window_width", window_settings.width);
            read(j, "window_height", window_settings.height);
            read(j, "developer_mode", c.developer_mode);
            read(j, "remove_letterbox", enhancements.remove_letterbox);
            read(j, "rumble", enhancements.rumble);
            read(j, "render_height", c.res_manual_height);
            read(j, "fog", enhancements.fog);
            bool full = false;  // up to 1.1.3: the game's own or the whole map
            read(j, "full_draw_distance", full);
            std::string distance = full ? "Full" : "Game";
            read(j, "draw_distance", distance);
            for (int i = 0; i < (int)DrawDistance::Count; i++)
                if (distance == kDrawDistanceNames[i]) enhancements.draw_distance = (DrawDistance)i;
        } catch (const json::exception& e) {
            std::fprintf(stderr, "graphics.json: %s; using defaults\n", e.what());
        }
    }
    c.ds_option = std::clamp(c.ds_option, 1, 4);
    c.rr_manual_value = std::clamp(c.rr_manual_value, 20, 1000);
    set_graphics_config(c);
    save(c);
}

const superman64::graphics::WindowSettings& superman64::graphics::window() {
    return window_settings;
}

void superman64::graphics::set_fullscreen(bool fullscreen) {
    GraphicsConfig c = get_graphics_config();
    c.wm_option = fullscreen ? WindowMode::Fullscreen : WindowMode::Windowed;
    set_graphics_config(c);
    save(c);
}

void superman64::graphics::set_window_size(int width, int height) {
    window_settings.width = width;
    window_settings.height = height;
    save(get_graphics_config());
}

const superman64::graphics::Enhancements& superman64::graphics::enhancements_config() {
    return enhancements;
}

void superman64::graphics::apply_graphics(const GraphicsConfig& config) {
    set_graphics_config(config);
    save(config);
}

void superman64::graphics::apply_enhancements(const Enhancements& e) {
    enhancements = e;
    save(get_graphics_config());
}

extern "C" int superman64_fog_enabled(void) {
    return enhancements.fog ? 1 : 0;
}

// DRAW DISTANCE: the level's own view distance, as the game set it, and the value to use instead. Full reaches
// across the whole map (72 x 72 cells of 512 units at most); the culling grid and draw list are sized to it
// (src/world_cull.cpp).
static int32_t game_view_distance = 0;
constexpr int32_t kFullViewDistance = 96 * 512;

static int32_t view_distance_for(int32_t game_value) {
    const int32_t full = std::max(game_value, kFullViewDistance);
    switch (enhancements.draw_distance) {
        case DrawDistance::X2: return std::min(game_value * 2, full);
        case DrawDistance::X3: return std::min(game_value * 3, full);
        case DrawDistance::Full: return full;
        default: return game_value;
    }
}

extern "C" int32_t superman64_view_distance(int32_t game_value) {
    game_view_distance = game_value;
    return view_distance_for(game_value);
}

int32_t superman64::graphics::current_view_distance() {
    return game_view_distance > 0 ? view_distance_for(game_view_distance) : 0;
}

extern "C" int superman64_aspect_is_expand(void) {
    return ultramodern::renderer::get_graphics_config().ar_option == ultramodern::renderer::AspectRatio::Expand ? 1 : 0;
}

extern "C" int superman64_remove_letterbox(void) {
    return enhancements.remove_letterbox ? 1 : 0;
}

extern "C" int superman64_rumble_and_saves(void) {
    return enhancements.rumble ? 1 : 0;
}
