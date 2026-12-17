// World culling and the world draw list, rebuilt so the view can reach across the whole map.
//
// The game finds what to draw with a 31x31 grid of 512-unit map cells around the camera (D_8013BA00):
//   func_8000B110  clears the grid and casts 16 rays across the view (+-62 degrees or more) out to the view
//                  distance, plus one straight ahead at 1.25x; every cell a ray crosses is marked. A ray that
//                  passes a tile with flag 4 or 8 marks the cells after it with 8 or 0x10, which the passes for
//                  the map's other floors look for.
//   func_8000B294  turns marked cells of one floor into draw entries (tile, distance^2, position), stopping at 300.
//   func_8000B9A4  sorts the entries by distance and draws them: two matrices and about 8 display-list commands each.
//
// That limits the view to 15 cells (7680 units), and past a few cells the 16 rays spread wider than a cell, so
// cells between them flicker in and out as the camera turns. These replacements keep the game's logic and output
// but size the grid to the view distance, cast a ray for every half cell of arc, drop the 300 cap, and write the
// draw list's commands and matrices to their own buffers in otherwise unused RDRAM (8-16 MB, which RT64 reads),
// joined to the frame's display list by a branch out and a branch back.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <tuple>
#include <vector>

#include "recomp.h"

extern "C" void guTranslate(uint8_t* rdram, recomp_context* ctx); // func_800D1AA8 (m, x, y, z)
extern "C" void guRotate(uint8_t* rdram, recomp_context* ctx);    // func_800CEBB4 (m, angle, x, y, z)

namespace {

constexpr gpr addr(uint32_t a) { return (gpr)(int32_t)a; }
constexpr float kPi = 3.14159265358979f;

// Level / map state (set up by func_8000BF20 from the level header).
const gpr kCellSize = addr(0x8013B920);     // s32, 512
const gpr kCellCentre = addr(0x8013B928);   // s32, offset of a cell's draw origin inside it
const gpr kMainPass = addr(0x8013B930);     // s32, 1 during the first (main floor) collect pass
const gpr kMapTiles = addr(0x8013B934);     // u16* tile id per cell, floors one after another
const gpr kTileDescs = addr(0x8013B938);    // 8 bytes per tile: display list, ?, rot index (5), mtx index (6), flags (7)
const gpr kFloor = addr(0x8013B93C);        // s32
const gpr kMapW = addr(0x8013B940);         // s32
const gpr kMapH = addr(0x8013B944);         // s32
const gpr kFloorOffset = addr(0x8013B948);  // s32, (floor - 1) * W * H
const gpr kCamX = addr(0x80140C98);         // float camera position
const gpr kCamY = addr(0x80140C9C);
const gpr kCamZ = addr(0x80140CA0);
const gpr kViewHalfAngle = addr(0x80140CB0);// float, degrees
const gpr kFovY = addr(0x800D8278);         // float, guPerspective's fovy
const gpr kGameAspect = addr(0x800D827C);   // float, guPerspective's aspect

// Draw list outputs other game code reads.
const gpr kEntryCount = addr(0x800D6794);   // s32
const gpr kDrawnCount = addr(0x8013D664);   // s32
const gpr kPassFlags = addr(0x8013D668);    // u16: flags 8/0x10 seen in the last collect pass
const gpr kTileDrawn = addr(0x8013D538);    // u8[300] per tile id
const gpr kDrawFrontToBack = addr(0x800D6670); // s8[] indexed by kLevelIndex
const gpr kLevelIndex = addr(0x8015EBAC);   // s8
const gpr kWorldScale = addr(0x800D6790);   // float
const gpr kRotAngles = addr(0x800D67A8);    // float[]
const gpr kExtraMatrices = addr(0x800D6780);// Mtx*[]
const gpr kDLHead = addr(0x800F2D34);       // Gfx* (the frame's display list, next free command)
constexpr uint32_t kViewMatrixPhys = 0x0013B990; // D_8013B990, as the game passes it

// The game's frame buffers: one struct of 0x245E0 bytes per frame from D_800F2D40, display list at +0x18268.
constexpr uint32_t kGameFrameBase = 0x800F2D40;
constexpr uint32_t kGameFrameStride = 0x245E0;

// Our buffers: one region per game frame buffer, so a region is never rewritten while RT64 may still read it.
constexpr uint32_t kRegionBase = 0x80820000;
constexpr uint32_t kRegionSize = 0x1C0000;
constexpr int kRegions = 4;
constexpr uint32_t kMatrixArea = 0x100000; // 2 x 64-byte matrices per entry
constexpr uint32_t kEntryDLBytes = 9 * 8;  // at most 9 commands per entry
constexpr size_t kMaxEntries = 8000;

float as_float(uint32_t bits) { float f; std::memcpy(&f, &bits, 4); return f; }
uint32_t as_bits(float f) { uint32_t b; std::memcpy(&b, &f, 4); return b; }
float mem_f(uint8_t* rdram, gpr a) { return as_float((uint32_t)MEM_W(0, a)); }

struct Entry {
    uint16_t tile;
    float dist2;
    float x, y, z;
};

struct Grid {
    int radius = 0;   // cells each way from the centre
    int size = 0;     // 2 * radius + 1
    int cx = 0, cz = 0; // map cell at the centre
    std::vector<uint8_t> cells;
    uint8_t& at(int dx, int dz) { return cells[(dz + radius) * size + (dx + radius)]; }
} grid;

std::vector<Entry> entries;
std::atomic<float> window_aspect{16.0f / 9.0f};

struct Region { uint32_t mtx_used = 0, dl_used = 0; };
Region regions[kRegions];
int last_region = -1;

// Marks the cells a ray crosses, from the camera outward, as func_8000AA74 / func_8000A5F0 do: a tile with flag 4
// or 8 on the way marks it and every cell after it with 8 or 0x10.
void cast_ray(uint8_t* rdram, float x0, float z0, float x1, float z1, float cell, int map_w, int map_h,
              gpr tiles, gpr descs, int floor_offset) {
    float gx = x0 / cell, gz = z0 / cell;
    float ex = x1 / cell, ez = z1 / cell;
    int cx = (int)std::floor(gx), cz = (int)std::floor(gz);
    int tx = (int)std::floor(ex), tz = (int)std::floor(ez);
    float dx = ex - gx, dz = ez - gz;
    int sx = dx > 0 ? 1 : (dx < 0 ? -1 : 0), sz = dz > 0 ? 1 : (dz < 0 ? -1 : 0);
    float tdx = sx != 0 ? std::fabs(1.0f / dx) : INFINITY;
    float tdz = sz != 0 ? std::fabs(1.0f / dz) : INFINITY;
    float tmx = sx > 0 ? (cx + 1 - gx) * tdx : (sx < 0 ? (gx - cx) * tdx : INFINITY);
    float tmz = sz > 0 ? (cz + 1 - gz) * tdz : (sz < 0 ? (gz - cz) * tdz : INFINITY);
    uint8_t carried = 0;
    for (int steps = 0; steps < 4 * grid.size; steps++) {
        int ox = cx - grid.cx, oz = cz - grid.cz;
        if (ox < -grid.radius || ox > grid.radius || oz < -grid.radius || oz > grid.radius) break;
        if (cx >= 0 && cz >= 0 && cx < map_w && cz < map_h) {
            uint16_t tile = MEM_HU(2 * (cz * map_w + cx + floor_offset), tiles);
            int8_t flags = MEM_B(tile * 8 + 7, descs);
            if (flags & 4) carried |= 8;
            if (flags & 8) carried |= 0x10;
        }
        grid.at(ox, oz) |= 1 | carried;
        if (cx == tx && cz == tz) break;
        if (tmx < tmz) { tmx += tdx; cx += sx; }
        else { tmz += tdz; cz += sz; }
        if (tmx > 1.0f && tmz > 1.0f && (cx != tx || cz != tz)) {
            // Past the end point (float rounding): finish on the end cell.
            cx = tx; cz = tz;
        }
    }
}

int region_for_frame(uint8_t* rdram) {
    uint32_t head = (uint32_t)MEM_W(0, kDLHead);
    int idx = (int)((head - kGameFrameBase) / kGameFrameStride) % kRegions;
    if (idx < 0) idx = 0;
    if (idx != last_region) regions[idx] = Region{};
    last_region = idx;
    return idx;
}

} // namespace

extern "C" void superman64_set_window_aspect(float aspect) {
    if (aspect > 0.1f && aspect < 10.0f) window_aspect.store(aspect, std::memory_order_relaxed);
}

extern "C" int superman64_aspect_is_expand(void);

// SUPERMAN64_CULL_ORIGINAL=1 runs the game's own culling instead. SUPERMAN64_CULL_COMPARE=1 runs both, draws the
// game's, and logs the cells the game draws that ours would not (and the other way round).
enum class CullMode { Replaced, Original, Compare };
static CullMode cull_mode() {
    static const CullMode mode = std::getenv("SUPERMAN64_CULL_COMPARE") ? CullMode::Compare
                               : std::getenv("SUPERMAN64_CULL_ORIGINAL") ? CullMode::Original : CullMode::Replaced;
    return mode;
}

// func_8000B110(f12 cam x, f14 cam z, a2 yaw degrees (float bits), a3 view distance)
extern "C" int superman64_cull_fill(uint8_t* rdram, recomp_context* ctx) {
    if (cull_mode() == CullMode::Original) return 0;
    float cam_x = ctx->f12.fl, cam_z = ctx->f14.fl;
    float yaw = as_float((uint32_t)ctx->r6);
    int distance = (int32_t)ctx->r7;
    int cell = MEM_W(0, kCellSize);
    if (cell <= 0) cell = 512;

    int radius = (int)std::ceil(distance * 1.25f / cell) + 2;
    radius = std::clamp(radius, 15, 160);
    grid.radius = radius;
    grid.size = 2 * radius + 1;
    grid.cells.assign((size_t)grid.size * grid.size, 0);
    grid.cx = (int)std::floor(cam_x / cell);
    grid.cz = (int)std::floor(cam_z / cell);

    // The game's half angle is at least 62 degrees. Make sure it also covers the whole picture at the window's
    // aspect ratio (ultrawide), with a little to spare.
    float half = std::fabs(mem_f(rdram, kViewHalfAngle));
    half = std::max(half, 62.0f);
    float fovy = mem_f(rdram, kFovY);
    float aspect = superman64_aspect_is_expand() ? window_aspect.load(std::memory_order_relaxed) : mem_f(rdram, kGameAspect);
    if (fovy > 1.0f && fovy < 179.0f && aspect > 0.1f) {
        float screen_half = std::atan(std::tan(fovy * 0.5f * kPi / 180.0f) * aspect) * 180.0f / kPi;
        half = std::max(half, screen_half + 6.0f);
    }
    half = std::min(half, 89.0f);

    int map_w = MEM_W(0, kMapW), map_h = MEM_W(0, kMapH);
    gpr tiles = (gpr)(int32_t)MEM_W(0, kMapTiles);
    gpr descs = (gpr)(int32_t)MEM_W(0, kTileDescs);
    int floor_offset = MEM_W(0, kFloorOffset);
    const float to_rad = kPi / 180.0f;

    // One ray per half cell of arc at the far end.
    float arc_cells = 2.0f * half * to_rad * (float)distance / cell;
    int rays = std::clamp((int)std::ceil(arc_cells * 2.0f) + 1, 16, 2048);
    for (int i = 0; i <= rays; i++) {
        float a = (yaw - half + 2.0f * half * i / rays) * -to_rad;
        cast_ray(rdram, cam_x, cam_z, cam_x + std::cos(a) * distance, cam_z + std::sin(a) * distance, (float)cell,
                 map_w, map_h, tiles, descs, floor_offset);
    }
    float a = yaw * -to_rad;
    float ahead = distance + distance / 4;
    cast_ray(rdram, cam_x, cam_z, cam_x + std::cos(a) * ahead, cam_z + std::sin(a) * ahead, (float)cell,
             map_w, map_h, tiles, descs, floor_offset);

    // Grow the marked area by a cell (taking a neighbour's flags), standing in for the width the game gives its
    // rays (D_8013B924) and keeping cells at the edge of the view from popping in and out.
    {
        std::vector<uint8_t> grown = grid.cells;
        const int n = grid.size;
        for (int z = 0; z < n; z++)
            for (int x = 0; x < n; x++) {
                if (grid.cells[z * n + x]) continue;
                uint8_t v = 0;
                if (x > 0) v |= grid.cells[z * n + x - 1];
                if (x < n - 1) v |= grid.cells[z * n + x + 1];
                if (z > 0) v |= grid.cells[(z - 1) * n + x];
                if (z < n - 1) v |= grid.cells[(z + 1) * n + x];
                grown[z * n + x] = v;
            }
        grid.cells.swap(grown);
    }

    // The cells right around the camera, so nothing beside or just behind it pops while turning.
    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++) grid.at(dx, dz) |= 1;
    return cull_mode() == CullMode::Replaced;
}

// func_8000B294(a0 cam x, a1 cam y, a2 cam z, a3 level header, sp+0x10 other-floor pass): adds this floor's
// marked cells to the draw list.
extern "C" int superman64_cull_collect(uint8_t* rdram, recomp_context* ctx) {
    if (cull_mode() == CullMode::Original) return 0;
    const int handled = cull_mode() == CullMode::Replaced;
    if (entries.size() >= kMaxEntries || grid.size == 0) return handled;
    int cell = MEM_W(0, kCellSize);
    if (cell <= 0) return handled;
    int cam_cx = (int32_t)ctx->r4 / cell;
    int cam_y = (int32_t)ctx->r5;
    int cam_cz = (int32_t)ctx->r6 / cell;
    gpr header = ctx->r7;
    int other_floor_pass = MEM_W(0x10, ctx->r29);

    if (cull_mode() == CullMode::Compare && std::getenv("SUPERMAN64_CULL_GRIDS")) {
        static int n = 0;
        if (++n == 400) {
            std::printf("[cull grids] game | ours (row = z offset -15..15, col = x offset -15..15)\n");
            for (int r = 0; r < 31; r++) {
                char line[80]; int k = 0;
                for (int c = 0; c < 31; c++) { uint8_t v = MEM_B(r * 31 + c, addr(0x8013BA00)); line[k++] = v ? (v & 0x18 ? '#' : 'o') : '.'; }
                line[k++] = ' '; line[k++] = '|'; line[k++] = ' ';
                for (int c = 0; c < 31; c++) { uint8_t v = grid.at(c - 15, r - 15); line[k++] = v ? (v & 0x18 ? '#' : 'o') : '.'; }
                line[k] = 0;
                std::printf("%s\n", line);
            }
        }
    }
    MEM_H(0, kPassFlags) = 0;
    int floor_height = MEM_HU(0x24, header);
    int map_w = MEM_W(0, kMapW), map_h = MEM_W(0, kMapH);
    int floor = floor_height ? cam_y / floor_height + 1 : 1;
    MEM_W(0, kFloor) = floor;
    int floor_offset = (floor - 1) * map_w * map_h;
    MEM_W(0, kFloorOffset) = floor_offset;
    float floor_y = (float)((floor - 1) * floor_height);
    if (floor <= 0 || (int)MEM_HU(0x16, header) < floor) return handled;

    gpr tiles = (gpr)(int32_t)MEM_W(0, kMapTiles);
    gpr descs = (gpr)(int32_t)MEM_W(0, kTileDescs);
    int centre = MEM_W(0, kCellCentre);
    bool main_pass = MEM_W(0, kMainPass) != 0;
    float cam_x = mem_f(rdram, kCamX), cam_y_f = mem_f(rdram, kCamY), cam_z = mem_f(rdram, kCamZ);
    uint16_t pass_flags = 0;

    for (int dz = -grid.radius; dz <= grid.radius; dz++) {
        int z = grid.cz + dz;
        if (z < 0 || z >= map_h) continue;
        for (int dx = -grid.radius; dx <= grid.radius; dx++) {
            int x = grid.cx + dx;
            if (x < 0 || x >= map_w) continue;
            uint8_t g = grid.at(dx, dz);
            if (other_floor_pass ? (g & 0x18) == 0 : g == 0) continue;
            uint16_t tile = MEM_HU(2 * (z * map_w + x + floor_offset), tiles);
            if (tile == 0) {
                int8_t flags = MEM_B(7, descs);
                if (flags & 4) pass_flags |= 8;
                if (flags & 8) pass_flags |= 0x10;
                continue;
            }
            int8_t flags = MEM_B(tile * 8 + 7, descs);
            if ((uint32_t)MEM_W(tile * 8, descs) == 0) continue;
            if ((flags & 0x40) && !main_pass) continue; // the game drops these outside the main pass
            float wx = (float)(x * cell + centre), wz = (float)(z * cell + centre);
            float ddx = wx - cam_x, ddy = floor_y - cam_y_f, ddz = wz - cam_z;
            entries.push_back(Entry{tile, ddx * ddx + ddy * ddy + ddz * ddz, (float)((x - cam_cx) * cell + centre),
                                    floor_y, (float)((z - cam_cz) * cell + centre)});
            pass_flags |= g & 0x18;
            if (entries.size() >= kMaxEntries) break;
        }
        if (entries.size() >= kMaxEntries) break;
    }
    if (!handled) return 0; // compare: the game's pass runs next and sets its own results
    MEM_H(0, kPassFlags) = pass_flags;
    MEM_W(0, kEntryCount) = (int32_t)entries.size();
    return 1;
}

static void compare_with_game_list(uint8_t* rdram) {
    struct Key { int tile, x, y, z; bool operator<(const Key& o) const { return std::tie(tile, x, y, z) < std::tie(o.tile, o.x, o.y, o.z); } };
    std::vector<Key> game, ours;
    int n = std::min<int>(MEM_W(0, kEntryCount), 300);
    for (int i = 0; i < n; i++) {
        game.push_back(Key{MEM_H(i * 2, addr(0x8013BDC8)), (int)mem_f(rdram, addr(0x8013C4D0 + i * 12)),
                           (int)mem_f(rdram, addr(0x8013C4D4 + i * 12)), (int)mem_f(rdram, addr(0x8013C4D8 + i * 12))});
    }
    for (const Entry& e : entries) ours.push_back(Key{e.tile, (int)e.x, (int)e.y, (int)e.z});
    std::sort(game.begin(), game.end());
    std::sort(ours.begin(), ours.end());
    std::vector<Key> game_only, ours_only;
    std::set_difference(game.begin(), game.end(), ours.begin(), ours.end(), std::back_inserter(game_only));
    std::set_difference(ours.begin(), ours.end(), game.begin(), game.end(), std::back_inserter(ours_only));
    static int calls = 0;
    if (++calls % 25 == 0 || (!game_only.empty() && calls % 5 == 0)) {
        std::printf("[cull compare] game %zu, ours %zu, game only %zu, ours only %zu", game.size(), ours.size(),
                    game_only.size(), ours_only.size());
        for (size_t i = 0; i < game_only.size() && i < 6; i++)
            std::printf(" (t%d %d,%d,%d)", game_only[i].tile, game_only[i].x, game_only[i].y, game_only[i].z);
        std::printf("\n");
    }
}

// func_8000B9A4: sorts and draws the list.
extern "C" int superman64_cull_draw(uint8_t* rdram, recomp_context* ctx) {
    if (cull_mode() == CullMode::Original) return 0;
    if (cull_mode() == CullMode::Compare) {
        compare_with_game_list(rdram);
        entries.clear();
        return 0;
    }
    for (int i = 0; i < 300; i++) MEM_B(i, kTileDrawn) = 0;
    if (entries.empty()) { MEM_W(0, kEntryCount) = 0; return 1; }

    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.dist2 < b.dist2; });
    int level = MEM_B(0, kLevelIndex);
    bool front_to_back = MEM_B(level, kDrawFrontToBack) == 1;

    int r = region_for_frame(rdram);
    Region& reg = regions[r];
    uint32_t base = kRegionBase + r * kRegionSize;
    size_t room_mtx = (kMatrixArea - reg.mtx_used) / 0x80;
    size_t room_dl = (kRegionSize - kMatrixArea - reg.dl_used - 16) / kEntryDLBytes;
    size_t count = std::min({entries.size(), room_mtx, room_dl});
    if (count < entries.size()) {
        // Out of room this frame (many draw calls in one frame buffer): start the region over.
        reg = Region{};
        count = std::min({entries.size(), (size_t)(kMatrixArea / 0x80), (size_t)((kRegionSize - kMatrixArea - 16) / kEntryDLBytes)});
    }

    uint32_t mtx = base + reg.mtx_used;
    uint32_t dl_start = base + kMatrixArea + reg.dl_used;
    uint32_t dl = dl_start;
    auto push = [&](uint32_t w0, uint32_t w1) {
        MEM_W(0, addr(dl)) = (int32_t)w0;
        MEM_W(4, addr(dl)) = (int32_t)w1;
        dl += 8;
    };

    gpr descs = (gpr)(int32_t)MEM_W(0, kTileDescs);
    float scale = mem_f(rdram, kWorldScale);
    gpr saved_sp = ctx->r29;
    ctx->r29 -= 0x40;
    int drawn = 0;
    for (size_t k = 0; k < count; k++) {
        const Entry& e = entries[front_to_back ? k : count - 1 - k];
        if (e.tile < 300) MEM_B(e.tile, kTileDrawn) = 1;
        uint32_t tile_dl = (uint32_t)MEM_W(e.tile * 8, descs);
        if (e.tile == 0 || tile_dl == 0) continue;
        int8_t rot = MEM_B(e.tile * 8 + 5, descs);
        int8_t extra = MEM_B(e.tile * 8 + 6, descs);

        push(0xB6000000, 0x00003000);
        ctx->r4 = addr(mtx);
        ctx->r5 = (int32_t)as_bits(e.x * scale);
        ctx->r6 = (int32_t)as_bits(e.y * scale);
        ctx->r7 = (int32_t)as_bits(e.z * scale);
        guTranslate(rdram, ctx);
        ctx->r4 = addr(mtx + 0x40);
        ctx->r5 = MEM_W(rot * 4, kRotAngles);
        ctx->r6 = 0;
        ctx->r7 = (int32_t)0x3F800000;
        MEM_W(0x10, ctx->r29) = 0;
        guRotate(rdram, ctx);
        push(0x01020040, mtx);
        push(0x01000040, kViewMatrixPhys);
        push(0x01000040, mtx + 0x40);
        mtx += 0x80;
        uint32_t extra_mtx = (uint32_t)MEM_W(extra * 4, kExtraMatrices);
        if (extra_mtx != 0) {
            push(0xB7000000, 0x00001000);
            push(0x01000040, extra_mtx);
        } else {
            push(0xB7000000, 0x00002000);
        }
        push(0x06000000, tile_dl);
        drawn++;
    }
    ctx->r29 = saved_sp;
    MEM_W(0, kDrawnCount) = MEM_W(0, kDrawnCount) + drawn;

    // Branch from the frame's display list to ours, and back to the next command there.
    uint32_t head = (uint32_t)MEM_W(0, kDLHead);
    push(0x06010000, head + 8);
    MEM_W(0, addr(head)) = (int32_t)0x06010000;
    MEM_W(4, addr(head)) = (int32_t)dl_start;
    MEM_W(0, kDLHead) = (int32_t)(head + 8);

    static int diag_calls = 0;
    if (std::getenv("SUPERMAN64_CULL_DIAG") && ++diag_calls % 120 == 0)
        std::printf("[cull] grid %d cells each way, %zu entries, %d drawn\n", grid.radius, entries.size(), drawn);

    reg.mtx_used = mtx - base;
    reg.dl_used = dl - (base + kMatrixArea);
    MEM_W(0, kEntryCount) = (int32_t)entries.size();
    entries.clear();
    return 1;
}

// func_8000BF20 starts a frame's culling: a new, empty list.
extern "C" void superman64_cull_begin(void) {
    entries.clear();
}
