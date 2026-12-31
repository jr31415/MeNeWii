// The part of the patcher that stays in memory with the game (see patch.h). Each program on the disc
// has its call of DVDLowRead's request turned to hook() as it is loaded. A read of the disc proper is
// passed on, and what comes back patched; a read of the virtual space is put together from the SD
// card, the disc and memory, and answered as the drive would answer it.
//
// It runs inside the game, from interrupts: nothing here may wait. Each step asks the IOS for one
// thing, through the program's own library, and goes on when the answer comes. Built by itself, with
// no library and no data of its own (resident.ld), and fitted by the booter to where it puts it.
//
// The SD card: for a game whose image is on the card, through /dev/sdio/sdhc, the device d2x reads
// that image from itself, so the two cannot upset each other. The booter opens it, as d2x opens it for
// no one once a partition is open, and it is never closed: closing it would stop the card for d2x too.
// Otherwise through the console's slot, which is opened once and left open, as libogc does: opening it
// for each read made reading very slow on a console. as its sdio driver is spoken to by d2x's own code (cios-lib/sdio.c, by Waninkoko and the d2x developers) and by libogc, whose way
// of starting a card is followed here step for step: the IOS many games run under cannot start an SDHC
// card by itself, and then it has to be done through the slot's own registers.
#include "resident.h"

using namespace patch;

extern "C" int hook(int fd, int cmd, void* in, int in_len, void* out, int out_len, Callback cb, void* context);

// The compiler's own calls: there is no library here to answer them.
extern "C" void* memset(void* to, int value, __SIZE_TYPE__ n) {
    for (u8* p = (u8*)to; n; n--) *p++ = (u8)value;
    return to;
}

namespace {

// Named apart from the segments' kinds (patch.h), which would otherwise be hidden by them.
enum State : u32 {
    kIdle, kPassing, kStarting, kFromDisc, kOpening, kReset, kStatus, kRestart, kReopening, kStep, kRead,
    kDeselect, kClose, kRest
};
constexpr u32 kSectorsAtOnce = 64;
constexpr u32 kPatience = 2 * 60750000;               // two seconds of the time base, to start a card in

// A step of starting the card. kPut: a register (a, b bytes) is set to v. kClear, kSet: it is read until
// the bits v are clear, or set. kSend, kToCard: command a, of kind and answer b, with argument v (and the
// card's address), whose answer is checked as c says.
enum Op : u8 { kPut, kClear, kSet, kSend, kToCard, kWide, kClockOn };
enum Check : u8 { kNothing, kEcho, kAwake, kAddress, kAnyway };     // kAnyway: a refusal is passed over
struct Step { u8 op, a, b, c; u32 v; };
constexpr u8 kind(u32 type, u32 answer) { return (u8)(type | answer << 4); }
constexpr Step kSteps[] = {
    // For a card the IOS has not started: the slot is reset and powered, and the card asked who it is.
    {kPut, 0x2F, 1, 0, 7}, {kClear, 0x2F, 1, 0, 7}, {kPut, 0x34, 4, kAnyway, 0x13F00C3}, {kPut, 0x38, 4, kAnyway, 0x13F00C3},
    {kPut, 0x29, 1, 0, 0x0E}, {kPut, 0x29, 1, 0, 0x0F}, {kPut, 0x2C, 2, 0, 0}, {kPut, 0x2C, 2, 0, 0x101},
    {kSet, 0x2C, 2, 0, 2}, {kPut, 0x2C, 2, 0, 0x107}, {kPut, 0x2E, 1, 0, 0x0E},
    {kSend, 0, kind(0, 0), kNothing, 0}, {kSend, 8, kind(0, 7), kEcho, 0x1AA},
    {kSend, 55, kind(3, 1), kNothing, 0}, {kSend, 41, kind(0, 4), kAwake, 0x40300000},
    {kSend, 2, kind(0, 3), kNothing, 0}, {kSend, 3, kind(0, 6), kAddress, 0},
    // For any card: chosen, its blocks 512 bytes, four wires to it, the clock on.
    {kToCard, 7, kind(3, 2), kNothing, 0}, {kSend, 16, kind(3, 1), kNothing, 512},
    {kToCard, 55, kind(3, 1), kNothing, 0}, {kSend, 6, kind(3, 1), kNothing, 2}, {kWide, 0, 0, 0, 0}, {kClockOn, 0, 0, 0, 0},
};
constexpr u32 kChoose = 17, kStepsEnd = sizeof kSteps / sizeof kSteps[0];
static_assert(kSteps[kChoose].op == kToCard && kSteps[kChoose].a == 7, "where choosing the card begins");

int on_reply(int result, void* context);
void advance(Resident* r);
void run(Resident* r);

// The address something of this code's has where it is now, worked out from where it is running: the
// code may name no address of its own any other way.
#define HERE(thing) ({ u32 at_; asm("bcl 20,31,1f\n1: mflr %0\naddis %0,%0,(%1-1b)@ha\naddi %0,%0,(%1-1b)@l" : "=b"(at_) : "s"(thing) : "lr"); at_; })
inline Callback replied() { return (Callback)HERE(&on_reply); }
inline const Step* steps() { return (const Step*)HERE(&kSteps[0]); }
inline Resident* self() { return *(Resident**)(HERE(&hook) + kCodeRoom - 4); }

#define LINES(op, from, n) for (u32 a = (u32)(from) & ~31u; a < (u32)(from) + (n); a += 32) asm volatile(op " 0,%0" ::"r"(a) : "memory")
inline void flush(const void* p, u32 n) { LINES("dcbf", p, n); asm volatile("sync"); }
inline void drop(const void* p, u32 n) { LINES("dcbi", p, n); asm volatile("sync"); }

void copy(u8* to, const u8* from, u32 n) {
    if (!(((u32)to | (u32)from) & 3))
        for (; n >= 4; n -= 4, to += 4, from += 4) *(u32*)to = *(const u32*)from;
    for (; n; n--) *to++ = *from++;
}
void zero(u8* p, u32 n) { for (; n; n--) *p++ = 0; }

// The words that change on the way past: where the file table is, and the calls of the read routine.
void apply(Resident* r, u32 word, u32 len, u8* out, bool real) {
    const u32 words = len / 4;
    if (word < kVirtualWord)
        for (u32 k = 0; k < 3; k++) {
            const u32 d = kBootWord + k - word;
            if (kBootWord + k >= word && d < words) {
                u32* p = (u32*)out + d;
                *p = r->boot[k];
                flush(p, 4);
            }
        }
    for (u32 i = 0; i < r->sites_count; i++) {
        Site& s = r->sites[i];
        if (s.at < word || s.at - word >= words) continue;
        u32* p = (u32*)out + (s.at - word);
        if (real) drop(p, 4);                         // as the drive wrote it, not as the cache had it
        if (*p != s.word) continue;
        r->known = r->ready = 0;                      // a new program: the IOS may have been restarted for it,
        if (!r->cios) r->sd = -1;                     // and our open file gone with the old one
        *p = 0x48000001u | ((r->code - (u32)p) & 0x03FFFFFC);      // bl hook
        flush(p, 4);
        asm volatile("icbi 0,%0; sync; isync" ::"r"(p) : "memory");
        for (u32 j = 0; j < r->sites_count; j++)
            if (r->sites[j].addr == (u32)p) r->sites[j].addr = 0;
        s.addr = (u32)p;
    }
}

bool concerns(const Resident* r, u32 word, u32 len) {
    const u32 words = len / 4;
    if (word < kBootWord + 3 && word + words > kBootWord) return true;
    for (u32 i = 0; i < r->sites_count; i++)
        if (r->sites[i].at >= word && r->sites[i].at - word < words) return true;
    return false;
}

const Site& site(const Resident* r) { return r->sites[r->site]; }

void complete(Resident* r) {
    if (!r->failed) {
        flush(r->out, r->len);
        apply(r, r->word, r->len, r->out, false);
    }
    r->state = kIdle;
    r->cb(r->failed ? 2 : 1, r->context);             // 2: the drive's "error"
}

// An answer that will not come: the request could not even be made.
void sent(Resident* r, int result) {
    if (result < 0) on_reply(result, r);
}

void ioctl(Resident* r, u32 state, int fd, int command, void* in, u32 in_len, void* out, u32 out_len) {
    r->state = state;
    if (in_len) flush(in, in_len);
    if (out_len) drop(out, out_len);
    sent(r, ((IoctlAsync)site(r).io)(fd, command, in, (int)in_len, out, (int)out_len, replied(), r));
}

void ioctlv(Resident* r, u32 state, int command, int in, int io) {
    r->state = state;
    sent(r, ((IoctlvAsync)site(r).ioctlv)(r->sd, command, in, io, r->vec, replied(), r));
}

// ---- The SD card.

inline u32 now() { u32 t; asm volatile("mftb %0" : "=r"(t)); return t; }

constexpr char kSlot[] = "/dev/sdio/slot0";

void open_sd(Resident* r, u32 state) {
    const char* path = (const char*)HERE(&kSlot[0]);
    u32 i = 0;
    do r->path[i] = path[i];
    while (path[i++]);
    flush(r->path, sizeof r->path);
    r->ready = 0;
    r->state = state;
    sent(r, ((OpenAsync)site(r).open)(r->path, 1, replied(), r));
}

void close_fd(Resident* r, u32 state) {
    r->state = state;
    sent(r, ((CloseAsync)site(r).close)(r->sd, replied(), r));
}

// A command to the card with no data.
void command(Resident* r, u32 state, u32 number, u32 type, u32 answer, u32 arg) {
    const u32 words[9] = {number, type, answer, arg, 0, 0, 0, 0, 0};
    for (u32 i = 0; i < 9; i++) r->in[i] = words[i];
    if (!r->sdhc) { ioctl(r, state, r->sd, 0x07, r->in, 36, r->reply, 16); return; }
    flush(r->in, 36);
    drop(r->reply, 16);
    r->vec[0] = {r->in, 36};
    r->vec[1] = {r->bounce, 0};
    r->vec[2] = {r->reply, 16};
    ioctlv(r, state, 0x07, 2, 1);
}

// A register of the slot, written (request 1) or read (request 2).
void host_register(Resident* r, int request, u32 reg, u32 size, u32 value) {
    for (u32 i = 0; i < 6; i++) r->in[i] = 0;
    r->in[0] = reg;
    r->in[3] = size;
    r->in[4] = value;
    const bool read = request == 2;
    ioctl(r, kStep, r->sd, request, r->in, 24, read ? r->value : nullptr, read ? 4 : 0);
}

// The next step of starting the card, or, when there are no more, on with the read.
void run(Resident* r) {
    if (r->step >= r->last) {
        r->known = r->ready = 1;
        advance(r);
        return;
    }
    const Step& s = steps()[r->step];
    if (s.op == kPut) host_register(r, 1, s.a, s.b, s.v);
    else if (s.op == kClear || s.op == kSet) host_register(r, 2, s.a, s.b, 0);
    else if (s.op == kWide) {                         // read, then written back with one bit more
        if (r->widening) host_register(r, 1, 0x28, 1, (r->value[0] & 0xFF) | 2);
        else host_register(r, 2, 0x28, 1, 0);
    } else if (s.op == kClockOn) {
        r->in[0] = 1;
        ioctl(r, kStep, r->sd, 0x06, r->in, 4, nullptr, 0);
    } else command(r, kStep, s.a, s.b & 15, s.b >> 4, s.op == kToCard ? s.v | r->rca : s.v);
}

void read_sectors(Resident* r, u32 sector, u32 n, u8* to) {
    drop(to, n * 512);
    if (r->cios) {
        r->value[0] = sector;
        r->count[0] = n;
        flush(r->value, 4);
        flush(r->count, 4);
        r->vec[0] = {r->value, 4};
        r->vec[1] = {r->count, 4};
        r->vec[2] = {to, n * 512};
        ioctlv(r, kRead, 0x02, 2, 1);
        return;
    }
    const u32 words[9] = {0x12, 3, 1, r->sdhc ? sector : sector * 512, n, 512, (u32)to, 1, 0};     // READ_MULTIPLE_BLOCK
    for (u32 i = 0; i < 9; i++) r->in[i] = words[i];
    flush(r->in, 36);
    drop(r->reply, 16);
    r->vec[0] = {r->in, 36};
    r->vec[1] = {to, n * 512};
    r->vec[2] = {r->reply, 16};
    ioctlv(r, kRead, 0x07, 2, 1);
}

// The card as it stands, opened: chosen if it was started before, or else started.
void take_up(Resident* r) {
    r->widening = 0;
    r->since = now();
    if (r->known) {                                   // only to be chosen
        r->step = kChoose;
        r->last = kChoose + 1;
        run(r);
    } else {
        r->sdhc = 0;
        ioctl(r, kReset, r->sd, 0x04, nullptr, 0, r->reply, 4);
    }
}

void close_sd(Resident* r) {
    if (r->ready) {
        r->ready = 0;
        command(r, kDeselect, 7, 3, 2, 0);
        return;
    }
    r->ready = 0;
    close_fd(r, kClose);
}

// Something the card was asked failed: once over from the beginning, then the read fails.
void recover(Resident* r) {
    r->wrong_at = r->state == kStep ? 100 + r->step : r->state;
    r->wrong_result = r->result;
    r->restarts++;
    if (r->retried) r->failed = 1;
    r->retried = 1;
    r->known = 0;
    r->ready = 0;
    if (r->cios) {                                    // the booter's open file: only asked again
        if (r->failed) complete(r);
        else advance(r);
        return;
    }
    if (r->state == kClose || r->state == kOpening || r->state == kReopening || r->sd < 0) {
        r->sd = -1;
        if (r->failed) complete(r);
        else advance(r);
        return;
    }
    close_sd(r);
}

// A step was done: was it what it should have been, and what is next.
void stepped(Resident* r) {
    const Step& s = steps()[r->step];
    const bool late = now() - r->since > kPatience;
    if (s.op == kClear || s.op == kSet) {
        if ((r->value[0] & s.v) != (s.op == kSet ? s.v : 0)) {
            if (late) recover(r);
            else run(r);                              // asked again
            return;
        }
    } else if (s.op == kWide && !r->widening) {
        r->widening = 1;
        run(r);
        return;
    } else if (s.c == kEcho && (r->reply[0] & 0xFF) != 0xAA) {
        recover(r);
        return;
    } else if (s.c == kAwake) {
        if (!(r->reply[0] >> 31)) {                   // still waking up: the two commands again
            if (late) recover(r);
            else { r->step--; run(r); }
            return;
        }
        r->sdhc = r->reply[0] >> 30 & 1;
    } else if (s.c == kAddress) r->rca = r->reply[0] & 0xFFFF0000;
    r->widening = 0;
    r->step++;
    run(r);
}

// ---- Putting a read of the virtual space together.

// Reads from the disc: `n` bytes (made up to 32) at a word of it.
void read_disc(Resident* r, u32 word, u32 n, u8* to) {
    r->block[0] = 0x71u << 24;
    r->block[1] = n;
    r->block[2] = word;
    drop(to, n);
    ioctl(r, kFromDisc, r->di, 0x71, r->block, 32, to, n);
}

void advance(Resident* r) {
    while (r->pos < r->end && !r->failed) {
        u32 low = 0, high = r->segments_count;        // the first segment that ends past pos
        while (low < high) {
            const u32 middle = (low + high) / 2;
            if (r->segments[middle].at + r->segments[middle].len <= r->pos) low = middle + 1;
            else high = middle;
        }
        const Segment* s = low < r->segments_count ? r->segments + low : nullptr;
        u8* to = r->out + (r->len - (r->end - r->pos));
        u32 n = r->end - r->pos;
        if (!s || s->at > r->pos) {                   // between files
            if (s && s->at - r->pos < n) n = s->at - r->pos;
            zero(to, n);
            r->pos += n;
            continue;
        }
        if (s->at + s->len - r->pos < n) n = s->at + s->len - r->pos;
        const u32 off = r->pos - s->at;
        if (s->kind == kMem) copy(to, (const u8*)s->a + off, n);
        else if (s->kind == kDisc) {
            const u32 at = s->b + off, odd = at & 3, word = s->a + at / 4;
            r->bounced = odd || (n & 31) || ((u32)to & 31);
            if (r->bounced) {
                r->chunk = n < kBounce - 64 ? n : kBounce - 64;
                r->skip = odd;
                read_disc(r, word, (r->chunk + odd + 31) & ~31u, r->bounce);
            } else {
                r->chunk = n;
                read_disc(r, word, n, to);
            }
            return;
        } else if (s->kind == kSd) {
            const u32 at = s->b + off, odd = at & 511;
            u32 sector = at / 512, run = s->a;
            while (sector >= r->runs[run].count) sector -= r->runs[run++].count;
            const u32 left = r->runs[run].count - sector;
            if (r->runs[run].sector == kNowhere) {
                u32 m = left * 512 - odd;
                if (m > n) m = n;
                zero(to, m);
                r->pos += m;
                continue;
            }
            if (r->sd < 0) { open_sd(r, kOpening); return; }
            if (!r->cios && !r->ready) { take_up(r); return; }
            r->bounced = odd || n < 512 || ((u32)to & 31);
            u32 count = r->bounced ? (odd + n + 511) / 512 : n / 512;
            if (count > left) count = left;
            if (count > (r->bounced ? kBounce / 512 : kSectorsAtOnce)) count = r->bounced ? kBounce / 512 : kSectorsAtOnce;
            r->chunk = count * 512 - odd;
            if (r->chunk > n) r->chunk = n;
            r->skip = odd;
            read_sectors(r, r->runs[run].sector + sector, count, r->bounced ? r->bounce : to);
            return;
        } else zero(to, n);
        r->pos += n;
    }
    if (r->ready) {                                   // let go of, so the program can use the card itself
        r->ready = 0;
        command(r, kRest, 7, 3, 2, 0);
    } else complete(r);
}

void arrived(Resident* r) {                           // a piece that was read is put in its place
    u8* to = r->out + (r->len - (r->end - r->pos));
    if (r->bounced) {
        drop(r->bounce, kBounce);
        copy(to, r->bounce + r->skip, r->chunk);
        flush(to, r->chunk);
    } else drop(to, r->chunk);
    r->pos += r->chunk;
    advance(r);
}

int on_reply(int result, void* context) {
    Resident* r = (Resident*)context;
    const u32 state = r->state;
    r->result = result;
    drop(r->reply, sizeof r->reply);
    drop(r->value, sizeof r->value);
    if (state == kPassing) {                          // the disc proper
        if (result == 1) apply(r, r->word, r->len, r->out, true);
        r->state = kIdle;
        r->cb(result, r->context);
    } else if (state == kStarting) advance(r);
    else if (state == kFromDisc) {
        if (result != 1) { r->failed = 1; r->wrong_at = state; advance(r); }
        else arrived(r);
    } else if (state == kOpening) {
        if (result < 0) recover(r);
        else {
            r->sd = result;
            take_up(r);
        }
    } else if (state == kClose) {
        r->sd = -1;
        if (r->failed) complete(r);
        else advance(r);
    } else if (state == kDeselect) close_fd(r, kClose);
    else if (state == kRest) complete(r);             // no card answers being let go of
    else if (state == kRestart) open_sd(r, kReopening);
    else if (state == kReset) {
        // A refusal is not the end of it (libogc goes on too): an IOS from before SDHC refuses such a card.
        r->rca = result < 0 ? 0 : r->reply[0] & 0xFFFF0000;
        ioctl(r, kStatus, r->sd, 0x0B, nullptr, 0, r->reply, 4);
    } else if ((result < 0 && !(state == kStep && steps()[r->step].c == kAnyway)) || (state == kRead && r->cios && result))
        recover(r);                                   // d2x answers 1 for a read that failed
    else if (state == kReopening) {                   // afresh, to start the card through the registers
        r->sd = result;
        r->sdhc = 1;
        r->since = now();
        r->step = 0;
        r->last = kStepsEnd;
        run(r);
    } else if (state == kStatus) {
        const u32 status = r->reply[0];
        if (!(status & 1)) recover(r);                // no card
        // The IOS has not started it, or has not said where it is, or that was tried and did not do.
        else if (!(status & 0x10000) || !r->rca || r->retried) close_fd(r, kRestart);
        else {
            r->sdhc = status >> 20 & 1;
            r->step = kChoose;
            r->last = kStepsEnd;
            run(r);
        }
    } else if (state == kStep) stepped(r);
    else if (state == kRead) arrived(r);
    return 0;
}

}  // namespace

// Stands where a program called IOS_IoctlAsync for a read, with the same words. It must be first in
// what is built.
extern "C" __attribute__((section(".text.hook"))) int hook(int fd, int cmd, void* in, int in_len, void* out, int out_len, Callback cb, void* context) {
    Resident* r = self();
    const u32 from = (u32)__builtin_return_address(0) - 4;
    for (u32 i = 0; i < r->sites_count; i++)
        if (r->sites[i].addr == from) r->site = i;
    // The program now loading may have the second memory's end put back where the IOS has it.
    volatile u32* end = (volatile u32*)0x80003128;
    if (*end > r->floor) { *end = r->floor; flush((const void*)end, 4); }
    const u32 len = ((const u32*)in)[1], word = ((const u32*)in)[2];
    const IoctlAsync real = (IoctlAsync)site(r).io;
    if (word < kVirtualWord && !concerns(r, word, len)) return real(fd, cmd, in, in_len, out, out_len, cb, context);
    r->cb = cb;
    r->context = context;
    r->out = (u8*)out;
    r->word = word;
    r->len = len;
    if (word < kVirtualWord) {
        r->state = kPassing;
        return real(fd, cmd, in, in_len, out, out_len, replied(), r);
    }
    r->pos = (word - kVirtualWord) * 4;
    r->end = r->pos + len;
    r->di = fd;
    r->failed = r->retried = 0;
    // The answer must not come before this returns: the drive is asked something that takes no time.
    r->state = kStarting;
    r->block[0] = 0x88u << 24;                        // is there a disc
    r->block[1] = r->block[2] = 0;
    flush(r->block, 32);
    drop(r->reply, 32);
    return real(fd, 0x88, r->block, 32, r->reply, 32, replied(), r);
}
