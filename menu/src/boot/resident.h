// What the part that stays with the game (resident.cpp) is given by the booter, and keeps. The booter
// puts it at the top of the second memory, below the IOS, and leaves its address at kPointerAt, at the
// end of the low memory no game uses, where the code itself lies. (Not at its start: that word, where
// the homebrew return stub begins, does get written to.)
#pragma once
#include "patch.h"

namespace patch {

constexpr u32 kCodeAt = 0x80001810, kPointerAt = 0x80002FFC, kCodeEnd = 0x80003000;
constexpr u32 kSites = 64, kBounce = 0x8000, kResidentMagic = 0x4D4E5752;     // "MNWR"

typedef int (*Callback)(int result, void* context);
typedef int (*IoctlAsync)(int fd, int cmd, void* in, int in_len, void* out, int out_len, Callback cb, void* context);
typedef int (*OpenAsync)(const char* path, int mode, Callback cb, void* context);
typedef int (*CloseAsync)(int fd, Callback cb, void* context);
struct Vector { void* data; u32 len; };
typedef int (*IoctlvAsync)(int fd, int cmd, int in, int io, Vector* v, Callback cb, void* context);

struct alignas(32) Resident {
    u32 magic;
    u32 floor;                                        // the second memory's end, as the game is to see it
    u32 cios;                                         // the SD card is read through d2x (sd), not the console's slot
    const Segment* segments;
    u32 segments_count;
    const Run* runs;
    u8* bounce;                                       // kBounce bytes
    u32 boot[3];                                      // the file table's new place, length and room
    Site sites[kSites];
    u32 sites_count;

    // The read being served.
    Callback cb;
    void* context;
    u8* out;
    u32 word, len, pos, end;                          // pos, end: in the virtual space
    u32 state, chunk, skip, bounced, failed, retried;
    u32 wrong_at;                                     // the step that last failed (resident.cpp), for the booter to say
    int wrong_result, result;                         // what the IOS answered then, and answered last
    u32 step, last, since, widening;                  // of starting the card: the next step, the one to stop at
    u32 site;                                         // whose program's IOS calls are being used
    int di, sd;                                       // open files; sd: -1 when not open, the booter's under d2x
    u32 rca, known, sdhc, ready;                      // of the SD card
    alignas(32) u32 block[8];                         // the request as the game made it, and our own reads'
    alignas(32) u32 in[16];
    alignas(32) u32 reply[8];
    alignas(32) u32 value[8];
    alignas(32) u32 count[8];
    alignas(32) Vector vec[3];
    alignas(32) char path[32];
};

}  // namespace patch
