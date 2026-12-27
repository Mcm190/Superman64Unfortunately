// PC OPTIONS: a sub-screen of the game's own menus (the pause menu's unused item slot 4, and the main
// menu's OPTIONS), drawn with the game's text routine so it looks native. Every change applies at once and
// is saved to graphics.json, so both menus always show the same settings.
//
// Game addresses (EU) are documented in docs/ROADMAP.md, "PC OPTIONS menu".
#include <array>
#include <cstdint>
#include <cstring>
#include <string>

#include "librecomp/helpers.hpp"
#include "ultramodern/config.hpp"

#include "superman_graphics.h"

extern "C" void func_8009CB08(uint8_t* rdram, recomp_context* ctx); // pause font: (str, x centre, y, alpha, sx, sy, 1)
extern "C" void func_8009BDA8(uint8_t* rdram, recomp_context* ctx); // title font: (str, x left, y, alpha, sx, sy, 0)
extern "C" void func_8009BC98(uint8_t* rdram, recomp_context* ctx); // title font: width of str
extern "C" void func_800956FC(uint8_t* rdram, recomp_context* ctx); // title screens / main menu, per frame

namespace {

using namespace ultramodern::renderer;

constexpr gpr addr(uint32_t a) { return (gpr)(int32_t)a; }

const gpr kHeldButtons = addr(0x800EA3A8); // u16
const gpr kStickX = addr(0x800EA3A0);      // s8
const gpr kStickY = addr(0x800EA3A4);      // s8, + is up
const gpr kFrameCounter = addr(0x800D64E8);
const gpr kDisplayListHead = addr(0x800F2D34);

constexpr uint16_t BTN_A = 0x8000, BTN_B = 0x4000, BTN_START = 0x1000;
constexpr uint16_t BTN_DU = 0x0800, BTN_DD = 0x0400, BTN_DL = 0x0200, BTN_DR = 0x0100;

enum Item { Resolution, Aspect, Fullscreen, FrameRate, Antialias, Fog, DrawDistance, Rumble, Back, ItemCount };

constexpr std::array<int, 5> kHeights = { 0, 720, 1080, 1440, 2160 };
constexpr std::array<const char*, 4> kDistanceNames = { "GAME", "2X GAME", "3X GAME", "FULL" };
constexpr std::array<const char*, 5> kHeightNames = { "AUTO", "720P", "1080P", "1440P", "4K" };

enum class Style { Pause, Title };

const gpr kTitleMenu = addr(0x801C9504);   // s16: which title menu is showing (2 = OPTIONS)
const gpr kTitleCursor = addr(0x801C950A); // s16
constexpr int16_t kTitleEmptyMenu = 11;    // a title menu with no items: the game draws only its backdrop

struct State {
    bool active = false;
    Style style = Style::Pause;
    bool in_title_wrap = false;
    bool closing = false;  // waiting for every button to be released before handing back to the game's menu
    int cursor = 0;
    uint16_t prev_buttons = 0xFFFF;
    int prev_dx = 0, prev_dy = 0;
    uint32_t last_frame = 0;
    gpr return_cursor_addr = 0;  // the game menu's cursor, set back onto the PC OPTIONS entry on close
    int return_cursor = 0;
    gpr latch_addr = 0, held_addr = 0;  // the game menu's release-latch pair, cleared on close
} state;

template <typename T, size_t N>
int index_of(const std::array<T, N>& a, T v) {
    for (size_t i = 0; i < N; i++) if (a[i] == v) return (int)i;
    return 0;
}

int wrap(int v, int n) { return ((v % n) + n) % n; }

std::string value_text(Item item) {
    const GraphicsConfig& g = get_graphics_config();
    const auto& e = superman64::graphics::enhancements_config();
    switch (item) {
        case Resolution: return kHeightNames[index_of(kHeights, g.res_manual_height)];
        case Aspect: return g.ar_option == AspectRatio::Original ? "ORIGINAL" : "WIDE";
        case Fullscreen: return g.wm_option == WindowMode::Fullscreen ? "ON" : "OFF";
        case FrameRate:
            if (g.rr_option == RefreshRate::Original) return "ORIGINAL";
            if (g.rr_option == RefreshRate::Display) return "DISPLAY";
            return std::to_string(g.rr_manual_value);
        case Antialias:
            switch (g.msaa_option) {
                case Antialiasing::MSAA2X: return "2X";
                case Antialiasing::MSAA4X: return "4X";
                case Antialiasing::MSAA8X: return "8X";
                default: return "OFF";
            }
        case Fog: return e.fog ? "ON" : "OFF";
        case DrawDistance: return kDistanceNames[(int)e.draw_distance];
        case Rumble: return e.rumble ? "ON" : "OFF";
        default: return "";
    }
}

const char* item_name(Item item) {
    switch (item) {
        case Resolution: return "RESOLUTION";
        case Aspect: return "ASPECT RATIO";
        case Fullscreen: return "FULLSCREEN";
        case FrameRate: return "FRAME RATE";
        case Antialias: return "ANTI ALIASING";
        case Fog: return "FOG";
        case DrawDistance: return "DRAW DISTANCE";
        case Rumble: return "RUMBLE";
        case Back: return "BACK";
        default: return "";
    }
}

void change(uint8_t* rdram, Item item, int dir) {
    GraphicsConfig g = get_graphics_config();
    auto e = superman64::graphics::enhancements_config();
    switch (item) {
        case Resolution:
            g.res_option = ultramodern::renderer::Resolution::Auto;
            g.res_manual_height = kHeights[wrap(index_of(kHeights, g.res_manual_height) + dir, (int)kHeights.size())];
            break;
        case Aspect:
            g.ar_option = g.ar_option == AspectRatio::Original ? AspectRatio::Expand : AspectRatio::Original;
            break;
        case Fullscreen:
            g.wm_option = g.wm_option == WindowMode::Fullscreen ? WindowMode::Windowed : WindowMode::Fullscreen;
            break;
        case FrameRate: {
            // ORIGINAL (the game's 25), 60, 120
            int cur = g.rr_option == RefreshRate::Original ? 0 : (g.rr_manual_value >= 120 ? 2 : 1);
            int next = wrap(cur + dir, 3);
            g.rr_option = next == 0 ? RefreshRate::Original : RefreshRate::Manual;
            g.rr_manual_value = next == 2 ? 120 : 60;
            break;
        }
        case Antialias: {
            constexpr std::array<Antialiasing, 4> modes = { Antialiasing::None, Antialiasing::MSAA2X, Antialiasing::MSAA4X, Antialiasing::MSAA8X };
            g.msaa_option = modes[wrap(index_of(modes, g.msaa_option) + dir, 4)];
            break;
        }
        case Fog: e.fog = !e.fog; break;
        case DrawDistance:
            e.draw_distance = (superman64::graphics::DrawDistance)wrap((int)e.draw_distance + dir, (int)kDistanceNames.size());
            break;
        case Rumble: e.rumble = !e.rumble; break;
        default: return;
    }
    if (item == Fog || item == DrawDistance || item == Rumble) {
        superman64::graphics::apply_enhancements(e);
        if (item == DrawDistance) {
            int32_t d = superman64::graphics::current_view_distance();
            if (d > 0) MEM_W(0, addr(0x8013B92C)) = d; // live: far plane, fog and culling all read it
        }
    } else {
        superman64::graphics::apply_graphics(g);
    }
}

// Draw one line, centred, with the game's own text routine for the menu it was opened from. The string lives
// on the game stack frame made by the caller.
void draw_text(uint8_t* rdram, recomp_context* ctx, const std::string& text, int y, int alpha, float scale) {
    gpr buf = ctx->r29 + 0x40;
    size_t n = std::min<size_t>(text.size(), 0xBE);
    for (size_t i = 0; i < n; i++) MEM_B(i, buf) = text[i];
    MEM_B(n, buf) = 0;
    uint32_t bits;
    std::memcpy(&bits, &scale, 4);
    int x = 160;
    if (state.style == Style::Title) {
        ctx->r4 = buf;
        func_8009BC98(rdram, ctx);
        x = (320 - (int)((int32_t)ctx->r2 * scale)) / 2;
    }
    ctx->r4 = buf;
    ctx->r5 = x;
    ctx->r6 = y;
    ctx->r7 = alpha;
    MEM_W(0x10, ctx->r29) = bits;
    MEM_W(0x14, ctx->r29) = bits;
    MEM_W(0x18, ctx->r29) = state.style == Style::Title ? 0 : 1;
    if (state.style == Style::Title) func_8009BDA8(rdram, ctx);
    else func_8009CB08(rdram, ctx);
}

void push_dl(uint8_t* rdram, uint32_t w0, uint32_t w1) {
    gpr head = (gpr)(int32_t)MEM_W(0, kDisplayListHead);
    MEM_W(0, head) = w0;
    MEM_W(4, head) = w1;
    MEM_W(0, kDisplayListHead) = (int32_t)(head + 8);
}

} // namespace

// Called when the game menu's PC OPTIONS entry is confirmed. The game's cursor and release latch addresses
// are passed so the menu can be handed back cleanly.
extern "C" void superman64_pc_menu_open(uint8_t* rdram, uint32_t cursor_addr, int cursor_value, uint32_t latch_addr, uint32_t held_addr, int title) {
    state = State{};
    state.active = true;
    state.style = title ? Style::Title : Style::Pause;
    state.prev_buttons = MEM_HU(0, kHeldButtons);
    state.last_frame = (uint32_t)MEM_W(0, kFrameCounter);
    state.return_cursor_addr = addr(cursor_addr);
    state.return_cursor = cursor_value;
    state.latch_addr = addr(latch_addr);
    state.held_addr = addr(held_addr);
}

namespace {

// Input and settings changes for one frame. held/stick are read before the game's menu could see them.
void update(uint8_t* rdram, uint16_t held, int sx, int sy) {
    if (state.closing) {
        if (held == 0 && sx == 0 && sy == 0) {
            state.active = false;
            if (state.return_cursor_addr) MEM_H(0, state.return_cursor_addr) = state.return_cursor;
            if (state.latch_addr) MEM_H(0, state.latch_addr) = 0;
            if (state.held_addr) MEM_H(0, state.held_addr) = 0;
        }
    } else {
        uint16_t pressed = held & ~state.prev_buttons;
        int dy = ((held & BTN_DU) || sy > 0) ? -1 : ((held & BTN_DD) || sy < 0) ? 1 : 0;
        int dx = ((held & BTN_DL) || sx < 0) ? -1 : ((held & BTN_DR) || sx > 0) ? 1 : 0;
        if (dy != 0 && dy != state.prev_dy) state.cursor = wrap(state.cursor + dy, ItemCount);
        if (dx != 0 && dx != state.prev_dx) change(rdram, (Item)state.cursor, dx);
        state.prev_dx = dx;
        state.prev_dy = dy;
        if (pressed & BTN_A) {
            if (state.cursor == Back) state.closing = true;
            else change(rdram, (Item)state.cursor, 1);
        }
        if (pressed & (BTN_B | BTN_START)) state.closing = true;
    }
    state.prev_buttons = held;
}

void draw(uint8_t* rdram, recomp_context* ctx, uint32_t frame) {
    gpr saved_sp = ctx->r29;
    ctx->r29 -= 0x100;
    const bool title = state.style == Style::Title;
    const int top = title ? 12 : 30, title_gap = title ? 26 : 26, line = title ? 19 : 20;
    draw_text(rdram, ctx, "PC OPTIONS", top, 0xFF, title ? 0.8f : 1.0f);
    for (int i = 0; i < ItemCount; i++) {
        Item item = (Item)i;
        std::string text = item_name(item);
        std::string value = value_text(item);
        if (!value.empty()) text += "  " + value;
        // The selected line blinks like the game's own menus.
        int alpha = (i == state.cursor && (frame & 0xF) >= 8) ? 0x7F : 0xFF;
        draw_text(rdram, ctx, text, top + title_gap + i * line, alpha, title ? 0.6f : 0.8f);
    }
    ctx->r29 = saved_sp;
}

} // namespace

// Pause menu (func_800A4498) entry. Returns 1 when it has drawn and handled the PC OPTIONS screen this frame
// (the game's pause menu is then skipped), 0 to let the pause menu run.
extern "C" int superman64_pc_menu_frame(uint8_t* rdram, recomp_context* ctx) {
    if (!state.active || state.style != Style::Pause) return 0;

    uint32_t frame = (uint32_t)MEM_W(0, kFrameCounter);
    if (frame - state.last_frame > 4) {
        // The pause menu stopped running (e.g. unpaused) since the last frame: start fresh next time.
        state.active = false;
        return 0;
    }
    state.last_frame = frame;

    update(rdram, MEM_HU(0, kHeldButtons), MEM_B(0, kStickX) / 0x30, MEM_B(0, kStickY) / 0x30);

    // The same pipe sync and full-screen scissor the pause menu sets before its text.
    push_dl(rdram, 0xE7000000, 0x00000000);
    push_dl(rdram, 0xED000000, 0x005003C0);
    draw(rdram, ctx, frame);
    return 1;
}

// Title screens (func_800956FC) entry. While PC OPTIONS is open from the main menu's OPTIONS, the game's title
// code still runs (backdrop, animation, music) but shows an empty menu and sees no input; the options are drawn
// over it in the title font. Returns 1 when it has run the frame.
extern "C" int superman64_pc_menu_title(uint8_t* rdram, recomp_context* ctx) {
    if (!state.active || state.style != Style::Title || state.in_title_wrap) return 0;

    uint16_t held = MEM_HU(0, kHeldButtons);
    int8_t raw_sx = MEM_B(0, kStickX), raw_sy = MEM_B(0, kStickY);
    int16_t menu = MEM_H(0, kTitleMenu);

    MEM_H(0, kHeldButtons) = 0;
    MEM_B(0, kStickX) = 0;
    MEM_B(0, kStickY) = 0;
    MEM_H(0, kTitleMenu) = kTitleEmptyMenu;
    state.in_title_wrap = true;
    gpr sp = ctx->r29;
    func_800956FC(rdram, ctx);
    ctx->r29 = sp;
    state.in_title_wrap = false;
    if (MEM_H(0, kTitleMenu) == kTitleEmptyMenu) MEM_H(0, kTitleMenu) = menu;
    MEM_H(0, kHeldButtons) = held;
    MEM_B(0, kStickX) = raw_sx;
    MEM_B(0, kStickY) = raw_sy;

    update(rdram, held, raw_sx / 0x30, raw_sy / 0x30);
    draw(rdram, ctx, (uint32_t)MEM_W(0, kFrameCounter));
    return 1;
}

// Main menu OPTIONS (title menu 2) gets a sixth item, string id 60, "PC OPTIONS". The title data is reloaded
// with the title screens, so this runs every frame and only touches the list while it is the original one.
extern "C" void superman64_title_menu_add_entry(uint8_t* rdram) {
    const gpr count = addr(0x8028A660 + 2 * 2);
    const gpr items = addr(0x8028A678 + 16 * 2);
    if (MEM_H(0, count) == 5 && MEM_H(2 * 4, items) == 40 /* BIOGRAPHY */) {
        MEM_H(2 * 5, items) = 60;
        MEM_H(0, count) = 6;
    }
}

extern "C" int superman64_pc_menu_active(void) {
    return state.active ? 1 : 0;
}

// The menu entry's label, written into a game text buffer.
extern "C" void superman64_pc_menu_label(uint8_t* rdram, gpr buffer) {
    const char* label = "PC OPTIONS";
    size_t i = 0;
    for (; label[i]; i++) MEM_B(i, buffer) = label[i];
    MEM_B(i, buffer) = 0;
}
