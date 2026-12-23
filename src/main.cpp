// Superman 64: Recompiled — host executable (boot bring-up build).
// Audio queueing and window setup are adapted from Zelda64Recomp (src/main/main.cpp, GPL-3.0).
//
// Usage: Superman64Recompiled [path/to/rom.z64]
//   With no ROM stored yet, the setup window asks for one. The game code is then built from it on this machine
//   (src/launcher.cpp) and loaded (src/gamelib_host.cpp); afterwards the program starts straight into the game.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cinttypes>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

#define SDL_MAIN_HANDLED
#ifdef _WIN32
#include "SDL.h"
#include "SDL_syswm.h"
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <timeapi.h>
#else
#include "SDL2/SDL.h"
#include "SDL2/SDL_syswm.h"
#undef None
#undef Status
#undef LockMask
#undef ControlMask
#undef Success
#undef Always
#endif

#include "ultramodern/ultra64.h"
#include "ultramodern/ultramodern.hpp"
#include "librecomp/game.hpp"
#include "librecomp/rsp.hpp"
#include "ultramodern/renderer_context.hpp"

#include "superman_render.h"
#include "superman_pak.h"
#include "superman_graphics.h"
#include "superman_icon.h"
#include "gamelib_host.h"
#include "rl_achievements.h"

static const std::string version_string = "1.1.3";
static const std::u8string game_id = u8"superman64.n64.eu";
static std::atomic<uint64_t> audio_task_count{0};
extern std::atomic<uint64_t> superman64_dl_count; // src/rt64_render_context.cpp

// ---------------------------------------------------------------------------------------------
// Window
// ---------------------------------------------------------------------------------------------
static SDL_Window* window = nullptr;

static void message_box(const char* msg) {
    std::fprintf(stderr, "%s\n", msg);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Superman 64: Recompiled", msg, window);
}

static ultramodern::gfx_callbacks_t::gfx_data_t create_gfx() {
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        message_box(SDL_GetError());
        std::exit(EXIT_FAILURE);
    }
    std::printf("SDL video driver: %s\n", SDL_GetCurrentVideoDriver());
    return {};
}

static ultramodern::renderer::WindowHandle create_window(ultramodern::gfx_callbacks_t::gfx_data_t) {
    uint32_t flags = SDL_WINDOW_RESIZABLE;
#if defined(RT64_SDL_WINDOW_VULKAN)
    flags |= SDL_WINDOW_VULKAN;
#endif
    const auto& ws = superman64::graphics::window();
    if (ultramodern::renderer::get_graphics_config().wm_option == ultramodern::renderer::WindowMode::Fullscreen) {
        flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    }
    window = SDL_CreateWindow("Superman 64: Recompiled", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                              std::max(ws.width, 320), std::max(ws.height, 240), flags);
    if (window == nullptr) {
        message_box(SDL_GetError());
        std::exit(EXIT_FAILURE);
    }
    // Title bar / taskbar / alt-tab icon (on Windows the exe's own icon comes from res/superman64.rc).
    if (SDL_Surface* icon = SDL_CreateRGBSurfaceWithFormatFrom(const_cast<uint8_t*>(kSupermanIconRGBA),
            kSupermanIconSize, kSupermanIconSize, 32, kSupermanIconSize * 4, SDL_PIXELFORMAT_RGBA32)) {
        SDL_SetWindowIcon(window, icon);
        SDL_FreeSurface(icon);
    }
#if defined(SDL_VIDEO_DRIVER_X11) && !defined(_WIN32)
    {
        // For automated captures (tools/shot.sh): with SDL_VIDEODRIVER=x11 the window can be grabbed by id.
        SDL_SysWMinfo info;
        SDL_VERSION(&info.version);
        if (SDL_GetWindowWMInfo(window, &info) && info.subsystem == SDL_SYSWM_X11) {
            std::printf("X11 window: 0x%lx\n", (unsigned long)info.info.x11.window);
            std::fflush(stdout);
        }
    }
#endif
#if defined(_WIN32)
    SDL_SysWMinfo wmInfo;
    SDL_VERSION(&wmInfo.version);
    SDL_GetWindowWMInfo(window, &wmInfo);
    return ultramodern::renderer::WindowHandle{ wmInfo.info.win.window, GetCurrentThreadId() };
#else
    return window;
#endif
}

// ---------------------------------------------------------------------------------------------
// Input. Data-driven bindings so a remapping UI / config file can replace the defaults later.
// ---------------------------------------------------------------------------------------------
namespace input {
enum N64Button : uint16_t {
    A = 0x8000, B = 0x4000, Z = 0x2000, START = 0x1000,
    DPAD_UP = 0x0800, DPAD_DOWN = 0x0400, DPAD_LEFT = 0x0200, DPAD_RIGHT = 0x0100,
    L = 0x0020, R = 0x0010,
    C_UP = 0x0008, C_DOWN = 0x0004, C_LEFT = 0x0002, C_RIGHT = 0x0001,
};

struct Binding {
    enum class Kind { Key, PadButton, PadAxisPositive, PadAxisNegative } kind;
    int code; // SDL_Scancode, SDL_GameControllerButton or SDL_GameControllerAxis
};

struct ButtonMapping {
    uint16_t mask;
    std::vector<Binding> bindings;
};

enum class StickDir { Up, Down, Left, Right };
struct StickMapping {
    StickDir dir;
    std::vector<Binding> bindings;
};

using K = Binding::Kind;
static std::vector<ButtonMapping> button_map = {
    { A,           {{K::Key, SDL_SCANCODE_SPACE},  {K::PadButton, SDL_CONTROLLER_BUTTON_A}} },
    { B,           {{K::Key, SDL_SCANCODE_LSHIFT}, {K::PadButton, SDL_CONTROLLER_BUTTON_X}} },
    { Z,           {{K::Key, SDL_SCANCODE_Q},      {K::PadAxisPositive, SDL_CONTROLLER_AXIS_TRIGGERLEFT}} },
    { START,       {{K::Key, SDL_SCANCODE_RETURN}, {K::PadButton, SDL_CONTROLLER_BUTTON_START}} },
    { L,           {{K::Key, SDL_SCANCODE_R},      {K::PadButton, SDL_CONTROLLER_BUTTON_LEFTSHOULDER}} },
    { R,           {{K::Key, SDL_SCANCODE_E},      {K::PadAxisPositive, SDL_CONTROLLER_AXIS_TRIGGERRIGHT},
                    {K::PadButton, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER}} },
    { DPAD_UP,     {{K::Key, SDL_SCANCODE_1}, {K::PadButton, SDL_CONTROLLER_BUTTON_DPAD_UP}} },
    { DPAD_DOWN,   {{K::Key, SDL_SCANCODE_2}, {K::PadButton, SDL_CONTROLLER_BUTTON_DPAD_DOWN}} },
    { DPAD_LEFT,   {{K::Key, SDL_SCANCODE_3}, {K::PadButton, SDL_CONTROLLER_BUTTON_DPAD_LEFT}} },
    { DPAD_RIGHT,  {{K::Key, SDL_SCANCODE_4}, {K::PadButton, SDL_CONTROLLER_BUTTON_DPAD_RIGHT}} },
    { C_UP,        {{K::Key, SDL_SCANCODE_UP},    {K::PadAxisNegative, SDL_CONTROLLER_AXIS_RIGHTY}} },
    { C_DOWN,      {{K::Key, SDL_SCANCODE_DOWN},  {K::PadAxisPositive, SDL_CONTROLLER_AXIS_RIGHTY}} },
    { C_LEFT,      {{K::Key, SDL_SCANCODE_LEFT},  {K::PadAxisNegative, SDL_CONTROLLER_AXIS_RIGHTX}} },
    { C_RIGHT,     {{K::Key, SDL_SCANCODE_RIGHT}, {K::PadAxisPositive, SDL_CONTROLLER_AXIS_RIGHTX}} },
};
static std::vector<StickMapping> stick_map = {
    { StickDir::Up,    {{K::Key, SDL_SCANCODE_W}, {K::PadAxisNegative, SDL_CONTROLLER_AXIS_LEFTY}} },
    { StickDir::Down,  {{K::Key, SDL_SCANCODE_S}, {K::PadAxisPositive, SDL_CONTROLLER_AXIS_LEFTY}} },
    { StickDir::Left,  {{K::Key, SDL_SCANCODE_A}, {K::PadAxisNegative, SDL_CONTROLLER_AXIS_LEFTX}} },
    { StickDir::Right, {{K::Key, SDL_SCANCODE_D}, {K::PadAxisPositive, SDL_CONTROLLER_AXIS_LEFTX}} },
};

constexpr float button_axis_threshold = 0.5f;
constexpr float stick_deadzone = 0.12f;

struct State {
    uint16_t buttons = 0;
    float x = 0.0f, y = 0.0f;
};
static std::mutex state_mutex;
static State current_state;
static SDL_GameController* controller = nullptr;

static float axis_value(int axis) {
    if (controller == nullptr) return 0.0f;
    return SDL_GameControllerGetAxis(controller, static_cast<SDL_GameControllerAxis>(axis)) / 32767.0f;
}

// Returns 0..1 for how strongly a binding is held.
static float binding_value(const Binding& b, const uint8_t* keys) {
    switch (b.kind) {
        case K::Key: return keys[b.code] ? 1.0f : 0.0f;
        case K::PadButton:
            return (controller && SDL_GameControllerGetButton(controller, static_cast<SDL_GameControllerButton>(b.code))) ? 1.0f : 0.0f;
        case K::PadAxisPositive: return std::max(axis_value(b.code), 0.0f);
        case K::PadAxisNegative: return std::max(-axis_value(b.code), 0.0f);
    }
    return 0.0f;
}

static float mapping_value(const std::vector<Binding>& bindings, const uint8_t* keys) {
    float v = 0.0f;
    for (const Binding& b : bindings) v = std::max(v, binding_value(b, keys));
    return v;
}

// Called on the main thread after pumping SDL events.
static void update_state() {
    const uint8_t* keys = SDL_GetKeyboardState(nullptr);
    State s;
    for (const ButtonMapping& m : button_map) {
        if (mapping_value(m.bindings, keys) >= button_axis_threshold) s.buttons |= m.mask;
    }
    float dirs[4] = {};
    for (const StickMapping& m : stick_map) dirs[static_cast<int>(m.dir)] = mapping_value(m.bindings, keys);
    s.x = dirs[static_cast<int>(StickDir::Right)] - dirs[static_cast<int>(StickDir::Left)];
    s.y = dirs[static_cast<int>(StickDir::Up)] - dirs[static_cast<int>(StickDir::Down)];
    float mag = std::sqrt(s.x * s.x + s.y * s.y);
    if (mag < stick_deadzone) {
        s.x = s.y = 0.0f;
    } else if (mag > 1.0f) {
        s.x /= mag;
        s.y /= mag;
    }
    std::lock_guard lock{ state_mutex };
    current_state = s;
}

static void poll_input() {}

// Scripted input for automated testing: SUPERMAN64_INPUT_SCRIPT="<at>:<inputs>:<hold>,..." where <at> and
// <hold> are seconds since launch and <inputs> is '+'-joined names: A B Z START L R DUP DDOWN DLEFT
// DRIGHT CUP CDOWN CLEFT CRIGHT, and SUP SDOWN SLEFT SRIGHT for a full stick push.
// Example: "20:START:0.2,23:A:0.2,30:SUP:2". Scripted inputs are added to live input.
struct ScriptedInput {
    double at, until;
    uint16_t buttons;
    float x, y;
};
static std::vector<ScriptedInput> input_script;
static const auto launch_time = std::chrono::steady_clock::now();

static void load_input_script() {
    const char* env = std::getenv("SUPERMAN64_INPUT_SCRIPT");
    if (env == nullptr) return;
    static const std::pair<const char*, uint16_t> names[] = {
        { "A", A }, { "B", B }, { "Z", Z }, { "START", START }, { "L", L }, { "R", R },
        { "DUP", DPAD_UP }, { "DDOWN", DPAD_DOWN }, { "DLEFT", DPAD_LEFT }, { "DRIGHT", DPAD_RIGHT },
        { "CUP", C_UP }, { "CDOWN", C_DOWN }, { "CLEFT", C_LEFT }, { "CRIGHT", C_RIGHT },
    };
    std::string spec = env;
    size_t pos = 0;
    while (pos < spec.size()) {
        size_t end = spec.find(',', pos);
        if (end == std::string::npos) end = spec.size();
        std::string entry = spec.substr(pos, end - pos);
        pos = end + 1;
        size_t c1 = entry.find(':'), c2 = entry.rfind(':');
        if (c1 == std::string::npos || c2 == c1) continue;
        ScriptedInput in{ std::atof(entry.c_str()), 0, 0, 0.0f, 0.0f };
        in.until = in.at + std::atof(entry.c_str() + c2 + 1);
        std::string inputs = entry.substr(c1 + 1, c2 - c1 - 1) + "+";
        for (size_t p = 0, q; (q = inputs.find('+', p)) != std::string::npos; p = q + 1) {
            std::string name = inputs.substr(p, q - p);
            if (name == "SUP") in.y = 1.0f;
            else if (name == "SDOWN") in.y = -1.0f;
            else if (name == "SLEFT") in.x = -1.0f;
            else if (name == "SRIGHT") in.x = 1.0f;
            else for (const auto& [n, mask] : names) if (name == n) in.buttons |= mask;
        }
        input_script.push_back(in);
    }
    std::printf("Input script: %zu entries\n", input_script.size());
}

static bool get_input(int controller_num, uint16_t* buttons, float* x, float* y) {
    if (controller_num != 0) return false;
    std::lock_guard lock{ state_mutex };
    *buttons = current_state.buttons;
    *x = current_state.x;
    *y = current_state.y;
    if (!input_script.empty()) {
        double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - launch_time).count();
        for (const ScriptedInput& in : input_script) {
            if (t >= in.at && t < in.until) {
                *buttons |= in.buttons;
                if (in.x != 0.0f) *x = in.x;
                if (in.y != 0.0f) *y = in.y;
            }
        }
    }
    return true;
}

static void set_rumble(int controller_num, bool rumble) {
    if (!superman64::graphics::enhancements_config().rumble) rumble = false; // PC OPTIONS > RUMBLE OFF
    if (controller_num == 0 && controller != nullptr) {
        SDL_GameControllerRumble(controller, rumble ? 0xFFFF : 0, rumble ? 0xFFFF : 0, rumble ? 1000 : 0);
    }
}

static ultramodern::input::connected_device_info_t get_connected_device_info(int controller_num) {
    if (controller_num == 0) {
        // Port 1 always has a controller (keyboard or pad). Its pak reports as a Rumble Pak when rumble
        // is on (a pak_probe hook still opens it for saves), or as a Controller Pak otherwise.
        using ultramodern::input::Pak;
        Pak pak = Pak::None;
        if (superman64::pak::present(0)) {
            pak = superman64::graphics::enhancements_config().rumble ? Pak::RumblePak : Pak::ControllerPak;
        }
        return { ultramodern::input::Device::Controller, pak };
    }
    return { ultramodern::input::Device::None, ultramodern::input::Pak::None };
}

static void handle_event(const SDL_Event& event) {
    switch (event.type) {
        case SDL_CONTROLLERDEVICEADDED:
            if (controller == nullptr) {
                controller = SDL_GameControllerOpen(event.cdevice.which);
                if (controller) std::printf("Controller connected: %s\n", SDL_GameControllerName(controller));
            }
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            if (controller && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller)) == event.cdevice.which) {
                SDL_GameControllerClose(controller);
                controller = nullptr;
            }
            break;
    }
}
} // namespace input

// F11 or Alt+Enter toggles borderless fullscreen. The windowed size is remembered in graphics.json.
static void handle_window_event(const SDL_Event& event) {
    if (event.type == SDL_KEYDOWN && !event.key.repeat &&
        (event.key.keysym.scancode == SDL_SCANCODE_F11 ||
         (event.key.keysym.scancode == SDL_SCANCODE_RETURN && (event.key.keysym.mod & KMOD_ALT)))) {
        bool fullscreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP) == 0;
        SDL_SetWindowFullscreen(window, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        superman64::graphics::set_fullscreen(fullscreen);
    }
    else if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED &&
             (SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_MAXIMIZED)) == 0) {
        superman64::graphics::set_window_size(event.window.data1, event.window.data2);
    }
}

// The game is started from the main loop once the runtime is up, as a launcher UI would. The VI
// thread must complete one pre-game iteration (which installs a dummy VI mode in both VI states and
// sets VI_ORIGIN_REG) before the game starts, or it dereferences a null mode.
static std::u8string pending_game_id;

// Reverse-engineering aid: SUPERMAN64_RDRAM_DUMP="t1,t2,..." writes the game's 8 MiB of RDRAM, in N64 (big-endian)
// byte order, to rdram_<t>.bin in the working directory at each listed second since launch.
static void debug_rdram_dump() {
    static std::vector<uint32_t> times = [] {
        std::vector<uint32_t> v;
        if (const char* env = std::getenv("SUPERMAN64_RDRAM_DUMP")) {
            for (const char* p = env; *p;) {
                char* end;
                unsigned long t = std::strtoul(p, &end, 10);
                if (end == p) break;
                v.push_back((uint32_t)t);
                p = *end ? end + 1 : end;
            }
        }
        return v;
    }();
    extern uint8_t* game_rdram_ptr();
    uint8_t* rdram = game_rdram_ptr();
    if (times.empty() || rdram == nullptr) return;
    uint32_t now = SDL_GetTicks() / 1000;
    for (auto it = times.begin(); it != times.end();) {
        if (now < *it) { ++it; continue; }
        std::vector<uint8_t> be(0x800000);
        for (size_t i = 0; i < be.size(); i++) be[i] = rdram[i ^ 3];
        std::string name = "rdram_" + std::to_string(*it) + ".bin";
        if (FILE* f = std::fopen(name.c_str(), "wb")) { std::fwrite(be.data(), 1, be.size(), f); std::fclose(f); }
        std::printf("[debug] wrote %s\n", name.c_str());
        it = times.erase(it);
    }
}

extern "C" void superman64_set_window_aspect(float aspect);

static void update_gfx(void*) {
    if (!pending_game_id.empty() && ultramodern::renderer::get_vi_regs()->VI_ORIGIN_REG != 0) {
        recomp::start_game(pending_game_id);
        pending_game_id.clear();
    }

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) {
            ultramodern::quit();
            return;
        }
        handle_window_event(event);
        input::handle_event(event);
    }
    input::update_state();
    debug_rdram_dump();

    // PC OPTIONS > FULLSCREEN (set from the game thread): make the window match.
    if (window != nullptr) {
        int w = 0, h = 0;
        SDL_GetWindowSize(window, &w, &h);
        if (w > 0 && h > 0) superman64_set_window_aspect((float)w / (float)h);
        bool want = ultramodern::renderer::get_graphics_config().wm_option == ultramodern::renderer::WindowMode::Fullscreen;
        bool is = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
        if (want != is) SDL_SetWindowFullscreen(window, want ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    }

    // Bring-up diagnostics: once a second, report how many display lists and audio tasks ran.
    static uint32_t last_report = 0;
    if (SDL_GetTicks() - last_report >= 1000) {
        last_report = SDL_GetTicks();
        std::printf("[diag] t=%us display lists=%" PRIu64 " audio tasks=%" PRIu64 "\n", last_report / 1000,
                    superman64_dl_count.load(), audio_task_count.load());
        std::fflush(stdout);
    }
}

// ---------------------------------------------------------------------------------------------
// Audio (adapted from Zelda64Recomp)
// ---------------------------------------------------------------------------------------------
static SDL_AudioCVT audio_convert;
static SDL_AudioDeviceID audio_device = 0;
static uint32_t sample_rate = 48000;
static uint32_t output_sample_rate = 48000;
constexpr uint32_t input_channels = 2;
static uint32_t output_channels = 2;
constexpr uint32_t duplicated_input_frames = 4;
static uint32_t discarded_output_frames;
constexpr uint32_t bytes_per_frame = input_channels * sizeof(float);

static void queue_samples(int16_t* audio_data, size_t sample_count) {
    static std::vector<float> swap_buffer;
    static std::array<float, duplicated_input_frames * input_channels> duplicated_sample_buffer;

    size_t resampled_sample_count = sample_count + duplicated_input_frames * input_channels;
    size_t max_sample_count = std::max(resampled_sample_count, resampled_sample_count * audio_convert.len_mult);
    if (max_sample_count > swap_buffer.size()) {
        swap_buffer.resize(max_sample_count);
    }
    for (size_t i = 0; i < duplicated_input_frames * input_channels; i++) {
        swap_buffer[i] = duplicated_sample_buffer[i];
    }
    // Swap channels to undo the address xor from endianness handling.
    for (size_t i = 0; i < sample_count; i += input_channels) {
        swap_buffer[i + 0 + duplicated_input_frames * input_channels] = audio_data[i + 1] * (0.5f / 32768.0f);
        swap_buffer[i + 1 + duplicated_input_frames * input_channels] = audio_data[i + 0] * (0.5f / 32768.0f);
    }
    if (sample_count <= duplicated_input_frames * input_channels) {
        return;
    }
    for (size_t i = 0; i < duplicated_input_frames * input_channels; i++) {
        duplicated_sample_buffer[i] = swap_buffer[i + sample_count];
    }

    audio_convert.buf = reinterpret_cast<Uint8*>(swap_buffer.data());
    audio_convert.len = (sample_count + duplicated_input_frames * input_channels) * sizeof(swap_buffer[0]);
    if (SDL_ConvertAudio(&audio_convert) < 0) {
        std::fprintf(stderr, "SDL audio conversion failed: %s\n", SDL_GetError());
        return;
    }

    uint64_t cur_queued_microseconds = uint64_t(SDL_GetQueuedAudioSize(audio_device)) / bytes_per_frame * 1000000 / sample_rate;
    uint32_t num_bytes_to_queue = audio_convert.len_cvt - output_channels * discarded_output_frames * sizeof(swap_buffer[0]);
    float* samples_to_queue = swap_buffer.data() + output_channels * discarded_output_frames / 2;

    // Drop samples if too much latency has built up.
    uint32_t skip_factor = cur_queued_microseconds / 100000;
    if (skip_factor != 0) {
        uint32_t skip_ratio = 1 << skip_factor;
        num_bytes_to_queue /= skip_ratio;
        for (size_t i = 0; i < num_bytes_to_queue / (output_channels * sizeof(swap_buffer[0])); i++) {
            samples_to_queue[2 * i + 0] = samples_to_queue[2 * skip_ratio * i + 0];
            samples_to_queue[2 * i + 1] = samples_to_queue[2 * skip_ratio * i + 1];
        }
    }
    SDL_QueueAudio(audio_device, samples_to_queue, num_bytes_to_queue);
}

static size_t get_frames_remaining() {
    constexpr float buffer_offset_frames = 1.0f;
    uint64_t buffered_byte_count = SDL_GetQueuedAudioSize(audio_device);
    buffered_byte_count = buffered_byte_count * 2 * sample_rate / output_sample_rate / output_channels;
    uint32_t frames_per_vi = sample_rate / 60;
    if (buffered_byte_count > (buffer_offset_frames * bytes_per_frame * frames_per_vi)) {
        buffered_byte_count -= (buffer_offset_frames * bytes_per_frame * frames_per_vi);
    } else {
        buffered_byte_count = 0;
    }
    return static_cast<uint32_t>(buffered_byte_count / bytes_per_frame);
}

static void update_audio_converter() {
    if (SDL_BuildAudioCVT(&audio_convert, AUDIO_F32, input_channels, sample_rate, AUDIO_F32, output_channels, output_sample_rate) < 0) {
        throw std::runtime_error(std::string("SDL_BuildAudioCVT failed: ") + SDL_GetError());
    }
    discarded_output_frames = duplicated_input_frames * output_sample_rate / sample_rate;
}

static void set_frequency(uint32_t freq) {
    sample_rate = freq;
    update_audio_converter();
}

static void reset_audio(uint32_t output_freq) {
    SDL_AudioSpec spec_desired{};
    spec_desired.freq = static_cast<int>(output_freq);
    spec_desired.format = AUDIO_F32;
    spec_desired.channels = static_cast<Uint8>(output_channels);
    spec_desired.samples = 0x100;
    audio_device = SDL_OpenAudioDevice(nullptr, false, &spec_desired, nullptr, 0);
    if (audio_device == 0) {
        std::fprintf(stderr, "SDL error opening audio device: %s\n", SDL_GetError());
        return;
    }
    SDL_PauseAudioDevice(audio_device, 0);
    output_sample_rate = output_freq;
    update_audio_converter();
}

// ---------------------------------------------------------------------------------------------
// RSP
// ---------------------------------------------------------------------------------------------
extern RspUcodeFunc aspMain;

static RspUcodeFunc* get_rsp_microcode(const OSTask* task) {
    switch (task->t.type) {
        case M_AUDTASK:
            audio_task_count++;
            return aspMain;
        default:
            std::fprintf(stderr, "Unknown RSP task type: %" PRIu32 "\n", task->t.type);
            return nullptr;
    }
}

// ---------------------------------------------------------------------------------------------
// Game registration
// ---------------------------------------------------------------------------------------------
extern "C" void recomp_entrypoint(uint8_t* rdram, recomp_context* ctx);
gpr get_entrypoint_address();

// The EU build's main thread (func_80004918) switches on osTvType and only proceeds for PAL (0);
// NTSC (1) and MPAL (2) fall into an infinite loop. librecomp's init writes NTSC, so override it.
// Note: the game then sets up its scheduler for 50 Hz, while ultramodern's VI clock runs at 60 Hz.
static uint8_t* game_rdram = nullptr; // for achievements and the debug RDRAM dump
static constexpr uint32_t kRdramSize = 8 * 1024 * 1024;
static std::atomic<bool> cheats_reported{false};

static uint32_t read_rdram_for_achievements(uint32_t address, uint8_t* buffer, uint32_t num_bytes, void*) {
    address &= 0x1FFFFFFFu;
    if (!game_rdram || address >= kRdramSize) return 0;
    if (address + num_bytes > kRdramSize) num_bytes = kRdramSize - address;
    for (uint32_t i = 0; i < num_bytes; i++) buffer[i] = game_rdram[(address + i) ^ 3];
    return num_bytes;
}

static void on_game_init(uint8_t* rdram, recomp_context* ctx) {
    (void)ctx;
    game_rdram = rdram;
    constexpr gpr osTvType = (gpr)(int32_t)0x80000300;
    MEM_W(0, osTvType) = 0; // OS_TV_PAL
    rl_ach_set_info("superman64unfortunately", version_string.c_str());
    rl_ach_init("n64", read_rdram_for_achievements, nullptr);
}

static void on_vi_frame() {
    if (game_rdram && !cheats_reported.load(std::memory_order_relaxed)) {
        uint8_t* rdram = game_rdram;
        if (MEM_W(0, (gpr)(int32_t)0x80179C58) != 0) {
            cheats_reported.store(true, std::memory_order_relaxed);
            rl_ach_casual("cheats");
        }
    }
    rl_ach_frame();
}

uint8_t* game_rdram_ptr() { return game_rdram; }

static std::string get_game_thread_name(const OSThread* t) {
    return "[Game] " + std::to_string(t->id);
}

static std::filesystem::path path_from_utf8(const char* s) {
    std::string u8(s);
    return std::filesystem::path(std::u8string(u8.begin(), u8.end()));
}

static std::filesystem::path get_app_folder_path(const std::filesystem::path& cli_data) {
    if (!cli_data.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(cli_data, ec);
        return cli_data;
    }
    if (const char* env = std::getenv("RECOMPLAUNCHER_DATA"); env && *env) {
        std::filesystem::path p = path_from_utf8(env);
        std::error_code ec;
        std::filesystem::create_directories(p, ec);
        return p;
    }
    char* pref = SDL_GetPrefPath("", "Superman64Recompiled");
    std::filesystem::path path = pref ? std::filesystem::path(pref) : std::filesystem::current_path();
    SDL_free(pref);
    return path;
}

int main(int argc, char** argv) {
    SDL_SetMainReady();
    recomp::Version project_version{};
    if (!recomp::Version::from_string(version_string, project_version)) {
        std::fprintf(stderr, "Invalid version string: %s\n", version_string.c_str());
        return EXIT_FAILURE;
    }

    bool headless_prepare = false;
    std::filesystem::path cli_data;
    std::filesystem::path rom_arg;
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--prepare" || arg == "--recomplauncher") {
            headless_prepare = true;
        } else if (arg == "--data" && i + 1 < argc) {
            cli_data = path_from_utf8(argv[++i]);
        } else if (arg.rfind("--data=", 0) == 0) {
            cli_data = path_from_utf8(arg.c_str() + 7);
        } else if (arg == "--rom" && i + 1 < argc) {
            rom_arg = path_from_utf8(argv[++i]);
        } else if (arg.rfind("--rom=", 0) == 0) {
            rom_arg = path_from_utf8(arg.c_str() + 6);
        } else if (!arg.empty() && arg[0] != '-' && rom_arg.empty()) {
            rom_arg = path_from_utf8(argv[i]);
        }
    }

    std::filesystem::path app_folder = get_app_folder_path(cli_data);

    recomp::GameEntry entry{};
    entry.rom_hash = 0x3E8B510170497993ULL; // XXH3-64 of Superman (Europe) (En,Fr,De,Es,It,Nl).z64
    entry.internal_name = "SUPERMAN";
    entry.game_id = game_id;
    entry.save_type = recomp::SaveType::None; // Controller Pak saves; no EEPROM routines in the ROM
    entry.is_enabled = true;
    entry.has_compressed_code = false;
    entry.entrypoint_address = get_entrypoint_address();
    entry.entrypoint = recomp_entrypoint;
    entry.on_init_callback = on_game_init;
    recomp::register_config_path(app_folder);
    recomp::register_game(entry);

    if (headless_prepare) {
        return superman64::launcher::prepare_headless(app_folder, rom_arg) ? EXIT_SUCCESS : EXIT_FAILURE;
    }

#ifdef _WIN32
    timeBeginPeriod(1);
    SDL_setenv("SDL_AUDIODRIVER", "wasapi", true);
#endif

    SDL_InitSubSystem(SDL_INIT_AUDIO);
    reset_audio(48000);

    std::printf("App data folder: %s\n", app_folder.string().c_str());
    superman64::pak::init(app_folder / "saves" / "superman64.eu.mpk");
    input::load_input_script();
    superman64::graphics::load(app_folder / "graphics.json");

    std::u8string id = game_id;
    if (!superman64::launcher::prepare(app_folder, rom_arg)) {
        return EXIT_FAILURE;
    }
    superman64::register_overlays();

    recomp::rsp::callbacks_t rsp_callbacks{ .get_rsp_microcode = get_rsp_microcode };
    ultramodern::renderer::callbacks_t renderer_callbacks{ .create_render_context = superman64::renderer::create_render_context };
    ultramodern::gfx_callbacks_t gfx_callbacks{ .create_gfx = create_gfx, .create_window = create_window, .update_gfx = update_gfx };
    ultramodern::audio_callbacks_t audio_callbacks{
        .queue_samples = queue_samples,
        .get_frames_remaining = get_frames_remaining,
        .set_frequency = set_frequency,
    };
    ultramodern::input::callbacks_t input_callbacks{
        .poll_input = input::poll_input,
        .get_input = input::get_input,
        .set_rumble = input::set_rumble,
        .get_connected_device_info = input::get_connected_device_info,
    };
    ultramodern::events::callbacks_t events_callbacks{
        .vi_callback = on_vi_frame,
    };
    ultramodern::error_handling::callbacks_t error_handling_callbacks{ .message_box = message_box };
    ultramodern::threads::callbacks_t threads_callbacks{ .get_game_thread_name = get_game_thread_name };

    pending_game_id = id;
    // The EU ROM is PAL: its scheduler and audio manager are built around 50 VIs per second.
    ultramodern::set_vi_rate(50);

    recomp::start(project_version, {}, rsp_callbacks, renderer_callbacks, audio_callbacks, input_callbacks,
                  gfx_callbacks, events_callbacks, error_handling_callbacks, threads_callbacks);

    rl_ach_shutdown();

#ifdef _WIN32
    timeEndPeriod(1);
#endif
    return EXIT_SUCCESS;
}
