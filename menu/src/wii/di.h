// The disc drive, through IOS (/dev/di). Used by the menu to show what is in it, and by the
// booter to start it.
#pragma once
#include <gccore.h>
#include <ogc/ipc.h>

#include <cstring>

namespace di {

constexpr u32 kWiiMagic = 0x5D1C9EA3, kGameCubeMagic = 0xC2339F3D;    // at 0x18 and 0x1C of a disc's header
constexpr u32 kDiscMark = 0xC3F81A8E;                                 // the last word of a Wii disc's region block
constexpr u32 kTmdBytes = 0x4A00;                                     // room for any title's description (TMD)

inline u32 word(const void* p) { u32 v; std::memcpy(&v, p, 4); return v; }
inline u32 round32(u32 n) { return (n + 31) & ~31u; }

// One open drive. The drive writes into memory itself: what is handed to it must be 32-byte
// aligned and a multiple of 32 long. Keep a Drive in static storage for the same reason.
struct Drive {
    alignas(32) u32 in[8];
    alignas(32) u8 small[32];
    alignas(32) ioctlv vec[5];
    alignas(32) u32 es_error[8];
    s32 fd = -1;

    bool open() {
        alignas(32) static char path[32] = "/dev/di";
        fd = IOS_Open(path, 0);
        return fd >= 0;
    }
    void close() {
        if (fd >= 0) IOS_Close(fd);
        fd = -1;
    }
    // True when the drive did what was asked.
    bool command(u32 cmd, u32 a = 0, u32 b = 0, void* out = nullptr, u32 len = 0, u32 c = 0) {
        std::memset(in, 0, sizeof in);
        in[0] = cmd << 24;
        in[1] = a;
        in[2] = b;
        in[3] = c;
        if (!out) { out = small; len = sizeof small; }
        return IOS_Ioctl(fd, cmd, in, sizeof in, out, len) == 1;
    }
    bool disc_inside() {
        std::memset(small, 0, sizeof small);
        return command(0x88) && (word(small) & 2);
    }
    bool reset() { return command(0x8A, 1); }                                                   // and spin up
    bool read_id(void* out32) { return command(0x70, 0, 0, out32, 32); }                        // the disc's first 32 bytes
    bool read_plain(void* out, u32 len, u64 at) { return command(0x8D, len, (u32)(at >> 2), out, len); }   // outside the partitions
    bool read(void* out, u32 len, u64 at) { return command(0x71, len, (u32)(at >> 2), out, len); }         // inside the open one
    // Checks the partition's signatures and opens it. tmd: kTmdBytes.
    bool open_partition(u64 at, void* tmd) {
        std::memset(in, 0, sizeof in);
        in[0] = 0x8Bu << 24;
        in[1] = (u32)(at >> 2);
        vec[0] = {in, sizeof in};
        vec[1] = {nullptr, 0};                        // the ticket and the certificates: from the disc
        vec[2] = {nullptr, 0};
        vec[3] = {tmd, 0x49E4};
        vec[4] = {es_error, sizeof es_error};
        es_error[0] = 0;
        return IOS_Ioctlv(fd, 0x8B, 3, 2, vec) == 1 && (s32)es_error[0] >= 0;
    }
    bool close_partition() { return command(0x8C); }
    bool stop_motor() { return command(0xE3); }
    bool no_audio_streaming() { return command(0xE4); }              // the GameCube's sound straight off the disc

    // The partition that holds the game, or 0. buf: 32 bytes and up to 256 entries (2 KiB).
    u64 game_partition(void* buf) {
        u8* p = (u8*)buf;
        if (!read_plain(p, 32, 0x40000)) return 0;
        const u32 count = word(p);
        const u64 table = (u64)word(p + 4) << 2;
        if (!count || count > 256 || !read_plain(p, round32(count * 8), table)) return 0;
        for (u32 i = 0; i < count; i++)
            if (word(p + 8 * i + 4) == 0) return (u64)word(p + 8 * i) << 2;
        return 0;
    }
};

}  // namespace di
