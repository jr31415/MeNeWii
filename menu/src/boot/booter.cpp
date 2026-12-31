// Starts the Wii game in the drive. A program of its own, linked high up in memory where the Wii
// Menu itself lives, because a game loads itself over everything below. MeNeWii puts it there and
// jumps to it. It needs nothing from MeNeWii but the console's own settings.
//
// The order is the Wii Menu's: the IOS the game was made for, the disc again under it, the game's
// partition, and then the disc's own apploader says what to load where.
#include <gccore.h>
#include <ogc/conf.h>
#include <ogc/es.h>
#include <ogc/isfs.h>
#include <ogc/machine/processor.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>

#include "backup.h"
#include "di.h"
#include "patcher.h"

namespace {

di::Drive drive;                                      // the drive writes into these itself
alignas(32) u8 tmd_bytes[di::kTmdBytes];
alignas(32) backup::Order order;                      // the menu's, if the game is a backup
u8 disc_id[32];                                       // the disc's first bytes, kept
alignas(32) u8 buf[0x2000];
const char* starting = "disc";                        // what fail() says could not be started
alignas(32) char words[backup::kMostArgs];              // a program is started with these

constexpr u32 kApploader = 0x81200000, kApploaderRoom = 0x100000;

typedef void (*Report)(const char*, ...);
typedef void (*Init)(Report);
typedef int (*Next)(void** to, int* len, int* at);
typedef void* (*Finish)();
typedef void (*Apploader)(Init*, Next*, Finish*);

void report(const char*, ...) {}

volatile u32& low(u32 at) { return *(volatile u32*)(0x80000000 + at); }

// A screen of words.
void say(const char* format, const char* a, const char* b) {
    VIDEO_Init();
    GXRModeObj* m = VIDEO_GetPreferredMode(nullptr);
    void* screen = MEM_K0_TO_K1(SYS_AllocateFramebuffer(m));
    CON_Init(screen, 40, 40, m->fbWidth - 80, m->xfbHeight - 80, m->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(m);
    VIDEO_SetNextFramebuffer(screen);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    std::printf(format, a, b);
}

// Says what went wrong for a few seconds, then goes back to the menu.
[[noreturn]] void fail(const char* what) {
    say("\n\n  The %s could not be started:\n  %s.\n", starting, what);
    sleep(6);
    SYS_ResetSystem(SYS_RETURNTOMENU, 0, 0);
    for (;;) {}
}
void need(bool ok, const char* what) { if (!ok) fail(what); }

bool is_backup() { return order.magic == backup::kMagic; }

// Tells d2x where the image is: from then on the drive is that.
void hand_over() {
    const u32 bytes = 12 + order.list.num * (u32)sizeof(backup::Run);
    order.list.room = order.list.num;
    DCFlushRange(&order.list, bytes);
    drive.command(0xF9, order.device, (u32)&order.list, nullptr, 0, bytes);
}

// Games that restart IOS to their own would lose the cIOS with it: d2x is asked to let them not.
void hold_ios(u32 wanted) {
    alignas(32) static char path[32] = "/dev/es";
    alignas(32) static u32 mode[8], ios[8];
    alignas(32) static ioctlv vec[2];
    const s32 es = IOS_Open(path, 0);
    if (es < 0) return;
    mode[0] = 2;
    ios[0] = wanted;
    DCFlushRange(mode, sizeof mode);
    DCFlushRange(ios, sizeof ios);
    vec[0] = {mode, 4};
    vec[1] = {ios, 4};
    IOS_Ioctlv(es, 0xA0, 2, 0, vec);
    IOS_Close(es);
}

// Spins the disc up and reads its first bytes into buf.
void open_disc() {
    need(drive.open(), "the disc drive could not be opened");
    if (is_backup()) hand_over();
    bool got = false;
    for (int tries = 0; tries < 3 && !got; tries++) {
        if (tries) usleep(300000);
        got = drive.reset() && drive.read_id(buf);
    }
    need(got && di::word(buf + 0x18) == di::kWiiMagic, is_backup() ? "the custom IOS could not read it from the card or drive" : "it could not be read");
}

// The television picture for the disc's part of the world. The game sets its own, later.
GXRModeObj* picture(bool pal, u32& tv) {
    const bool progressive = CONF_GetProgressiveScan() > 0 && VIDEO_HaveComponentCable();
    if (pal && CONF_GetEuRGB60() > 0) { tv = VI_EURGB60; return progressive ? &TVEurgb60Hz480Prog : &TVEurgb60Hz480IntDf; }
    if (pal) { tv = VI_PAL; return &TVPal528IntDf; }
    if (CONF_GetVideo() == CONF_VIDEO_MPAL) { tv = VI_MPAL; return &TVMpal480IntDf; }
    tv = VI_NTSC;
    return progressive ? &TVNtsc480Prog : &TVNtsc480IntDf;
}

// What a game expects to find at the bottom of memory: what the Wii Menu leaves there, measured.
void set_low_memory(u32 tv) {
    low(0x20) = 0;                                    // the two words the GameCube used for how it started
    low(0x24) = 0;
    low(0x28) = 0x01800000;                           // 24 MB of main memory
    low(0x30) = 0;                                    // where the game's memory may begin
    low(0xCC) = tv;
    low(0xF0) = 0x01800000;
    low(0xF8) = 0x0E7BE2C0;                           // bus and processor clocks
    low(0xFC) = 0x2B73A840;
    DCFlushRange((void*)0x80000000, 0x100);
}

// A program in place of a game: its parts are put where it says, under the IOS MeNeWii ran under (with
// the same access to the hardware), and it is entered. The menu checked that the parts fit.
// What an installed channel expects to find, for one started from its unpacked copy.
struct Channel { u32 tv, ios, code; };

[[noreturn]] void run_program(const u8* dol, u32 h_size, u32 args, const Channel* channel = nullptr) {
    struct Head { u32 from[18], to[18], len[18], bss, bss_len, entry; };
    Head h;
    std::memcpy(&h, dol, sizeof h);
    SYS_ResetSystem(SYS_SHUTDOWN, 0, 0);
    u32 level;
    _CPU_ISR_Disable(level);
    (void)level;
    // What is to be noughts first: some of the program's own parts may lie within it.
    if (h.bss >= 0x80003400 && h.bss < 0x81330000) {
        const u32 n = h.bss_len < 0x81330000 - h.bss ? h.bss_len : 0x81330000 - h.bss;
        std::memset((void*)h.bss, 0, n);
        DCFlushRange((void*)h.bss, n);
    }
    for (int i = 0; i < 18; i++) {
        if (!h.len[i]) continue;
        std::memcpy((void*)h.to[i], dol + h.from[i], h.len[i]);
        DCFlushRange((void*)h.to[i], h.len[i]);
        ICInvalidateRange((void*)h.to[i], h.len[i]);
    }
    // Words for it, as the Homebrew Channel passes them: a program built to take them has a mark after
    // its first instruction, and room behind that for where they are.
    u32* mark = (u32*)(h.entry + 4);
    if (args && args <= sizeof words && *mark == 0x5F617267) {
        std::memcpy(words, dol + h_size, args);
        DCFlushRange(words, sizeof words);
        mark[1] = 0x5F617267;
        mark[2] = (u32)words;
        mark[3] = args;
        DCFlushRange(mark, 16);
    }
    if (channel) {                                    // after the shutdown, which wipes some of these
        set_low_memory(channel->tv);
        low(0) = channel->code;                       // the channel's four letters, where a disc's name goes
        low(4) = 0;
        low(0x34) = 0;                                // the program finds where its memory ends itself
        std::memset((void*)0x817FE000, 0, 0x2000);
        low(0xF4) = 0x817FE000;
        low(0x3140) = channel->ios << 16 | 0xFFFF;    // the IOS it expects to be running
        low(0x3180) = channel->code;
        low(0x3188) = low(0x3140);
        DCFlushRange((void*)0x817FE000, 0x2000);
        DCFlushRange((void*)0x80000000, 0x100);
        DCFlushRange((void*)0x80003140, 0x60);
    }
    ((void (*)())h.entry)();
    for (;;) {}
}

// A Virtual Console or WiiWare channel, unpacked on the SD card (backups.h). d2x serves that folder
// in the place of the channels' part of the console's memory, so nothing of the channel's is written to
// the console. Partly: the system's own files are still the console's. (How d2x is asked was read in
// its source and in USB Loader GX's; see the README.)
[[noreturn]] void run_channel(const u8* dol, u32 size, u32 slot, u32 high, u32 low_word) {
    constexpr const char* kFolder = "/menewii/nand";
    constexpr u32 kSdHc = 1;                          // d2x's mode: from the SD card, the rest the console's
    starting = "channel";
    need(IOS_ReloadIOS((int)slot) >= 0, "the custom IOS is not installed");
    alignas(32) static char name[64];
    alignas(32) static u32 first[8], mode[8];
    alignas(32) static char folder[32];
    alignas(32) static ioctlv vec[2];

    // The card, taken up by the IOS itself.
    std::strcpy(name, "fat");
    s32 fd = IOS_Open(name, 0);
    need(fd >= 0, "the custom IOS cannot serve files (it is not d2x)");
    first[0] = 0;                                     // the first partition
    DCFlushRange(first, sizeof first);
    vec[0] = {first, 4};
    const bool numbered = IOS_GetRevision() >= 21 && IOS_GetRevision() != 65280;
    need(IOS_Ioctlv(fd, 0xF0, numbered ? 1 : 0, 0, vec) >= 0, "the custom IOS could not read the SD card");
    IOS_Close(fd);

    std::strcpy(name, "/dev/fs");
    fd = IOS_Open(name, 0);
    need(fd >= 0, "the file system could not be opened");
    mode[0] = kSdHc;
    std::memset(folder, 0, sizeof folder);
    std::strcpy(folder, kFolder);
    DCFlushRange(mode, sizeof mode);
    DCFlushRange(folder, sizeof folder);
    vec[0] = {mode, 4};
    vec[1] = {folder, sizeof folder};
    need(IOS_Ioctlv(fd, 100, 2, 0, vec) >= 0, "the custom IOS could not stand the card in for the console's memory");
    // Asked back: without this the channel would write to the console's own memory.
    mode[0] = 0;
    std::memset(folder, 0, sizeof folder);
    DCFlushRange(mode, sizeof mode);
    DCFlushRange(folder, sizeof folder);
    vec[0] = {mode, 4};
    vec[1] = {folder, sizeof folder};
    const s32 told = IOS_Ioctlv(fd, 101, 0, 2, vec);
    DCInvalidateRange(mode, sizeof mode);
    DCInvalidateRange(folder, sizeof folder);
    need(told >= 0 && (mode[0] & kSdHc) && !std::strncmp(folder, kFolder, sizeof folder), "the custom IOS did not confirm that the card stands in");
    IOS_Close(fd);

    // The console is told which channel this is, as if it had started it from its own memory.
    alignas(32) static u8 certs[0x1000];
    alignas(32) static u8 ticket[0x2C0];
    static u32 key_id;
    need(ISFS_Initialize() >= 0, "the file system could not be read");
    auto read = [&](const char* path, void* to, u32 room) -> u32 {
        std::strcpy(name, path);
        const s32 file = ISFS_Open(name, ISFS_OPEN_READ);
        if (file < 0) return 0;
        const s32 n = ISFS_Read(file, to, room);
        ISFS_Close(file);
        return n > 0 ? (u32)n : 0;
    };
    char tmd_path[64];
    std::snprintf(tmd_path, sizeof tmd_path, "/title/%08x/%08x/content/title.tmd", (unsigned)high, (unsigned)low_word);
    const u32 tmd_len = read(tmd_path, tmd_bytes, sizeof tmd_bytes);
    need(tmd_len >= 0x1E4 && di::word(tmd_bytes + 0x18C) == high && di::word(tmd_bytes + 0x190) == low_word, "its copy on the SD card could not be read");
    const u32 certs_len = read("/sys/cert.sys", certs, sizeof certs);
    need(certs_len > 0, "the console's certificates could not be read");
    ISFS_Deinitialize();
    // A ticket with nothing in it but what is asked: d2x does not check its signature.
    std::memset(ticket, 0, sizeof ticket);
    *(u32*)ticket = 0x00010001;
    std::strcpy((char*)ticket + 0x140, "Root-CA00000001-XS00000003");
    *(u32*)(ticket + 0x1DC) = high;
    *(u32*)(ticket + 0x1E0) = low_word;
    std::memset(ticket + 0x222, 0xFF, 0x40);          // every content may be read
    DCFlushRange(ticket, sizeof ticket);
    need(ES_Identify((const signed_blob*)certs, certs_len, (const signed_blob*)tmd_bytes, tmd_len, (const signed_blob*)ticket, 0x2A4, &key_id) >= 0, "the console would not take it as that channel");

    Channel channel{0, tmd_bytes[0x18B], low_word};
    const bool pal = CONF_GetRegion() == CONF_REGION_EU;
    GXRModeObj* m = picture(pal, channel.tv);
    VIDEO_Init();
    VIDEO_Configure(m);
    VIDEO_SetBlack(true);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    run_program(dol, size, 0, &channel);
}

}  // namespace

int main() {
    // Taken at once, and cleared, so that a real disc started later is not mistaken for it.
    backup::Order* left = (backup::Order*)backup::kAt;
    DCInvalidateRange(left, sizeof order);
    order.magic = 0;
    if (left->magic == backup::kProgram) {
        const backup::Program* program = (const backup::Program*)left;
        DCInvalidateRange((void*)left, sizeof *program + program->size + backup::kMostArgs);
        left->magic = 0;                              // so that it is run once
        DCFlushRange(left, 32);
        if (program->slot) {
            CONF_Init();
            run_channel((const u8*)(program + 1), program->size, program->slot, program->title_high, program->title_low);
        }
        run_program((const u8*)(program + 1), program->size, program->args);
    }
    if (left->magic == backup::kMagic && left->list.num <= backup::kMostRuns) {
        std::memcpy(&order, left, sizeof order);
        left->magic = 0;
        DCFlushRange(left, 32);
    }
    // Mods for the game, if the menu left an order for any: taken up too, into memory of our own.
    u8* mods = nullptr;
    u32 mods_size = 0;
    u8* order_left = (u8*)backup::kAt + patch::kOrderOffset;
    DCInvalidateRange(order_left, 32);
    if (patch::get32(order_left) == patch::kOrderMagic && patch::get32(order_left + 4) <= patch::kOrderMost) {
        mods_size = patch::get32(order_left + 4);
        DCInvalidateRange(order_left, mods_size);
        mods = new u8[mods_size];
        std::memcpy(mods, order_left, mods_size);
        patch::set32(order_left, 0);                  // so that they are applied once
        DCFlushRange(order_left, 32);
    }
    CONF_Init();
    // A backup is played under the cIOS from the start, and stays under it.
    if (is_backup()) need(IOS_ReloadIOS((int)order.slot) >= 0, "the custom IOS is not installed");
    // Mods of a game stored on the card are read through d2x, as the game itself is. (A game on a USB
    // drive leaves the card to the console.)
    const bool card_through_d2x = mods && is_backup() && order.device == backup::kSd;
    if (card_through_d2x) {
        starting = "game with its mods";
        need(patch::take_card(), "the custom IOS would not give the SD card");
        starting = "disc";
    }

    // Which IOS the game was made for: its partition's description (TMD) says.
    open_disc();
    std::memcpy(disc_id, buf, sizeof disc_id);
    need(drive.read_plain(buf, 0x2000, 0x4E000), "it could not be read");
    const bool pal = di::word(buf) == 2;
    const u64 partition = drive.game_partition(buf);
    need(partition && drive.open_partition(partition, tmd_bytes), "its game partition could not be opened");
    const u32 ios = di::word(tmd_bytes + 0x188);
    drive.close_partition();
    if (!is_backup()) {
        drive.close();
        need(IOS_ReloadIOS((int)ios) >= 0, "it needs system software that is not installed");
        // The disc again under that IOS, and this time it stays open for the game.
        open_disc();
    } else {
        std::memcpy(buf, disc_id, sizeof disc_id);
        hold_ios(ios);
    }
    std::memcpy((void*)0x80000000, buf, 0x20);        // the disc's name, where the game looks for it
    DCFlushRange((void*)0x80000000, 0x20);
    need(drive.open_partition(partition, tmd_bytes), "its game partition could not be opened");
    if (mods) {
        const char* why = "";
        starting = "game with its mods";
        need(patch::prepare(drive, mods, mods_size, card_through_d2x, why), why);
        starting = "disc";
    }

    u32 tv;
    GXRModeObj* mode = picture(pal, tv);
    VIDEO_Init();
    VIDEO_Configure(mode);
    VIDEO_SetBlack(true);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    VIDEO_WaitVSync();
    set_low_memory(tv);
    low(0xF4) = 0;                                    // and these two the apploader fills in itself:
    low(0x3188) = 0;                                  // the disc's bi2, and which IOS it expects

    // The apploader: a date, then where it starts, its length and the length of what trails it.
    need(drive.read(buf, 32, 0x2440), "its loader could not be read");
    const u32 entry = di::word(buf + 0x10), len = di::round32(di::word(buf + 0x14) + di::word(buf + 0x18));
    need(len && len <= kApploaderRoom && entry - kApploader < len, "its loader is not one this can run");
    need(drive.read((void*)kApploader, len, 0x2460), "its loader could not be read");
    DCFlushRange((void*)kApploader, len);
    ICInvalidateRange((void*)kApploader, len);
    Init init;
    Next next;
    Finish finish;
    ((Apploader)entry)(&init, &next, &finish);
    init(report);
    void* to;
    int n, at;
    while (next(&to, &n, &at)) {                      // one read at a time; places on the disc are in words
        need(mods ? patch::read(to, (u32)n, (u32)at) : drive.command(0x71, (u32)n, (u32)at, to, (u32)n), "the game could not be read");
        DCFlushRange(to, n);
        ICInvalidateRange(to, n);
    }
    void (*game)() = (void (*)())finish();
    need(game != nullptr, "the game could not be read");
    if (mods) {                                       // memory patches, and what stays with the game
        const char* why = "";
        starting = "game with its mods";
        need(patch::finish(why), why);
        u32 restarts = 0;
        const u32 speed = patch::card_speed(restarts);
        if (speed && (speed < 1000 || restarts)) {    // a game that reads this slowly stutters: said, and on with it
            char numbers[80];
            std::snprintf(numbers, sizeof numbers, "%u KB a second (started over %u times)", (unsigned)speed, (unsigned)restarts);
            say("\n\n  The SD card is reading slowly: %s.\n%s\n", numbers, "");
            sleep(6);
            VIDEO_SetBlack(true);
            VIDEO_Flush();
            VIDEO_WaitVSync();
        }
    }

    drive.close();                                    // the partition stays open: the game reads from it
    u32 keep[64];                                     // shutting down wipes words the apploader set, such
    std::memcpy(keep, (const void*)0x80000000, sizeof keep);     // as where it put the disc's bi2 (0xF4)
    SYS_ResetSystem(SYS_SHUTDOWN, 0, 0);
    u32 level;
    _CPU_ISR_Disable(level);
    (void)level;
    std::memcpy((void*)0x80000000, keep, sizeof keep);
    set_low_memory(tv);
    low(0x3180) = low(0);                             // the disc's name once more, for IOS
    low(0x3184) = 0x80000000;                         // started from a disc
    DCFlushRange((void*)0x80003180, 0x20);
    if (is_backup()) {
        // The game checks that the IOS running is the one it expects (its error 002): it is told so.
        if (!low(0x3188)) low(0x3188) = ios << 16 | 0xFFFF;
        low(0x3140) = low(0x3188);
        DCFlushRange((void*)0x80003140, 0x60);
    }
    *(volatile u32*)0xCD00643C = 0;                   // lets the GameCube controller ports run fast
    game();
    for (;;) {}
}
