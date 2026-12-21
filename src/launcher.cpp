// First-run setup: the program ships without any game code. It asks for the player's ROM, checks it, and builds
// the game library from it on their machine (like FASTFusion-Recomp):
//   1. N64Recomp turns the ROM's code into C (config/superman64.eu.toml, symbols/), RSPRecomp its audio microcode
//   2. zig (shipped in builder/zig) compiles that and gamelib/ into superman64_game.so / .dll
//   3. src/gamelib_host.cpp loads it.
// The result goes in <app data>/gamecode with a stamp naming the program version, the builder files and the ROM,
// so it's rebuilt only when one of those changes.
//
// builder/ sits next to the program (SUPERMAN64_BUILDER_DIR overrides): N64Recomp, RSPRecomp, zig/, config/,
// symbols/, rsp/, gamelib/ and include/ (the runtime headers the generated code needs).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#define SDL_MAIN_HANDLED
#ifdef _WIN32
#include "SDL.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include "SDL2/SDL.h"
#include "SDL2/SDL_syswm.h"
#undef None
#undef Status
#undef LockMask
#undef ControlMask
#undef Success
#undef Always
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#include "nfd.h"

#include "librecomp/game.hpp"
#include "gamelib_abi.h"
#include "gamelib_host.h"
#include "launcher_art.h"
#include "superman_icon.h"

namespace fs = std::filesystem;

namespace {

const std::u8string kGameId = u8"superman64.n64.eu";
constexpr const char* kProgramVersion = "1.1.2";
#ifdef _WIN32
constexpr const char* kLibName = "superman64_game.dll";
constexpr const char* kExe = ".exe";
constexpr const char* kTarget = "x86_64-windows-gnu";
#else
constexpr const char* kLibName = "superman64_game.so";
constexpr const char* kExe = "";
constexpr const char* kTarget = "x86_64-linux-gnu";
#endif

// ---------------------------------------------------------------------------------------------
// Files and processes
// ---------------------------------------------------------------------------------------------
std::string read_text(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool write_text(const fs::path& p, const std::string& s) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << s;
    return (bool)f;
}

std::string path_str(const fs::path& p) {
    std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

// FNV-1a over the builder's own files (not the tools), so a changed config, symbol file or glue rebuilds.
uint64_t hash_builder(const fs::path& builder) {
    uint64_t h = 1469598103934665603ULL;
    auto mix = [&](const std::string& s) {
        for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
    };
    mix(kProgramVersion);
    mix(std::to_string(SUPERMAN64_GAMELIB_ABI));
    for (const char* dir : {"config", "symbols", "rsp", "gamelib", "include"}) {
        std::vector<fs::path> files;
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(builder / dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
            if (it->is_regular_file()) files.push_back(it->path());
        std::sort(files.begin(), files.end());
        for (const fs::path& f : files) {
            mix(path_str(fs::relative(f, builder)));
            mix(read_text(f));
        }
    }
    return h;
}

// Runs a program, its output appended to log. Returns its exit code (-1 if it couldn't start).
int run(const std::vector<std::string>& args, const fs::path& log) {
#ifdef _WIN32
    std::wstring cmd;
    for (const std::string& a8 : args) {
        std::wstring a = fs::path(std::u8string(a8.begin(), a8.end())).wstring();
        if (!cmd.empty()) cmd += L' ';
        cmd += L'"';
        size_t slashes = 0;
        for (wchar_t c : a) {
            if (c == L'\\') { slashes++; continue; }
            if (c == L'"') cmd.append(slashes * 2 + 1, L'\\');
            else cmd.append(slashes, L'\\');
            slashes = 0;
            cmd += c;
        }
        cmd.append(slashes * 2, L'\\');
        cmd += L'"';
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE out = CreateFileW(log.wstring().c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                             OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = out;
    si.hStdError = out;
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    if (!ok) return -1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)code;
#else
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, 1, log.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
    posix_spawn_file_actions_adddup2(&actions, 1, 2);
    std::vector<char*> argv;
    for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    int err = posix_spawn(&pid, argv[0], &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (err != 0) return -1;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {}
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

void set_env(const char* name, const fs::path& value) {
#ifdef _WIN32
    SetEnvironmentVariableW(fs::path(name).wstring().c_str(), value.wstring().c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

// Points a copied config's input / output paths at the real files (the shipped ones are relative to the repo).
std::string retarget(std::string toml, const std::vector<std::pair<std::string, fs::path>>& keys) {
    std::istringstream in(toml);
    std::ostringstream out;
    std::string line;
    while (std::getline(in, line)) {
        for (const auto& [key, value] : keys) {
            if (line.rfind(key + " =", 0) == 0 || line.rfind(key + "=", 0) == 0) {
                std::u8string g = value.generic_u8string();
                line = key + " = \"" + std::string(g.begin(), g.end()) + "\"";
            }
        }
        out << line << '\n';
    }
    return out.str();
}

// ---------------------------------------------------------------------------------------------
// The build
// ---------------------------------------------------------------------------------------------
enum class Stage { Translating, Compiling, Done, Failed };

struct Build {
    std::atomic<Stage> stage{Stage::Translating};
    std::atomic<float> progress{0.0f};
    std::mutex mutex;
    std::string error;

    void fail(const std::string& why) {
        std::lock_guard lock(mutex);
        error = why;
        stage = Stage::Failed;
    }
};

void build_game(Build& b, fs::path builder, fs::path work, fs::path rom, fs::path log, std::string stamp) {
    std::error_code ec;
    fs::remove(work / kLibName, ec);
    fs::remove(work / "superman64_game.stamp", ec);
    fs::remove_all(work / "generated", ec);
    fs::remove_all(work / "obj", ec);
    fs::create_directories(work / "generated" / "RecompiledFuncs", ec);
    fs::create_directories(work / "generated" / "rsp", ec);
    fs::create_directories(work / "obj", ec);

    // 1. ROM -> C.
    fs::path config = work / "superman64.eu.toml";
    fs::path rsp_config = work / "aspMain.eu.toml";
    write_text(config, retarget(read_text(builder / "config" / "superman64.eu.toml"), {
        {"rom_file_path", rom},
        {"symbols_file_path", builder / "symbols" / "superman64.eu.syms.toml"},
        {"output_func_path", work / "generated" / "RecompiledFuncs"},
    }));
    write_text(rsp_config, retarget(read_text(builder / "rsp" / "aspMain.eu.toml"), {
        {"rom_file_path", rom},
        {"output_file_path", work / "generated" / "rsp" / "aspMain.cpp"},
    }));
    if (run({path_str(builder / (std::string("N64Recomp") + kExe)), path_str(config)}, log) != 0)
        return b.fail("Translating the game code failed (N64Recomp).");
    b.progress = 0.5f;
    if (run({path_str(builder / (std::string("RSPRecomp") + kExe)), path_str(rsp_config)}, log) != 0)
        return b.fail("Translating the audio code failed (RSPRecomp).");
    b.progress = 1.0f;

    // 2. C -> game library.
    b.stage = Stage::Compiling;
    b.progress = 0.0f;
    fs::path zig = builder / "zig" / (std::string("zig") + kExe);
    if (!fs::exists(zig)) return b.fail("The compiler is missing from builder/zig.");
    set_env("ZIG_GLOBAL_CACHE_DIR", work / "zig-cache");
    set_env("ZIG_LOCAL_CACHE_DIR", work / "zig-cache");

    struct Job { fs::path src; bool cpp; };
    std::vector<Job> jobs;
    for (auto& e : fs::directory_iterator(work / "generated" / "RecompiledFuncs", ec))
        if (e.path().extension() == ".c") jobs.push_back({e.path(), false});
    std::sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& c) { return fs::file_size(a.src) > fs::file_size(c.src); });
    jobs.push_back({work / "generated" / "rsp" / "aspMain.cpp", true});
    jobs.push_back({builder / "gamelib" / "gamelib.cpp", true});
    jobs.push_back({builder / "gamelib" / "gamelib_thunks.c", false});
    if (jobs.size() < 4) return b.fail("Translating the game code produced no code.");

    std::vector<std::string> common = {"-target", kTarget, "-O2", "-g0", "-msse4.1", "-fno-strict-aliasing",
                                       "-fvisibility=hidden", "-w", "-Wno-implicit-function-declaration",
                                       "-I" + path_str(builder / "gamelib"), "-I" + path_str(builder / "include"),
                                       "-I" + path_str(work / "generated"),
                                       "-I" + path_str(work / "generated" / "RecompiledFuncs")};
#ifndef _WIN32
    common.push_back("-fPIC");
#endif
    std::vector<fs::path> objects(jobs.size());
    std::atomic<size_t> next{0}, done{0};
    std::atomic<bool> failed{false};
    // The link (which also builds zig's C/C++ runtime the first time) counts as the last part of the bar.
    const float link_share = 0.25f;
    auto worker = [&](int id) {
        fs::path wlog = work / ("compile_" + std::to_string(id) + ".log");
        for (size_t i; !failed && (i = next++) < jobs.size();) {
            const Job& j = jobs[i];
            objects[i] = work / "obj" / (path_str(j.src.stem()) + std::to_string(i) + ".o");
            std::vector<std::string> args = {path_str(zig), j.cpp ? "c++" : "cc"};
            args.insert(args.end(), common.begin(), common.end());
            if (j.cpp) args.push_back("-std=c++20");
            args.insert(args.end(), {"-c", path_str(j.src), "-o", path_str(objects[i])});
            if (run(args, wlog) != 0) { failed = true; break; }
            b.progress = (1.0f - link_share) * (float)++done / (float)jobs.size();
        }
    };
    unsigned n = std::clamp(std::thread::hardware_concurrency(), 1u, 16u);
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < n; i++) threads.emplace_back(worker, (int)i);
    for (auto& t : threads) t.join();
    for (unsigned i = 0; i < n; i++) {
        fs::path wlog = work / ("compile_" + std::to_string(i) + ".log");
        std::string text = read_text(wlog);
        if (!text.empty()) { std::ofstream(log, std::ios::app) << text; }
        fs::remove(wlog, ec);
    }
    if (failed) return b.fail("Compiling the game code failed.");

    std::vector<std::string> link = {path_str(zig), "c++", "-target", kTarget, "-shared", "-o", path_str(work / kLibName)};
#ifndef _WIN32
    link.push_back("-Wl,-z,defs");
#endif
    for (const fs::path& o : objects) link.push_back(path_str(o));
    std::atomic<bool> linking{true};
    std::thread creep([&] {
        // The link has no progress of its own: creep along so the bar doesn't look stuck.
        while (linking) {
            float p = b.progress;
            b.progress = p + (0.995f - p) * 0.01f;
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    });
    int link_result = run(link, log);
    linking = false;
    creep.join();
    if (link_result != 0) return b.fail("Linking the game code failed.");

    fs::remove_all(work / "obj", ec);
    fs::remove_all(work / "generated", ec);
    write_text(work / "superman64_game.stamp", stamp);
    b.progress = 1.0f;
    b.stage = Stage::Done;
}

// ---------------------------------------------------------------------------------------------
// The window
// ---------------------------------------------------------------------------------------------
struct SetupWindow {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* logo = nullptr;

    bool open() {
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) return false;
        window = SDL_CreateWindow("Superman 64: Recompiled", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 640, 360,
                                  SDL_WINDOW_ALLOW_HIGHDPI);
        if (window == nullptr) return false;
        SDL_Surface* icon = SDL_CreateRGBSurfaceWithFormatFrom((void*)kSupermanIconRGBA, kSupermanIconSize, kSupermanIconSize,
                                                               32, kSupermanIconSize * 4, SDL_PIXELFORMAT_RGBA32);
        if (icon) { SDL_SetWindowIcon(window, icon); SDL_FreeSurface(icon); }
#ifndef _WIN32
        SDL_SysWMinfo wm;
        SDL_VERSION(&wm.version);
        if (SDL_GetWindowWMInfo(window, &wm) && wm.subsystem == SDL_SYSWM_X11) {
            std::printf("Setup X11 window: 0x%lx\n", (unsigned long)wm.info.x11.window); // for tools/shot.sh
            std::fflush(stdout);
        }
#endif
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
        if (renderer == nullptr) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
        if (renderer == nullptr) return false;
        SDL_RenderSetLogicalSize(renderer, 640, 360);
        logo = rgba_texture(launcher_art::kLogo);
        return true;
    }

    SDL_Texture* rgba_texture(const launcher_art::Image& img) {
        SDL_Texture* t = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, img.w, img.h);
        if (!t) return nullptr;
        SDL_UpdateTexture(t, nullptr, img.px, img.w * 4);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        return t;
    }

    // Text lines are alpha masks: expand to white RGBA once per line.
    SDL_Texture* text_texture(const launcher_art::Image& img) {
        std::vector<uint8_t> px((size_t)img.w * img.h * 4);
        for (int i = 0; i < img.w * img.h; i++) {
            px[i * 4 + 0] = px[i * 4 + 1] = px[i * 4 + 2] = 255;
            px[i * 4 + 3] = img.px[i];
        }
        launcher_art::Image rgba{img.w, img.h, px.data()};
        return rgba_texture(rgba);
    }

    // SUPERMAN64_SETUP_SNAPSHOT=<prefix>: save what the window shows as <prefix>_<n>.bmp about once a second
    // (window captures aren't reliable on every desktop; used by tests).
    void present() {
        static const char* snap = std::getenv("SUPERMAN64_SETUP_SNAPSHOT");
        static uint32_t last = 0;
        static int n = 0;
        if (snap && SDL_GetTicks() - last >= 1000) {
            last = SDL_GetTicks();
            int w = 0, h = 0;
            SDL_GetRendererOutputSize(renderer, &w, &h);
            SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
            if (s && SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch) == 0)
                SDL_SaveBMP(s, (std::string(snap) + "_" + std::to_string(n++) + ".bmp").c_str());
            if (s) SDL_FreeSurface(s);
        }
        SDL_RenderPresent(renderer);
    }

    static constexpr SDL_Rect kButton{220, 292, 200, 40};

    // The ROM prompt: what it wants, a Browse button, and the drop hint.
    void draw_prompt(bool hover) {
        draw(&launcher_art::k_choose, &launcher_art::k_choose_hint, -1.0f, false);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, hover ? 245 : 210, hover ? 60 : 30, hover ? 60 : 30, 255);
        SDL_RenderFillRect(renderer, &kButton);
        SDL_Rect top{kButton.x, kButton.y, kButton.w, 3};
        SDL_SetRenderDrawColor(renderer, 255, 210, 60, 255);
        SDL_RenderFillRect(renderer, &top);
        blit_text(launcher_art::k_browse, kButton.y + (kButton.h - launcher_art::k_browse.h) / 2 + 1);
        blit_text(launcher_art::k_drop, kButton.y + kButton.h + 6);
        present();
    }

    void blit_text(const launcher_art::Image& line, int y) {
        SDL_Texture* t = text_texture(line);
        if (!t) return;
        SDL_Rect r{(640 - line.w) / 2, y, line.w, line.h};
        SDL_RenderCopy(renderer, t, nullptr, &r);
        SDL_DestroyTexture(t);
    }

    void draw(const launcher_art::Image* line1, const launcher_art::Image* line2, float progress, bool show = true) {
        SDL_SetRenderDrawColor(renderer, 12, 28, 70, 255);
        SDL_RenderClear(renderer);
        if (logo) {
            int w = launcher_art::kLogo.w, h = launcher_art::kLogo.h;
            SDL_Rect r{(640 - w) / 2, show ? 34 : 22, w, h};
            SDL_RenderCopy(renderer, logo, nullptr, &r);
        }
        int y = show ? 230 : 214;
        for (const launcher_art::Image* line : {line1, line2}) {
            if (!line) continue;
            blit_text(*line, y);
            y += line->h + 8;
        }
        if (progress >= 0.0f) {
            SDL_Rect frame{80, 314, 480, 14};
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 60);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_RenderFillRect(renderer, &frame);
            SDL_Rect bar{82, 316, (int)(476 * std::clamp(progress, 0.0f, 1.0f)), 10};
            SDL_SetRenderDrawColor(renderer, 230, 40, 40, 255);
            SDL_RenderFillRect(renderer, &bar);
            SDL_Rect shine{82, 316, bar.w, 3};
            SDL_SetRenderDrawColor(renderer, 255, 210, 60, 255);
            SDL_RenderFillRect(renderer, &shine);
        }
        if (show) present();
    }

    // Returns false if the window was closed.
    bool pump() {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) return false;
        }
        return true;
    }

    void close() {
        if (logo) SDL_DestroyTexture(logo);
        if (renderer) SDL_DestroyRenderer(renderer);
        if (window) SDL_DestroyWindow(window);
        logo = nullptr; renderer = nullptr; window = nullptr;
        SDL_PumpEvents();
    }
};

void error_box(SDL_Window* parent, const std::string& msg) {
    std::fprintf(stderr, "%s\n", msg.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Superman 64: Recompiled", msg.c_str(), parent);
}

const char* rom_error_string(recomp::RomValidationError err) {
    switch (err) {
        case recomp::RomValidationError::FailedToOpen: return "The file couldn't be opened.";
        case recomp::RomValidationError::NotARom: return "That file isn't an N64 ROM.";
        case recomp::RomValidationError::IncorrectRom: return "That's a different game. This needs Superman (Europe) (En,Fr,De,Es,It,Nl).";
        case recomp::RomValidationError::IncorrectVersion: return "That's a different version of Superman 64. This needs the European release (En,Fr,De,Es,It,Nl).";
        default: return "That ROM can't be used.";
    }
}

fs::path find_builder() {
    if (const char* env = std::getenv("SUPERMAN64_BUILDER_DIR")) return fs::path(env);
    char* base = SDL_GetBasePath();
    fs::path dir = base ? fs::path(base) : fs::current_path();
    SDL_free(base);
    return dir / "builder";
}

} // namespace

bool superman64::launcher::prepare(const fs::path& app_folder, const fs::path& rom_arg) {
    std::u8string id = kGameId;
    fs::path work = app_folder / "gamecode";
    fs::path rom = app_folder / (kGameId + u8".z64");
    fs::path log = app_folder / "setup.log";
    fs::path builder = find_builder();

    SetupWindow win;
    bool have_window = false;
    auto ensure_window = [&] {
        if (!have_window) have_window = win.open();
        return have_window;
    };

    // The ROM: from the command line, already stored, or picked now.
    if (!rom_arg.empty()) {
        recomp::RomValidationError err = recomp::select_rom(rom_arg, id);
        if (err != recomp::RomValidationError::Good) {
            error_box(nullptr, rom_error_string(err));
            return false;
        }
    }
    recomp::check_all_stored_roms();
    while (!recomp::is_rom_valid(id)) {
        if (!ensure_window()) { error_box(nullptr, "Couldn't open the setup window."); return false; }
        // Wait for Browse (click, Enter or Space) or a dropped file.
        bool browse = false;
        fs::path chosen;
        while (!browse && chosen.empty()) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                switch (e.type) {
                    case SDL_QUIT:
                        win.close();
                        return false;
                    case SDL_MOUSEBUTTONUP: {
                        SDL_Point p{e.button.x, e.button.y};
                        if (e.button.button == SDL_BUTTON_LEFT && SDL_PointInRect(&p, &SetupWindow::kButton)) browse = true;
                        break;
                    }
                    case SDL_KEYDOWN:
                        if (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_SPACE || e.key.keysym.sym == SDLK_KP_ENTER) browse = true;
                        if (e.key.keysym.sym == SDLK_ESCAPE) { win.close(); return false; }
                        break;
                    case SDL_CONTROLLERBUTTONUP:
                        if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A || e.cbutton.button == SDL_CONTROLLER_BUTTON_START) browse = true;
                        break;
                    case SDL_DROPFILE:
                        if (e.drop.file) {
                            std::string p8(e.drop.file);
                            chosen = fs::path(std::u8string(p8.begin(), p8.end()));
                            SDL_free(e.drop.file);
                        }
                        break;
                }
            }
            int mx = 0, my = 0;
            SDL_GetMouseState(&mx, &my);
            float lx = 0, ly = 0;
            SDL_RenderWindowToLogical(win.renderer, mx, my, &lx, &ly);
            SDL_Point m{(int)lx, (int)ly};
            win.draw_prompt(SDL_PointInRect(&m, &SetupWindow::kButton));
            if (const char* auto_rom = std::getenv("SUPERMAN64_SETUP_TEST_DROP")) {
                // Tests: after a couple of seconds on the prompt, act as if this file was dropped.
                static uint32_t shown = SDL_GetTicks();
                if (SDL_GetTicks() - shown > 2500) chosen = fs::path(auto_rom);
            }
            SDL_Delay(16);
        }
        if (browse) {
            NFD_Init();
            nfdu8char_t* picked = nullptr;
            nfdu8filteritem_t filters[] = {{"N64 ROM", "z64,n64,v64"}};
            nfdresult_t res = NFD_OpenDialogU8(&picked, filters, 1, nullptr);
            if (res == NFD_OKAY && picked) {
                std::string p8(picked);
                chosen = fs::path(std::u8string(p8.begin(), p8.end()));
                NFD_FreePathU8(picked);
            } else if (res == NFD_ERROR) {
                error_box(win.window, std::string("The file picker couldn't open: ") + NFD_GetError() +
                                          "\n\nYou can drop the ROM file on the window instead.");
            }
            NFD_Quit();
            if (chosen.empty()) continue; // cancelled: back to the prompt
        }
        win.draw(&launcher_art::k_checking, nullptr, -1.0f);
        win.pump();
        recomp::RomValidationError err = recomp::select_rom(chosen, id);
        if (err != recomp::RomValidationError::Good) error_box(win.window, rom_error_string(err));
        recomp::check_all_stored_roms();
    }

    // The game library: reuse it if it was built by this program from these builder files and this ROM.
    std::error_code ec;
    if (!fs::exists(builder / "config" / "superman64.eu.toml")) {
        if (fs::exists(work / kLibName) && fs::exists(work / "superman64_game.stamp")) {
            // A copy without its builder (shouldn't happen in a release): use what's there.
            std::string error;
            if (gamelib::load(work / kLibName, error)) { win.close(); return true; }
        }
        error_box(have_window ? win.window : nullptr, "The game code builder is missing (" + path_str(builder) + ").");
        return false;
    }
    std::string stamp = "superman64-gamelib " + std::to_string(hash_builder(builder)) + " rom " + std::to_string(0x3E8B510170497993ULL) + "\n";
    for (int attempt = 0; attempt < 2; attempt++) {
        if (fs::exists(work / kLibName) && read_text(work / "superman64_game.stamp") == stamp) {
            std::string error;
            if (gamelib::load(work / kLibName, error)) { win.close(); return true; }
            std::fprintf(stderr, "Rebuilding the game code: %s\n", error.c_str());
        }
        if (attempt == 1) break;

        if (!ensure_window()) { error_box(nullptr, "Couldn't open the setup window."); return false; }
        fs::create_directories(work, ec);
        fs::remove(log, ec);
        Build b;
        std::thread t(build_game, std::ref(b), builder, work, rom, log, stamp);
        auto start = std::chrono::steady_clock::now();
        while (b.stage != Stage::Done && b.stage != Stage::Failed) {
            if (!win.pump()) {
                // Closed mid-build: there's no clean way to stop the compiler, so leave with it.
                std::fprintf(stderr, "Setup cancelled.\n");
                std::_Exit(EXIT_FAILURE);
            }
            if (b.stage == Stage::Translating) win.draw(&launcher_art::k_translating, &launcher_art::k_once, 0.05f * b.progress);
            else win.draw(&launcher_art::k_compiling, &launcher_art::k_once, 0.05f + 0.95f * b.progress);
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
        t.join();
        auto secs = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count();
        std::printf("Game code build: %s in %llds (log: %s)\n", b.stage == Stage::Done ? "done" : "failed",
                    (long long)secs, path_str(log).c_str());
        if (b.stage == Stage::Failed) {
            win.draw(&launcher_art::k_failed, nullptr, -1.0f);
            std::string message = b.error + "\n\nThe details are in " + path_str(log) + ".";
#ifdef _WIN32
            // zig (the compiler) needs a kind of file locking that Wine doesn't have yet, so this step can't run
            // under Wine or Proton; there is a native Linux version for that.
            if (GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version"))
                message += "\n\nThis looks like Wine or Proton, where the game code compiler can't run yet. "
                           "Use the Linux version (the AppImage) instead.";
#endif
            error_box(win.window, message);
            win.close();
            return false;
        }
        win.draw(&launcher_art::k_starting, nullptr, 1.0f);
        win.pump();
    }
    error_box(have_window ? win.window : nullptr, "The game code was built but couldn't be loaded. The details are in " + path_str(log) + ".");
    win.close();
    return false;
}

bool superman64::launcher::prepare_headless(const fs::path& app_folder, const fs::path& rom_arg) {
    auto emit_progress = [](float pct, const char* text) {
        std::printf("progress %.3f %s\n", std::clamp(pct, 0.0f, 1.0f), text);
        std::fflush(stdout);
    };

    std::error_code ec;
    fs::create_directories(app_folder, ec);

    std::u8string id = kGameId;
    fs::path work = app_folder / "gamecode";
    fs::path rom = app_folder / (kGameId + u8".z64");
    fs::path log = app_folder / "setup.log";
    fs::path builder = find_builder();

    if (!rom_arg.empty()) {
        emit_progress(0.02f, "Checking the ROM");
        recomp::RomValidationError err = recomp::select_rom(rom_arg, id);
        if (err != recomp::RomValidationError::Good) {
            const char* msg = rom_error_string(err);
            std::printf("wrong-input game %s\n", msg);
            std::fflush(stdout);
            std::fprintf(stderr, "%s\n", msg);
            return false;
        }
    }
    recomp::check_all_stored_roms();
    if (!recomp::is_rom_valid(id)) {
        const char* msg = "Missing or invalid Superman (Europe) (En,Fr,De,Es,It,Nl) ROM.";
        std::printf("wrong-input game %s\n", msg);
        std::fflush(stdout);
        std::fprintf(stderr, "%s\n", msg);
        return false;
    }

    if (!fs::exists(builder / "config" / "superman64.eu.toml")) {
        std::fprintf(stderr, "The game code builder is missing (%s).\n", path_str(builder).c_str());
        return false;
    }

    std::string stamp = "superman64-gamelib " + std::to_string(hash_builder(builder)) + " rom " + std::to_string(0x3E8B510170497993ULL) + "\n";
    if (fs::exists(work / kLibName) && read_text(work / "superman64_game.stamp") == stamp) {
        std::string error;
        if (gamelib::load(work / kLibName, error)) {
            gamelib::unload();
            emit_progress(1.0f, "Ready");
            return true;
        }
    }

    fs::create_directories(work, ec);
    fs::remove(log, ec);
    emit_progress(0.05f, "Translating the game code");
    Build b;
    std::thread t(build_game, std::ref(b), builder, work, rom, log, stamp);
    Stage last_stage = Stage::Translating;
    float last_pct = 0.05f;
    while (b.stage != Stage::Done && b.stage != Stage::Failed) {
        Stage s = b.stage.load();
        float pct = s == Stage::Translating ? (0.05f + 0.05f * b.progress.load()) : (0.10f + 0.88f * b.progress.load());
        if (s != last_stage || pct - last_pct >= 0.01f) {
            last_stage = s;
            last_pct = pct;
            emit_progress(pct, s == Stage::Translating ? "Translating the game code" : "Compiling the game code");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    t.join();
    if (b.stage == Stage::Failed) {
        std::fprintf(stderr, "%s (log: %s)\n", b.error.c_str(), path_str(log).c_str());
        return false;
    }

    std::string error;
    if (!gamelib::load(work / kLibName, error)) {
        std::fprintf(stderr, "The game code was built but couldn't be loaded: %s\n", error.c_str());
        return false;
    }
    gamelib::unload();
    emit_progress(1.0f, "Done");
    return true;
}
