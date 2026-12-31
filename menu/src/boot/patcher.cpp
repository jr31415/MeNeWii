#include "patcher.h"

#include <gccore.h>
#include <ogc/lwp_heap.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/machine/processor.h>
#include <sdcard/wiisd_io.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>

#include "patch_disc.h"
#include "resident.h"
#include "resident_bin.h"                             // the part that stays, as bytes (build.sh)

// Working room in the second memory: the booter's own lies where the apploader is about to load. It
// ends where the menu left its order (backup.h).
namespace {
constexpr u32 kRoomAt = 0x90200000, kRoomEnd = 0x92000000;
heap_cntrl room;
bool room_made = false;
void* take(std::size_t n) {
    if (!room_made) { __lwp_heap_init(&room, (void*)kRoomAt, kRoomEnd - kRoomAt, 32); room_made = true; }
    return __lwp_heap_allocate(&room, n ? (u32)n : 1);
}
}  // namespace

void* operator new(std::size_t n) { return take(n); }
void* operator new[](std::size_t n) { return take(n); }
void operator delete(void* p) noexcept { if (p) __lwp_heap_free(&room, p); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }

namespace patch {
namespace {

di::Drive* drive_;
bool d2x_;
Resident* resident;
const u8* order_;
u32 order_size_;
s32 sd_fd = -1;
constexpr u32 kPiece = 0x8000;
alignas(32) u8 piece[kPiece + 64];                    // what the drive and the card are read into

// ---- The SD card, read while waiting.
bool sd_read(u32 sector, u32 count, u8* to) {
    if (!d2x_) {
        static bool started = false;
        if (!started) started = __io_wiisd.startup() && __io_wiisd.isInserted();
        return started && __io_wiisd.readSectors(sector, count, to);
    }
    alignas(32) static u32 at[8], n[8];
    alignas(32) static ioctlv vec[3];
    if (sd_fd < 0) return false;
    at[0] = sector;
    n[0] = count;
    DCFlushRange(at, sizeof at);
    DCFlushRange(n, sizeof n);
    DCInvalidateRange(to, count * 512);
    vec[0] = {at, 4};
    vec[1] = {n, 4};
    vec[2] = {to, count * 512};
    return IOS_Ioctlv(sd_fd, 0x02, 2, 1, vec) == 0;   // d2x answers 1 for a read that failed
}

// `len` bytes of the disc from `word` words and `odd` bytes on, into anywhere.
bool from_disc(u32 word, u32 odd, u8* to, u32 len) {
    while (len) {
        word += odd / 4;
        odd &= 3;
        const u32 n = std::min(len, kPiece - 4);
        if (!drive_->command(0x71, di::round32(n + odd), word, piece, di::round32(n + odd))) return false;
        std::memcpy(to, piece + odd, n);
        to += n;
        len -= n;
        odd += n;
    }
    return true;
}

bool from_card(u32 run, u32 byte, u8* to, u32 len) {
    u32 sector = byte / 512, odd = byte % 512;
    while (sector >= resident->runs[run].count) sector -= resident->runs[run++].count;
    while (len) {
        const Run& r = resident->runs[run];
        const u32 count = std::min({r.count - sector, (odd + len + 511) / 512, kPiece / 512});
        const u32 n = std::min(len, count * 512 - odd);
        if (r.sector == kNowhere) std::memset(to, 0, n);
        else {
            if (!sd_read(r.sector + sector, count, piece)) return false;
            std::memcpy(to, piece + odd, n);
        }
        to += n;
        len -= n;
        odd = 0;
        sector += count;
        if (sector >= r.count) { sector = 0; run++; }
    }
    return true;
}

// Any stretch of the disc the game is to see: virtual places put together as resident.cpp does.
bool read_any(u32 word, u8* to, u32 len) {
    if (word < kVirtualWord) return from_disc(word, 0, to, len);
    const u32 start = (word - kVirtualWord) * 4, end = start + len;
    std::memset(to, 0, len);
    for (u32 i = 0; i < resident->segments_count; i++) {
        const Segment& s = resident->segments[i];
        const u32 a = std::max(s.at, start), b = std::min(s.at + s.len, end);
        if (a >= b) continue;
        u8* into = to + (a - start);
        const u32 off = a - s.at, n = b - a;
        if (s.kind == kMem) std::memcpy(into, (const u8*)s.a + off, n);
        else if (s.kind == kDisc) { if (!from_disc(s.a, s.b + off, into, n)) return false; }
        else if (s.kind == kSd) { if (!from_card(s.a, s.b + off, into, n)) return false; }
    }
    return true;
}

// As resident.cpp does with what the game reads: the table's new place, and the read routines' calls.
void apply(u32 word, u32 len, u8* out) {
    const u32 words = len / 4;
    if (word < kVirtualWord)
        for (u32 k = 0; k < 3; k++)
            if (kBootWord + k >= word && kBootWord + k - word < words) ((u32*)out)[kBootWord + k - word] = resident->boot[k];
    for (u32 i = 0; i < resident->sites_count; i++) {
        Site& s = resident->sites[i];
        if (s.at < word || s.at - word >= words) continue;
        u32* p = (u32*)out + (s.at - word);
        if (*p == s.word) s.addr = (u32)p;            // turned to the code once that has its place (finish)
    }
}

bool fail(const char*& why, const char* what) { why = what; return false; }

// ---- The part that stays, tried before the game depends on it: a read is put to it with this
// program's own IOS calls, and what comes back compared with the booter's own way of reading.
typedef int (*Hook)(int fd, int cmd, void* in, int in_len, void* out, int out_len, Callback cb, void* context);
volatile int answered;
int answer(int result, void*) { answered = result ? result : -1; return 0; }

constexpr u32 kMost = 0x2000;
struct Trial { u32 word, len; u8* want; };            // what to ask for, and what should come back
u32 speed_, restarts_;
Trial trials[2];
int trials_count;

// Read the booter's way, while the booter still has the card: the start of a stretch from the card and
// of one from the disc.
bool prepare_trials(const char*& why) {
    alignas(32) static u8 want[2][kMost];
    trials_count = 0;
    for (const u32 kind : {(u32)kSd, (u32)kDisc})
        for (u32 i = 0; i < resident->segments_count; i++) {
            const Segment& s = resident->segments[i];
            if (s.kind != kind) continue;
            Trial& t = trials[trials_count];
            t = {kVirtualWord + s.at / 4, std::min(di::round32(s.len + (s.at & 3)), kMost), want[trials_count]};
            if (!read_any(t.word, t.want, t.len)) return fail(why, kind == kSd ? "the SD card could not be read" : "the disc could not be read");
            trials_count++;
            break;
        }
    return true;
}

// Puts a read to the part that stays, and waits. 0: no answer came.
int put(u32 word, u32 len, u8* to) {
    alignas(32) static u32 block[8];
    std::memset(block, 0, sizeof block);
    block[0] = 0x71u << 24;
    block[1] = len;
    block[2] = word;
    DCFlushRange(block, sizeof block);
    answered = 0;
    ((Hook)resident->code)(drive_->fd, 0x71, block, sizeof block, to, (int)len, answer, nullptr);
    for (int ms = 0; ms < 8000 && !answered; ms += 1) usleep(1000);
    return answered;
}

// How fast the part that stays reads the card: the largest of the mods' files, 32 KB at a time, as far
// as 2 MB of it. 0 if there is not enough to tell.
void time_card() {
    alignas(32) static u8 got[0x8000];
    const Segment* most = nullptr;
    for (u32 i = 0; i < resident->segments_count; i++) {
        const Segment& s = resident->segments[i];
        if (s.kind == kSd && (!most || s.len > most->len)) most = &s;
    }
    speed_ = 0;
    if (!most || most->len < 8 * sizeof got) return;
    const u32 restarts = resident->restarts, pieces = std::min<u32>(most->len / sizeof got, 64);
    const u64 from = gettime();
    for (u32 i = 0; i < pieces; i++)
        if (put(kVirtualWord + (most->at + i * sizeof got) / 4, sizeof got, got) != 1) return;
    const u32 ms = std::max<u32>(1, diff_msec(from, gettime()));
    speed_ = pieces * 32 * 1000 / ms;
    restarts_ = resident->restarts - restarts;
}

bool try_read(const Trial& t, const char*& why) {
    alignas(32) static u8 got[kMost];
    static char said[96];
    std::memset(got, 0xA5, t.len);
    DCFlushRange(got, t.len);
    put(t.word, t.len, got);
    const char* wrong = !answered ? "did not answer" : answered != 1 ? "could not read" : std::memcmp(got, t.want, t.len) ? "read something else" : nullptr;
    if (!wrong) return true;
    std::snprintf(said, sizeof said, "the part that stays with it %s (step %u, answer %d)", wrong,
                  (unsigned)(answered ? resident->wrong_at : resident->state), answered ? resident->wrong_result : resident->result);
    return fail(why, said);
}

bool try_resident(const char*& why) {
    Resident& r = *resident;
    static Site sites[kSites];
    const u32 count = r.sites_count;
    std::memcpy(sites, r.sites, sizeof sites);
    r.sites[0] = {0xFFFFFFFF, 0, (u32)IOS_IoctlAsync, (u32)IOS_OpenAsync, (u32)IOS_CloseAsync, (u32)IOS_IoctlvAsync, 0};
    r.sites_count = 1;                                // none that a read could meet
    r.site = 0;
    bool good = true;
    for (int i = 0; i < trials_count && good; i++) good = try_read(trials[i], why);
    if (good) time_card();
    std::memcpy(r.sites, sites, sizeof sites);
    r.sites_count = count;
    r.site = 0;
    if (!d2x_ && r.sd >= 0) { IOS_Close(r.sd); r.sd = -1; }
    r.known = r.ready = 0;                            // the game's first read starts the card, as was just tried
    DCFlushRange(resident, sizeof *resident);
    return good;
}

}  // namespace

u32 card_speed(u32& restarts) {
    restarts = restarts_;
    return speed_;
}

bool take_card() {
    alignas(32) static char path[32] = "/dev/sdio/sdhc";
    alignas(32) static ioctlv none[1];
    sd_fd = IOS_Open(path, 1);
    // Starting the card is asked as an ioctlv of nothing; d2x has no plain ioctls. 0: it did.
    return sd_fd >= 0 && IOS_Ioctlv(sd_fd, 0x01, 0, 0, none) == 0;
}

bool prepare(di::Drive& drive, const u8* order, u32 order_size, bool d2x, const char*& why) {
    drive_ = &drive;
    d2x_ = d2x;
    order_ = order;
    order_size_ = order_size;

    // The disc's file table, and the new one.
    u8 head[0x20];
    if (!from_disc(0x420 / 4, 0, head, sizeof head)) return fail(why, "its header could not be read");
    const u32 dol_word = di::word(head), table_word = di::word(head + 4), table_size = di::word(head + 8) * 4,
              table_room = di::word(head + 12) * 4;
    if (!table_size || table_size > 0x400000) return fail(why, "its file table is not one the mods can be applied to");
    std::vector<u8> table(table_size);
    if (!from_disc(table_word, 0, table.data(), table_size)) return fail(why, "its file table could not be read");
    Built built;
    if (!build(table.data(), table_size, order, order_size, built)) return fail(why, "the mods could not be fitted into its files");

    // What stays with the game, at the top of the second memory: the game is told it ends below this.
    const u32 segments_size = (u32)(built.segments.size() * sizeof(Segment)), runs_size = (u32)(built.runs.size() * sizeof(Run));
    const u32 need = di::round32(sizeof(Resident)) + di::round32(segments_size) + di::round32(runs_size) + (u32)built.table.size() + kBounce;
    u32 top = *(volatile u32*)0x80003128;
    if ((u32)SYS_GetArena2Hi() < top) top = (u32)SYS_GetArena2Hi();   // whatever the library keeps there
    if (top < 0x93000000 || top > 0x94000000 || need > 0x200000) return fail(why, "there is no room in memory for that many mods");
    u8* at = (u8*)((top - need) & ~63u);
    std::memset(at, 0, need);
    resident = (Resident*)at;
    at += di::round32(sizeof(Resident));
    Segment* segments = (Segment*)at;
    std::memcpy(segments, built.segments.data(), segments_size);
    at += di::round32(segments_size);
    std::memcpy(at, built.runs.data(), runs_size);
    resident->runs = (const Run*)at;
    at += di::round32(runs_size);
    std::memcpy(at, built.table.data(), built.table.size());
    segments[built.segments.size() - 1].a = (u32)at;
    at += built.table.size();
    resident->bounce = at;
    resident->magic = kResidentMagic;
    resident->floor = (u32)resident;
    resident->cios = d2x;
    resident->segments = segments;
    resident->segments_count = (u32)built.segments.size();
    const u32 words = (u32)built.table.size() / 4;
    resident->boot[0] = kVirtualWord + built.table_at / 4;
    resident->boot[1] = words;
    resident->boot[2] = std::max(words, table_room / 4) + (kCodeRoom + 32) / 4;   // and the code's room
    resident->sd = d2x ? sd_fd : -1;

    // Every program on the disc is looked through for where it reads: the one the apploader loads,
    // the one behind the apploader that OSExec goes through, and each .dol among the files.
    std::vector<u32> programs{dol_word};
    u8 loader[0x20];
    if (from_disc(0x2440 / 4, 0, loader, sizeof loader) && di::word(loader + 0x18) > 0x100) {
        const u32 trailer = 0x2460 + di::word(loader + 0x14);
        if (!(trailer & 3)) programs.push_back(trailer / 4);
    }
    const u8* t = built.table.data();
    const u32 count = get32(t + 8);
    for (u32 i = 1; i < count; i++) {
        const u8* e = t + 12 * i;
        if (e[0]) continue;
        const char* name = (const char*)t + count * 12 + (get32(e) & 0xFFFFFF);
        const size_t length = std::strlen(name);
        if (length > 4 && !strcasecmp(name + length - 4, ".dol") && get32(e + 8) > 0x100) programs.push_back(get32(e + 4));
    }
    std::vector<Site> sites;
    for (const u32 program : programs)
        if (!find_sites(read_any, program, sites)) return fail(why, "one of its programs could not be read");
    if (sites.empty()) return fail(why, "where it reads the disc was not found: its mods cannot be applied");
    resident->sites_count = std::min<u32>((u32)sites.size(), kSites);
    for (u32 i = 0; i < resident->sites_count; i++) resident->sites[i] = sites[i];
    return true;
}

bool read(void* to, u32 len, u32 word) {
    if (word < kVirtualWord) {
        if (!drive_->command(0x71, len, word, to, len)) return false;
    } else if (!read_any(word, (u8*)to, len)) return false;
    apply(word, len, (u8*)to);
    return true;
}

bool finish(const char*& why) {
    // The code's place: behind the table, which the loader put where 0x80000038 says.
    const u32 table_at = *(volatile u32*)0x80000038, code = (table_at + resident->boot[1] * 4 + 31) & ~31u;
    // 0x8000003C: the room the loader left for the table, which is what keeps the game off the code.
    if (table_at < 0x80004000 || code > 0x81800000 - kCodeRoom || table_at + *(volatile u32*)0x8000003C < code + kCodeRoom)
        return fail(why, "there is no room in memory for what stays with it");
    resident->code = code;
    // The changes to the program in memory.
    const u32 files = get32(order_ + 8), memories = get32(order_ + 12);
    u32 at = 16;
    for (u32 i = 0; i < files && at + 4 <= order_size_; i++) at += get32(order_ + at);
    for (u32 i = 0; i < memories && at + 24 <= order_size_; i++) {
        const u8* e = order_ + at;
        const u32 bytes = get32(e), flags = get32(e + 4), align = get32(e + 12), len = get32(e + 16), had = get32(e + 20);
        u32 where = get32(e + 8) | 0x80000000;
        at += bytes;
        if (at > order_size_ || !len || 24ull + len + had > bytes) continue;
        const u8* value = e + 24;
        const u8* original = value + len;
        // Not over the system's own words, nor the code that stays, nor this program.
        auto ours = [code](u32 from, u32 n) { return from >= kModLow && from < 0x81330000 && n <= 0x81330000 - from && (from + n <= code || from >= code + kCodeRoom); };
        if (flags & kSearch) {
            if (!had) continue;
            const u32 step = align ? align : 1;
            for (u32 a = 0x80004000; a + had <= 0x81200000; a += step)
                if (!std::memcmp((const void*)a, original, had)) { if (ours(a, len)) { std::memcpy((void*)a, value, len); DCFlushRange((void*)a, len); ICInvalidateRange((void*)a, len); } break; }
            continue;
        }
        if (!ours(where, std::max(len, had)) || (had && std::memcmp((const void*)where, original, had))) continue;
        std::memcpy((void*)where, value, len);
        DCFlushRange((void*)where, len);
        ICInvalidateRange((void*)where, len);
    }
    if (!prepare_trials(why)) return false;
    if (!d2x_) __io_wiisd.shutdown();                 // the part that stays starts it for itself
    DCFlushRange(resident, (u32)(*(volatile u32*)0x80003128) - (u32)resident);
    if (resident_bin_size > kCodeRoom - 4) return fail(why, "the part that stays with it could not be set up");
    std::memcpy((void*)code, resident_bin, resident_bin_size);
    *(Resident**)(code + kCodeRoom - 4) = resident;
    DCFlushRange((void*)code, kCodeRoom);
    ICInvalidateRange((void*)code, kCodeRoom);
    // The read routines loaded so far are turned to it. Those loaded later, it turns itself.
    for (u32 i = 0; i < resident->sites_count; i++) {
        u32* p = (u32*)resident->sites[i].addr;
        if (!p || *p != resident->sites[i].word) continue;
        *p = 0x48000001u | ((code - (u32)p) & 0x03FFFFFC);
        DCFlushRange(p, 4);
        ICInvalidateRange(p, 4);
    }
    *(volatile u32*)0x80003128 = resident->floor;     // the second memory ends below what stays
    DCFlushRange((void*)0x80003128, 4);
    return try_resident(why);
}

}  // namespace patch
