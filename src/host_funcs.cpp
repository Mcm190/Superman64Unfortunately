// Host implementations of the libultra functions that sit between the game and the hardware.
//
// Controller Pak: the game's own PFS filesystem code is recompiled (symbols/game_libultra.txt), and
// only the hardware leaves are emulated here. __osContRamRead and __osContRamWrite move 32-byte
// blocks to and from a 32 KiB image, and the presence checks report a pak in port 1. The image
// is a standard .mpk, so saves are interchangeable with emulators.
#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <system_error>

#include "librecomp/helpers.hpp"
#include "ultramodern/ultra64.h"

#include "rl_achievements.h"
#include "superman_pak.h"

namespace {

constexpr s32 PFS_ERR_NOPACK = 1;

constexpr size_t block_size = 32;               // one SI transfer
constexpr size_t page_size = 256;
constexpr size_t pak_size = 32 * 1024;          // 128 pages, 1024 blocks
constexpr uint16_t pak_blocks = pak_size / block_size;
constexpr int pak_channel = 0;

struct PakState {
    std::mutex mutex;
    std::array<uint8_t, pak_size> data{};
    // Addresses past the RAM (0x8000 bank select, 0xC000 rumble) are latches: a read returns the
    // last block written there. Rumble detection writes 0xFE to 0x8000 and reads it back, and a
    // Controller Pak echoes it.
    std::array<uint8_t, block_size> latch{};
    std::filesystem::path path;
    bool present = false;
} pak_state;

void put_u16(uint8_t* p, uint16_t v) { p[0] = v >> 8; p[1] = v & 0xFF; }
void put_u32(uint8_t* p, uint32_t v) { put_u16(p, v >> 16); put_u16(p + 2, v & 0xFFFF); }

// Lay out an empty, valid pak the way libultra's own formatter would: an ID block (and its three
// backups) with good checksums, two identical inode pages with every data page free, and an empty
// note table.
void format(std::array<uint8_t, pak_size>& m) {
    m.fill(0);

    // __OSPackId: repaired, random, serial_mid, serial_low, deviceid, banks, version, checksum, ~checksum
    uint8_t id[block_size]{};
    put_u32(id + 0, 0xFFFFFFFF);
    put_u32(id + 4, 0x53363421);          // arbitrary "random"/serial values
    put_u32(id + 8, 0x52454330);
    put_u32(id + 12, 0x4D503031);
    put_u32(id + 16, 0x00000000);
    put_u32(id + 20, 0x00000001);
    put_u16(id + 24, 0x0001);             // deviceid: bit 0 set means the ID is valid
    id[26] = 1;                           // banks
    id[27] = 0;                           // version
    uint16_t sum = 0, isum = 0;           // __osIdCheckSum: 14 big-endian halfwords
    for (int i = 0; i < 28; i += 2) {
        uint16_t w = (id[i] << 8) | id[i + 1];
        sum += w;
        isum += (uint16_t)~w;
    }
    put_u16(id + 28, sum);
    put_u16(id + 30, isum);
    for (size_t block : { 1, 3, 4, 6 }) {
        std::copy(std::begin(id), std::end(id), m.begin() + block * block_size);
    }

    // Inode table (page 1) and its backup (page 2). Pages 0-4 are system pages. Every other entry
    // is PFS_PAGE_NOT_USED (0x0003). Byte 1 holds the 8-bit sum of entries 5-127.
    for (size_t page : { 1, 2 }) {
        uint8_t* p = m.data() + page * page_size;
        unsigned total = 0;
        for (size_t entry = 5; entry < 128; entry++) {
            p[entry * 2 + 0] = 0x00;
            p[entry * 2 + 1] = 0x03;
            total += 0x03;
        }
        p[1] = total & 0xFF;
    }
}

bool save_locked() {
    std::error_code ec;
    std::filesystem::create_directories(pak_state.path.parent_path(), ec);
    auto tmp = pak_state.path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out.write(reinterpret_cast<const char*>(pak_state.data.data()), pak_state.data.size())) {
            return false;
        }
    }
    std::filesystem::rename(tmp, pak_state.path, ec);
    return !ec;
}

} // namespace

void superman64::pak::init(const std::filesystem::path& mpk_path) {
    std::lock_guard lock{ pak_state.mutex };
    pak_state.path = mpk_path;
    pak_state.present = true;

    std::ifstream in(mpk_path, std::ios::binary);
    if (in && in.read(reinterpret_cast<char*>(pak_state.data.data()), pak_state.data.size())) {
        printf("Controller Pak: %s\n", mpk_path.string().c_str());
        return;
    }
    format(pak_state.data);
    if (save_locked()) {
        printf("Controller Pak: created %s\n", mpk_path.string().c_str());
    } else {
        fprintf(stderr, "Controller Pak: could not write %s; saves will not persist\n", mpk_path.string().c_str());
    }
}

bool superman64::pak::present(int channel) {
    return pak_state.present && channel == pak_channel;
}

// s32 __osContRamRead(OSMesgQueue* mq, int channel, u16 address, u8* buffer)
extern "C" void __osContRamRead_recomp(uint8_t* rdram, recomp_context* ctx) {
    int channel = (s32)ctx->r5;
    uint16_t address = (uint16_t)ctx->r6;
    gpr buffer = ctx->r7;
    if (!superman64::pak::present(channel)) {
        _return<s32>(ctx, PFS_ERR_NOPACK);
        return;
    }
    std::lock_guard lock{ pak_state.mutex };
    const uint8_t* src = address < pak_blocks ? pak_state.data.data() + address * block_size : pak_state.latch.data();
    bool any_nonzero = false;
    for (size_t i = 0; i < block_size; i++) {
        MEM_B(i, buffer) = src[i];
        if (src[i] != 0) any_nonzero = true;
    }
    // Pages 0..4 (blocks 0..39) are Controller Pak system/inode/directory pages; pages 5+ are save data.
    if (address >= 40 && address < pak_blocks && any_nonzero) {
        static auto last_notified = std::chrono::steady_clock::time_point{};
        auto now = std::chrono::steady_clock::now();
        if (last_notified.time_since_epoch().count() == 0 ||
            std::chrono::duration_cast<std::chrono::milliseconds>(now - last_notified).count() >= 2000) {
            last_notified = now;
            rl_ach_save_loaded();
        }
    }
    _return<s32>(ctx, 0);
}

// s32 __osContRamWrite(OSMesgQueue* mq, int channel, u16 address, u8* buffer, int force)
extern "C" void __osContRamWrite_recomp(uint8_t* rdram, recomp_context* ctx) {
    int channel = (s32)ctx->r5;
    uint16_t address = (uint16_t)ctx->r6;
    gpr buffer = ctx->r7;
    if (!superman64::pak::present(channel)) {
        _return<s32>(ctx, PFS_ERR_NOPACK);
        return;
    }
    std::lock_guard lock{ pak_state.mutex };
    uint8_t* dst = address < pak_blocks ? pak_state.data.data() + address * block_size : pak_state.latch.data();
    for (size_t i = 0; i < block_size; i++) {
        dst[i] = MEM_B(i, buffer);
    }
    if (address < pak_blocks && !save_locked()) {
        fprintf(stderr, "Controller Pak: write to %s failed\n", pak_state.path.string().c_str());
    }
    _return<s32>(ctx, 0);
}

// s32 __osPfsGetStatus(OSMesgQueue* mq, int channel)
extern "C" void __osPfsGetStatus_recomp(uint8_t* rdram, recomp_context* ctx) {
    _return<s32>(ctx, superman64::pak::present((s32)ctx->r5) ? 0 : PFS_ERR_NOPACK);
}

// s32 osPfsIsPlug(OSMesgQueue* mq, u8* pattern)
extern "C" void osPfsIsPlug_recomp(uint8_t* rdram, recomp_context* ctx) {
    gpr pattern = ctx->r5;
    uint8_t bits = 0;
    for (int channel = 0; channel < 4; channel++) {
        if (superman64::pak::present(channel)) {
            bits |= 1 << channel;
        }
    }
    MEM_B(0, pattern) = bits;
    _return<s32>(ctx, 0);
}

// The SI bus lock. Host-side pak access is already serialized by pak_state.mutex, so these only need
// to exist for the game's osPfsInitPak.
extern "C" void __osSiGetAccess_recomp(uint8_t* rdram, recomp_context* ctx) {}
extern "C" void __osSiRelAccess_recomp(uint8_t* rdram, recomp_context* ctx) {}
