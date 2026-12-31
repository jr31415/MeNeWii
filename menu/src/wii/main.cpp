// MeNeWii on the console. Starts from the Homebrew Channel or straight from Priiloader; needs
// no files besides itself: everything it shows is read from the Wii Menu in internal memory.
#include <gccore.h>
#include <malloc.h>
#include <ogc/conf.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/machine/processor.h>
#include <ogc/usb.h>
#include <ogc/usbstorage.h>
#include <ogc/wiilaunch.h>
#include <sdcard/wiisd_io.h>
#include <unistd.h>
#include <wiikeyboard/keyboard.h>
#include <wiiuse/wpad.h>

#include <cstdlib>
#include <ctime>

#include "riivolution.h"
#include "aim.h"
#include "card.h"
#include "cios.h"
#include "../boot/backup.h"
#include "../boot/patch.h"
#include "gc_cards.h"
#include "log.h"
#include "save_store.h"
#include "title_export.h"
#include "title_import.h"
#include "menu_words.h"
#include "report.h"
#include "card_values.h"
#include "disc.h"
#include "dumps.h"
#include "gfx_gx.h"
#include "menu.h"
#include "net.h"
#include "remotes.h"
#include "sound_out.h"

using namespace mnw;

extern "C" const u8 booter_dol[];                     // src/boot, built into this program
extern "C" s32 CONF_Set(const char* name, const void* buffer, u32 length);    // libogc's; its header leaves it out
extern "C" u8* __CONF_Find(const char* name);      // libogc's: where a setting is in its copy of the file

namespace {

volatile bool power_pressed, reset_pressed;

// Lets this program use all of internal memory, and say which title it is (the console signs a save
// copied to a card only for a title): relaxes those two checks in the running IOS. In RAM only, and
// possible because the loader keeps full hardware access (<ahb_access/> in meta.xml). The second
// check's place is the one libruntimeiospatch names.
void open_nand() {
    int files_done = 0, identity_done = 0, user_done = 0;
    const u32 access = *(volatile u32*)0xCD800064;
    if (access == 0xFFFFFFFF) {
        *(volatile u16*)0xCD8B420A = 0;               // lift write protection on IOS memory
        static const u8 files[] = {0x42, 0x8B, 0xD0, 0x01, 0x25, 0x66}, identity[] = {0x28, 0x03, 0xD1, 0x23}, user[] = {0xD1, 0x2A, 0x1C, 0x39};
        // IOS says where its own memory begins.
        u32 from = *(volatile u32*)0x80003134;
        if (from < 0x90000000 || from >= 0x93F00000) from = 0x93400000;
        for (u8* p = (u8*)from; p < (u8*)0x94000000 - sizeof files; p += 2) {
            if (p[0] == files[0] && !std::memcmp(p, files, sizeof files)) p[2] = 0xE0, files_done++;
            else if (p[0] == identity[0] && !std::memcmp(p, identity, sizeof identity)) p[2] = p[3] = 0, identity_done++;
            else if (p[0] == user[0] && !std::memcmp(p, user, sizeof user)) p[0] = 0x46, p[1] = 0xC0, user_done++;
            else continue;
            DCFlushRange((void*)((u32)p & ~31), 64);
        }
    }
    ISFS_Initialize();
    report("IOS%d rev %d, full hardware access %s; patched: files %d, identify %d, user %d", (int)IOS_GetVersion(), (int)IOS_GetRevision(),
           access == 0xFFFFFFFF ? "yes" : "NO", files_done, identity_done, user_done);
}

// Says in the log how the console has its remotes set.
void note_settings(Nand& nand) {
    const Sysconf settings(nand);
    report("remotes: rumble setting %d, speaker volume %d", (int)settings.number("BT.MOT", 1), (int)settings.number("BT.SPKV", 0x58));
}

// Read-only.
struct IsfsNand : Nand {
    static constexpr u32 kChunk = 128 * 1024;
    u8* buf = (u8*)memalign(32, kChunk);
    fstats* st = (fstats*)memalign(32, 64);
    char* path = (char*)memalign(32, 64 + ISFS_MAXPATH);
    mutex_t lock = LWP_MUTEX_NULL;                    // the buffers above are used from two threads
    IsfsNand() { LWP_MutexInit(&lock, false); }
    struct Hold { mutex_t m; Hold(mutex_t m) : m(m) { LWP_MutexLock(m); } ~Hold() { LWP_MutexUnlock(m); } };
    bool set(const std::string& p) { if (p.size() >= ISFS_MAXPATH) return false; std::strcpy(path, p.c_str()); return true; }
    bool read(const std::string& p, Bytes& out, u32 off, u32 len) override {
        Hold hold(lock);
        out.clear();
        if (!set(p)) return false;
        s32 fd = ISFS_Open(path, ISFS_OPEN_READ);
        if (fd < 0) return false;
        bool ok = ISFS_GetFileStats(fd, st) >= 0;
        u32 size = ok ? st->file_length : 0;
        off = std::min(off, size); len = std::min(len, size - off);
        ok = ok && (!off || ISFS_Seek(fd, (s32)off, SEEK_SET) >= 0);
        if (ok) out.resize(len);
        for (u32 at = 0; ok && at < len;) {
            s32 got = ISFS_Read(fd, buf, std::min(len - at, kChunk));
            if (got <= 0) { ok = false; break; }
            std::memcpy(&out[at], buf, got);
            at += got;
        }
        ISFS_Close(fd);
        return ok;
    }
    std::vector<std::uint64_t> titles() override {
        std::vector<std::uint64_t> v;
        u32* num = (u32*)memalign(32, 32);
        *num = 0;
        if (ES_GetNumTitles(num) >= 0 && *num) {
            const u32 n = *num;
            u64* ids = (u64*)memalign(32, (n * sizeof(u64) + 31) & ~31);
            if (ids && ES_GetTitles(ids, n) >= 0) v.assign(ids, ids + n);
            std::free(ids);
        }
        std::free(num);
        return v;
    }
    bool size(const std::string& p, u32& bytes) override {
        Hold hold(lock);
        if (!set(p)) return false;
        const s32 fd = ISFS_Open(path, ISFS_OPEN_READ);
        if (fd < 0) return false;
        const bool ok = ISFS_GetFileStats(fd, st) >= 0;
        if (ok) bytes = st->file_length;
        ISFS_Close(fd);
        return ok;
    }
    void attributes(const std::string& p, u8& perm, u8& attr) override {
        Hold hold(lock);
        u32* v = (u32*)memalign(32, 64);
        u16* group = (u16*)(v + 8);
        u8* b = (u8*)(v + 9);
        if (set(p) && ISFS_GetAttr(path, v, group, b, b + 1, b + 2, b + 3) >= 0) {
            attr = b[0];
            perm = (u8)(b[1] << 4 | b[2] << 2 | b[3]);
        }
        std::free(v);
    }
    std::vector<std::string> list(const std::string& p) override {
        Hold hold(lock);
        std::vector<std::string> v;
        u32* num = (u32*)memalign(32, 32);
        *num = 0;
        if (set(p) && ISFS_ReadDir(path, nullptr, num) >= 0 && *num) {
            u32 n = *num, len = (n * 13 + 31) & ~31;
            char* names = (char*)memalign(32, len);
            std::memset(names, 0, len);
            if (ISFS_ReadDir(path, names, num) >= 0) for (char* c = names; n-- && c < names + len; c += std::strlen(c) + 1) v.push_back(c);
            std::free(names);
        }
        std::free(num);
        return v;
    }
    bool usage(const std::string& p, u32& blocks, u32& inodes) override {
        Hold hold(lock);
        u32* n = (u32*)memalign(32, 64);
        const bool ok = set(p) && ISFS_GetUsage(path, n, n + 8) >= 0;    // one cache line each
        if (ok) blocks += n[0], inodes += n[8];
        std::free(n);
        return ok;
    }
};

// libogc holds the settings file in memory and writes that copy back whenever the remotes are shut
// down, as before a channel starts. So a change goes into the copy, and libogc saves it: it takes
// only settings the file has, in their own size.
bool save_settings(const std::map<std::string, Bytes>& changes) {
    // CONF_Set does not take an eight-byte setting (its type, 6, then the name, then the value).
    const auto fits = [](const std::string& name, size_t size) {
        if (size != 8) return CONF_GetLength(name.c_str()) == (s32)size;
        const u8* e = __CONF_Find(name.c_str());
        return e && *e >> 5 == 6;
    };
    for (const auto& c : changes)                     // all of them, or none
        if (!fits(c.first, c.second.size())) return false;
    bool by_hand = false;
    for (const auto& c : changes) {
        if (c.second.size() == 8) {
            std::memcpy(__CONF_Find(c.first.c_str()) + 1 + c.first.size(), c.second.data(), 8);
            by_hand = true;
        } else if (CONF_Set(c.first.c_str(), c.second.data(), c.second.size()) != (s32)c.second.size()) return false;
    }
    // libogc saves only after CONF_Set, so the language is set to what it already is.
    if (by_hand) {
        u8* e = __CONF_Find("IPL.LNG");
        if (!e) return false;
        const u8 language = e[1 + std::strlen("IPL.LNG")];
        if (CONF_Set("IPL.LNG", &language, 1) != 1) return false;
    }
    return CONF_SaveChanges() >= 0;
}

// Writes over a file of the console's, which must have the size the new contents have.
bool save_file(const std::string& path, const Bytes& data) {
    static char name[ISFS_MAXPATH] __attribute__((aligned(32)));
    static fstats st __attribute__((aligned(32)));
    if (path.size() >= ISFS_MAXPATH || data.empty()) return false;
    std::strcpy(name, path.c_str());
    u8* copy = (u8*)memalign(32, (data.size() + 31) & ~31u);
    if (!copy) return false;
    std::memcpy(copy, data.data(), data.size());
    const s32 fd = ISFS_Open(name, ISFS_OPEN_RW);
    const bool ok = fd >= 0 && ISFS_GetFileStats(fd, &st) >= 0 && st.file_length == data.size() && ISFS_Write(fd, copy, data.size()) == (s32)data.size();
    if (fd >= 0) ISFS_Close(fd);
    std::free(copy);
    return ok;
}

// A file of the console's with these contents, read and written by all, as games expect of play_rec.dat.
bool make_file(const std::string& path, const Bytes& data) {
    static char name[ISFS_MAXPATH] __attribute__((aligned(32)));
    static fstats st __attribute__((aligned(32)));
    if (path.size() >= ISFS_MAXPATH || data.empty()) return false;
    std::strcpy(name, path.c_str());
    s32 fd = ISFS_Open(name, ISFS_OPEN_RW);
    if (fd >= 0 && (ISFS_GetFileStats(fd, &st) < 0 || st.file_length > data.size())) {      // it cannot be cut short
        ISFS_Close(fd);
        ISFS_Delete(name);
        fd = -1;
    }
    if (fd < 0) {
        ISFS_CreateFile(name, 0, ISFS_OPEN_RW, ISFS_OPEN_RW, ISFS_OPEN_RW);
        fd = ISFS_Open(name, ISFS_OPEN_RW);
    }
    if (fd < 0) return false;
    u8* copy = (u8*)memalign(32, (data.size() + 31) & ~31u);
    if (copy) std::memcpy(copy, data.data(), data.size());
    bool ok = copy && ISFS_Write(fd, copy, data.size()) == (s32)data.size();
    ok = ISFS_Close(fd) >= 0 && ok;
    std::free(copy);
    return ok;
}

bool remove_file(const std::string& path) {
    static char name[ISFS_MAXPATH] __attribute__((aligned(32)));
    if (path.size() >= ISFS_MAXPATH) return false;
    std::strcpy(name, path.c_str());
    return ISFS_Delete(name) >= 0;
}

// A title or its program files removed by the console's title manager, as the Wii Menu has it done.
bool es_delete(std::uint64_t title, bool contents_only) {
    return (contents_only ? ES_DeleteTitleContent(title) : ES_DeleteTitle(title)) >= 0;
}

// Writes into a file of the console's, within its size.
bool patch_file(const std::string& path, u32 off, const Bytes& data) {
    static char name[ISFS_MAXPATH] __attribute__((aligned(32)));
    static fstats st __attribute__((aligned(32)));
    if (path.size() >= ISFS_MAXPATH || data.empty()) return false;
    std::strcpy(name, path.c_str());
    u8* copy = (u8*)memalign(32, (data.size() + 31) & ~31u);
    if (!copy) return false;
    std::memcpy(copy, data.data(), data.size());
    const s32 fd = ISFS_Open(name, ISFS_OPEN_RW);
    bool ok = fd >= 0 && ISFS_GetFileStats(fd, &st) >= 0 && off + data.size() <= st.file_length;
    ok = ok && ISFS_Seek(fd, (s32)off, SEEK_SET) == (s32)off && ISFS_Write(fd, copy, data.size()) == (s32)data.size();
    if (fd >= 0) ok = ISFS_Close(fd) >= 0 && ok;
    std::free(copy);
    return ok;
}

// WiiConnect24 is told to leave the mail alone, or to carry on: the calls the console's own library
// makes around every use of the mailbox (wii-ipl, NWC24Schedule.c).
bool hold_mail(bool hold) {
    static char name[] __attribute__((aligned(32))) = "/dev/net/kd/request";
    static u32 in[8] __attribute__((aligned(32))), out[8] __attribute__((aligned(32)));
    const s32 fd = IOS_Open(name, 0);
    if (fd < 0) return true;                          // nothing there that collects mail
    std::memset(in, 0, sizeof(in));
    std::memset(out, 0, sizeof(out));
    const s32 r = hold ? IOS_Ioctl(fd, 2, in, sizeof(in), out, sizeof(out)) : IOS_Ioctl(fd, 3, nullptr, 0, out, sizeof(out));
    IOS_Close(fd);
    return r >= 0 && (s32)out[0] >= 0;
}

// The universal time WiiConnect24 keeps (its time device, ioctl 0x14: a result, then the seconds).
std::uint64_t universal_time() {
    static char name[] __attribute__((aligned(32))) = "/dev/net/kd/time";
    static u8 out[32] __attribute__((aligned(32)));
    const s32 fd = IOS_Open(name, 0);
    if (fd < 0) return 0;
    std::memset(out, 0, sizeof(out));
    const s32 r = IOS_Ioctl(fd, 0x14, nullptr, 0, out, sizeof(out));
    IOS_Close(fd);
    std::uint64_t seconds = 0;
    for (int i = 4; i < 12; i++) seconds = seconds << 8 | out[i];
    u32 result = 0;
    for (int i = 0; i < 4; i++) result = result << 8 | out[i];
    return r >= 0 && !result ? seconds : 0;
}

// The picture dimmed, or as it was: a message to IOS's power manager, the one the Wii Menu sends
// (read from its program).
void set_dimmed(bool dimmed) {
    static char name[] __attribute__((aligned(32))) = "/dev/stm/immediate";
    static u32 in[8] __attribute__((aligned(32))), out[8] __attribute__((aligned(32)));
    static s32 fd = -1;
    static bool now = false;
    if (dimmed == now) return;
    if (fd < 0) fd = IOS_Open(name, 0);
    if (fd < 0) return;
    std::memset(in, 0, sizeof in);
    in[0] = (dimmed ? 0x80 : 0) | 2 << 3 | 2;
    in[5] = 0xFFFFFFFF;
    in[6] = 0xFFFF0000;
    if (IOS_Ioctl(fd, 0x5001, in, sizeof in, out, sizeof out) >= 0) now = dimmed;
}

// One piece of work at a time beside the picture: reading what a channel shows when it is opened.
lwp_t worker = LWP_THREAD_NULL;
std::function<void()> job;
volatile bool working;
std::function<void()> write_log;                      // puts what has gathered on the card
void finish_background() {
    if (worker != LWP_THREAD_NULL) LWP_JoinThread(worker, nullptr);
    worker = LWP_THREAD_NULL;
}
void background(std::function<void()> f) {
    finish_background();
    job = std::move(f);
    working = true;
    if (LWP_CreateThread(&worker, [](void*) -> void* { job(); job = nullptr; if (write_log) write_log(); working = false; return nullptr; }, nullptr, nullptr, 256 * 1024, 40) < 0) {
        worker = LWP_THREAD_NULL;
        job(); job = nullptr;
        working = false;
    }
}

void read_remotes(Shared& sh) {
    static const std::pair<u32, u32> kMap[] = {
        {WPAD_BUTTON_A, kA}, {WPAD_BUTTON_B, kB}, {WPAD_BUTTON_HOME, kHome}, {WPAD_BUTTON_MINUS, kPrev}, {WPAD_BUTTON_PLUS, kNext},
        {WPAD_BUTTON_LEFT, kLeftKey}, {WPAD_BUTTON_RIGHT, kRightKey}, {WPAD_BUTTON_UP, kUpKey}, {WPAD_BUTTON_DOWN, kDownKey}};
    // A Classic Controller's; its shoulder buttons turn pages as - and + do.
    static const std::pair<u32, u32> kClassic[] = {
        {WPAD_CLASSIC_BUTTON_A, kA}, {WPAD_CLASSIC_BUTTON_B, kB}, {WPAD_CLASSIC_BUTTON_HOME, kHome}, {WPAD_CLASSIC_BUTTON_MINUS, kPrev},
        {WPAD_CLASSIC_BUTTON_PLUS, kNext}, {WPAD_CLASSIC_BUTTON_FULL_L, kPrev}, {WPAD_CLASSIC_BUTTON_FULL_R, kNext},
        {WPAD_CLASSIC_BUTTON_LEFT, kLeftKey}, {WPAD_CLASSIC_BUTTON_RIGHT, kRightKey}, {WPAD_CLASSIC_BUTTON_UP, kUpKey},
        {WPAD_CLASSIC_BUTTON_DOWN, kDownKey}};
    auto keys = [](u32 b) { u32 v = 0; for (const auto& m : kMap) if (b & m.first) v |= m.second; return v; };
    auto classic_keys = [](u32 b) { u32 v = 0; for (const auto& m : kClassic) if (b & m.first) v |= m.second; return v; };
    static Aim aim[4];
    static StickAim stick[4];
    const bool bar_on_top = sh.set.sensor_bar >= 0 ? sh.set.sensor_bar == 1 : CONF_GetSensorBarPosition() == CONF_SENSORBAR_TOP;
    WPAD_ScanPads();
    for (int i = 0; i < 4; i++) {
        Pointer& p = sh.ptr[i];
        ir_t ir;
        std::memset(&ir, 0, sizeof ir);
        WPAD_IR(i, &ir);
        // libogc's own pointer is not used: it moves less than the menu's, and after a quick movement stays short of the aim.
        aim[i].feed(p, WPAD_Probe(i, nullptr) == WPAD_ERR_NONE && ir.smooth_valid, ir.ax, ir.ay, bar_on_top, sh.proj.wide);
        p.roll = -ir.angle;
        p.connected = WPAD_Probe(i, nullptr) == WPAD_ERR_NONE;
        const int charge = p.connected ? WPAD_BatteryLevel(i) : 0;      // in bars as the console counts them
        p.battery = charge >= 85 ? 4 : charge >= 68 ? 3 : charge >= 51 ? 2 : charge >= 3 ? 1 : 0;
        p.lights = 0;                                 // the camera counts from the right and from the bottom
        for (const ir_dot_t& d : ir.dot)
            if (WPAD_Probe(i, nullptr) == WPAD_ERR_NONE && d.visible) {
                p.light_x[p.lights] = (1023 - d.rx) / 1024.0f;
                p.light_y[p.lights++] = (767 - d.ry) / 768.0f;
            }
        p.held = keys(WPAD_ButtonsHeld(i)); p.down = keys(WPAD_ButtonsDown(i)); p.up = keys(WPAD_ButtonsUp(i));
        p.classic = 0;
        static expansion_t plugged;
        WPAD_Expansion(i, &plugged);
        if (!p.connected || plugged.type != WPAD_EXP_CLASSIC) { stick[i].reset(); continue; }
        // The same bits mean other things with a Nunchuk, so they are only read with a Classic Controller.
        const u32 held = classic_keys(WPAD_ButtonsHeld(i));
        p.classic = held & ~p.held;
        p.held |= held; p.down |= classic_keys(WPAD_ButtonsDown(i)); p.up |= classic_keys(WPAD_ButtonsUp(i));
        const classic_ctrl_t& c = plugged.classic;
        float lx = (float)c.ljs.pos.x - c.ljs.center.x, ly = (float)c.ljs.pos.y - c.ljs.center.y;
        float rx = ((float)c.rjs.pos.x - c.rjs.center.x) * 2, ry = ((float)c.rjs.pos.y - c.rjs.center.y) * 2;  // half as fine
        StickAim::clamp(lx, ly);
        StickAim::clamp(rx, ry);
        stick[i].feed(p, lx, ly, held || rx * rx + ry * ry > 0.0036f, sh.proj.wide);
    }
}

// A keyboard on a USB port, if there is one; it may be plugged in at any time. libogc reads it,
// and lays its keys out as keyboards of the console's language are.
struct UsbKeyboard {
    const bool on = KEYBOARD_Init(nullptr) >= 0;
    ~UsbKeyboard() { if (on) KEYBOARD_Deinit(); }     // its thread must be gone before anything else is started
    void read(Shared& sh) {
        sh.typed.clear();
        keyboard_event e;
        while (on && KEYBOARD_GetEvent(&e) > 0) {
            u32 c = e.symbol;
            if (c == KS_KP_Enter) c = KS_Return;
            else if (c >= KS_KP_Multiply && c <= KS_KP_Equal) c &= 0xFF;        // the number pad's own
            if (e.type == KEYBOARD_PRESSED) {
                if (c == KS_BackSpace) sh.erase_held = true;
                // From 0xD800 on are the keys that give no character.
                if (c < 0xD800 && !(e.modifiers & MOD_ANYCONTROL)) sh.typed.push_back(c);
            } else if (e.type == KEYBOARD_DISCONNECTED || c == KS_BackSpace) sh.erase_held = false;
        }
    }
};

// Whether an SD card is in the slot, asked about once a second.
struct CardSlot {
    const bool on = __io_wiisd.startup() || true;     // the slot answers even while it is empty
    int wait = 0;
    ~CardSlot() { __io_wiisd.shutdown(); }
    void poll(bool& card, WiiCard& sd) {
        if (wait-- > 0 || LWP_MutexTryLock(sd.lock)) return;    // the card is being taken up
        __io_wiisd.startup();                         // a card put in since has to be started
        card = __io_wiisd.isInserted();
        wait = card ? 20 : 60;                        // with one in, often enough to see it taken out and put back
        sd.seen(card);
        LWP_MutexUnlock(sd.lock);
    }
};

void read_clock(Clock& c, std::int64_t shift) {
    time_t t = time(nullptr) + (time_t)shift;
    tm* d = gmtime(&t);
    c = {d->tm_year + 1900, d->tm_mon + 1, d->tm_mday, d->tm_wday, d->tm_hour, d->tm_min, d->tm_sec};
}

// A Wii game is started by a program of its own that sits high in memory, out of the game's way.
// what: what to start instead of the disc in the drive (a backup::Order, or a backup::Program with its
// program after it), of `bytes` bytes, or null.
[[noreturn]] void start_wii_disc(const void* what, size_t bytes) {
    struct Dol { u32 from[18], to[18], len[18], bss, bss_len, entry; };
    const Dol& d = *(const Dol*)booter_dol;
    VIDEO_WaitVSync();                                // the black picture is up
    SYS_ResetSystem(SYS_SHUTDOWN, 0, 0);
    u32 level;
    _CPU_ISR_Disable(level);
    (void)level;
    // Left where the booter looks: a backup's place on the card or drive, a program, or nothing; and
    // past a backup's place, the order for a game's mods (boot/patch.h), already part of `what`.
    if (what) std::memmove((void*)backup::kAt, what, bytes);    // the menu's memory may be there
    else *(u32*)backup::kAt = 0;
    DCFlushRange((void*)backup::kAt, what ? bytes : 32);
    if (bytes <= patch::kOrderOffset) {               // no mods: nothing of an earlier time is taken for them
        *(u32*)(backup::kAt + patch::kOrderOffset) = 0;
        DCFlushRange((void*)(backup::kAt + patch::kOrderOffset), 32);
    }
    for (int i = 0; i < 18; i++) {
        if (!d.len[i]) continue;
        std::memcpy((void*)d.to[i], booter_dol + d.from[i], d.len[i]);
        DCFlushRange((void*)d.to[i], d.len[i]);
        ICInvalidateRange((void*)d.to[i], d.len[i]);
    }
    ((void (*)())d.entry)();
    for (;;) {}
}

// A GameCube game: the console's GameCube half takes over, with the picture set for the disc.
// Returns only when that failed.
std::string start_gamecube(int region, bool wanted_progressive) {
    const bool pal = region == 2;
    const bool progressive = wanted_progressive && VIDEO_HaveComponentCable();
    VIDEO_Configure(pal ? &TVPal528IntDf : progressive ? &TVNtsc480Prog : &TVNtsc480IntDf);
    VIDEO_SetBlack(true);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    VIDEO_WaitVSync();
    *(volatile u32*)0x800000CC = pal ? VI_PAL : VI_NTSC;
    DCFlushRange((void*)0x800000CC, 4);
    WII_Initialize();
    const s32 r = WII_LaunchTitle(0x0000000100000100ULL);       // "BC", which starts MIOS
    return fmt("The GameCube game could not be started (error %d).", (int)r);
}

// How the menu was left.
struct Chosen {
    Leave leave = Leave::kNone;
    u64 title = 0;                                    // for kTitle
    DiscInfo disc;                                    // for kDisc
    bool progressive = false;                         // the console's setting as the menu left it
    std::shared_ptr<backup::Order> backup;            // for kBackup: a disc's image
    std::shared_ptr<Bytes> program;                   // ... or a WAD's program, after the words that say so
    std::shared_ptr<Bytes> modded;                    // for kRiivolution: what the booter is left, mods and all
    std::string problem;                              // ... or why it cannot be started
};

// A program as the booter takes it, with the words to start it with.
std::shared_ptr<Bytes> for_booter(const Bytes& dol, const std::vector<std::string>& words = {}, int slot = 0, u64 title = 0) {
    std::string args;
    for (const std::string& w : words) { args += w; args += '\0'; }
    if (!args.empty()) args += '\0';
    if (args.size() > backup::kMostArgs) args.clear();
    std::shared_ptr<Bytes> out = std::make_shared<Bytes>(sizeof(backup::Program) + dol.size() + args.size());
    const backup::Program head{backup::kProgram, (u32)dol.size(), (u32)args.size(), (u32)slot, (u32)(title >> 32), (u32)title, {}};
    std::memcpy(out->data(), &head, sizeof head);
    std::memcpy(out->data() + sizeof head, dol.data(), dol.size());
    std::memcpy(out->data() + sizeof head + dol.size(), args.data(), args.size());
    return out;
}

// A GameCube game, which Nintendont starts, or an app: a program read from its card or drive, and the
// words it is started with.
void prepare_program(Chosen& c, const Library::Added& which, WiiCard& sd, WiiUsb& usb, bool card_in_slot) {
    static const char* const kDevice[] = {"sd:", "usb:"};
    const auto volume = [&](int i) -> Volume* { return i ? (usb.ready() ? (Volume*)&usb : nullptr) : (sd.ready() ? &sd : nullptr); };
    Volume* v = volume(which.volume);
    std::string file = which.path;
    int from = which.volume;
    std::vector<std::string> words;
    if (!which.key.compare(0, 3, "gc:")) {
        u8 head[8];
        if (!v || !disc_header(*v, which.path, head)) { c.problem = "The game could not be read."; return; }
        from = find_nintendont(volume);
        if (from < 0) { c.problem = "GameCube games need Nintendont, in apps/nintendont on the SD card."; return; }
        file = kNintendont;
        Bytes saved;                                  // Nintendont's own, on the card before the drive as it looks
        for (int i = 0; i < kVolumes && saved.empty(); i++) {
            std::uint64_t size = 0;
            Volume* at = volume(i);
            if (at && at->size("/nincfg.bin", size) && size < 0x1000 && !at->read("/nincfg.bin", 0, (u32)size, saved)) saved.clear();
        }
        const Bytes settings = nintendont_settings(saved, which.volume, which.path, head, card_in_slot);
        words = {kDevice[from] + file, std::string(settings.begin(), settings.end())};
    } else {
        words = {kDevice[from] + file};
        if (v) for (const std::string& w : app_arguments(*v, file.substr(0, file.rfind('/')))) words.push_back(w);
    }
    Volume* of = volume(from);
    std::uint64_t size = 0;
    Bytes dol;
    if (!of || !of->size(file, size) || size > kMostProgram || !of->read(file, 0, (u32)size, dol) || !to_program(dol)) {
        c.problem = "The program could not be read, or is not one that can be run.";
        return;
    }
    c.program = for_booter(dol, words);
    report("backup: %s is run from %s%s, %u bytes", which.key.c_str(), kDevice[from], file.c_str(), (unsigned)dol.size());
}

// Where a disc backup lies, for d2x to read it from.
void prepare_backup(Chosen& c, const Library::Added& which, Nand& nand, WiiCard& sd, WiiUsb& usb, bool card_in_slot = false) {
    if (!which.key.compare(0, 3, "gc:") || !which.key.compare(0, 4, "app:")) { prepare_program(c, which, sd, usb, card_in_slot); return; }
    if (!which.key.compare(0, 4, "wad:")) {           // its program, read from the file
        Volume* v = which.volume ? (usb.ready() ? (Volume*)&usb : nullptr) : (sd.ready() ? &sd : nullptr);
        u8 key[16];
        Bytes dol;
        if (!v || !wii_common_key(key)) { c.problem = "The channel's file could not be read."; return; }
        if (wad_program(*v, which.path, key, &dol)) {
            c.program = for_booter(dol);
            report("backup: %s is run, %u bytes", which.key.c_str(), (unsigned)dol.size());
            return;
        }
        // It has data of its own: unpacked onto the card, and run under d2x, which serves it from there.
        const int slot = find_cios(nand);
        Unpacked u;
        std::string why = "there is no d2x cIOS";
        if (!slot || !sd.ready() || !wad_channel(*v, which.path) || !wad_unpack(*v, which.path, key, nand, sd, sd, u, why)) {
            c.problem = "The channel could not be started: " + why + ".";
            return;
        }
        c.program = for_booter(u.program, {}, slot, u.title);
        report("backup: %s is run with IOS%d from the card's copy, %u bytes", which.key.c_str(), slot, (unsigned)u.program.size());
        return;
    }
    const int slot = find_cios(nand);
    std::unique_ptr<Disk> card;
    Volume* v = nullptr;
    Disk* disk = nullptr;
    if (which.volume == 0 && sd.ready()) { card = wii_card_disk(); v = &sd; disk = card.get(); }
    else if (which.volume == 1 && usb.ready()) { v = &usb; disk = usb.disk(); }
    DiscMap map;
    std::string why = "the card or drive it is on is not there";
    if (!slot) c.problem = "There is no d2x cIOS to start a disc backup with.";
    else if (!disk || !map_disc(*v, *disk, which.path, map, why) || map.runs.size() > backup::kMostRuns) c.problem = "The game could not be started: " + why + ".";
    else {
        c.backup = std::make_shared<backup::Order>();
        backup::Order& o = *c.backup;
        o.magic = backup::kMagic;
        o.slot = (u32)slot;
        o.device = which.volume ? backup::kUsb : backup::kSd;
        o.list.size = map.size;
        o.list.num = (u32)map.runs.size();
        for (size_t i = 0; i < map.runs.size(); i++) o.list.runs[i] = {map.runs[i].at, map.runs[i].sector, map.runs[i].count};
        report("backup: %s with IOS%d, %u pieces", which.key.c_str(), slot, (unsigned)map.runs.size());
    }
}

// The chosen mods as the order the booter takes, after the backup's place on the card or drive if it
// is one (else noughts there: the disc in the drive).
void prepare_mods(Chosen& c, const riiv::Disc& disc, WiiCard& sd) {
    static_assert(sizeof(backup::Order) <= patch::kOrderOffset, "the mods' order would lie over the backup's");
    if (!sd.ready()) { c.problem = "The SD card with the mods could not be read."; return; }
    const std::unique_ptr<Disk> card = wii_card_disk();
    if (!card || card->sector_size() != 512) { c.problem = "The SD card must be FAT32, NTFS or ext for mods."; return; }
    const riiv::Sectors sectors = [&](const std::string& path, std::vector<patch::Run>& runs) {
        FileMap map;
        if (!card->map(path, map)) return false;
        for (const FileMap::Run& r : map.runs) runs.push_back({r.sector, r.count});
        return true;
    };
    u32 console = 0;
    ES_GetDeviceID(&console);
    const riiv::Plan plan = riiv::plan(sd, sectors, disc, riiv::read(sd, disc), fmt("%08X", (unsigned)console));
    report("mods: %d files, %d changes in memory, %d missing%s%s%s", plan.files, plan.memory, plan.missing,
           plan.saves ? ", wants its own saves" : "", plan.codes ? ", wants code injection" : "", plan.problem.c_str());
    if (!plan.problem.empty()) { c.problem = plan.problem; return; }
    const size_t bytes = plan.order.empty() ? (c.backup ? sizeof(backup::Order) : 0) : patch::kOrderOffset + plan.order.size();
    if (!bytes) return;                               // nothing is chosen: the disc as it is
    c.modded = std::make_shared<Bytes>(bytes, 0);
    if (c.backup) std::memcpy(c.modded->data(), c.backup.get(), sizeof(backup::Order));
    if (!plan.order.empty()) std::memcpy(c.modded->data() + patch::kOrderOffset, plan.order.data(), plan.order.size());
}

Chosen run() {
    Settings set;
    set.language = CONF_GetLanguage();
    int r = CONF_GetRegion();
    set.region = r >= 0 ? r : 1;
    set.mono = CONF_GetSoundMode() == CONF_SOUND_MONO;
    bool wide = CONF_GetAspectRatio() == CONF_ASPECT_16_9;
    gfx::gx_init(wide);
    wii_log_start();
    report("=== MeNeWii built " __DATE__ " " __TIME__ " ===");
    WPAD_SetDataFormat(WPAD_CHAN_ALL, WPAD_FMT_BTNS_ACC_IR);
    open_nand();
    {                                                 // while hardware access lasts (volumes.cpp)
        u8 key[16];
        wii_common_key(key);
    }
    // A Wii U says so in a register of its chip, which full hardware access lets be read.
    set.vwii = *(volatile u32*)0xCD800064 == 0xFFFFFFFF && *(volatile u32*)0xCD8005A0 >> 16 == 0xCAFE;
    if (set.vwii) report("this is a Wii U's Wii mode");
    IsfsNand nand;
    set.dim_when_idle = Sysconf(nand).number("IPL.SSV", 1) != 0;
    set.rumble = Sysconf(nand).number("BT.MOT", 1) != 0;
    MenuFiles files(nand, set.language);
    Shared sh{nand, files, set, Projection(), {}, Clock()};
    const std::unique_ptr<Words> words = make_wii_words(nand);
    sh.words = words.get();
    sh.proj.wide = wide;
    sh.background = background;
    sh.save_settings = save_settings;
    sh.save_file = save_file;
    sh.patch_file = patch_file;
    sh.hold_mail = hold_mail;
    sh.universal_time = universal_time;
    sh.make_file = make_file;
    sh.remove_file = remove_file;
    sh.es_delete = es_delete;
    sh.mac_address = wii_mac_address;
    sh.look_for_lan = wii_look_for_lan;
    sh.lan_address = wii_lan_address;
    sh.start_net_test = wii_start_net_test;
    sh.poll_net_test = wii_poll_net_test;
    sh.start_scan = wii_start_scan;
    sh.poll_scan = wii_poll_scan;
    sh.set_picture = gfx::gx_set_picture;
    sh.set_dimmed = set_dimmed;
    sh.search_remotes = wii_search_remotes;
    sh.motor = wii_motor;
    sh.speak = wii_speak;
    sh.speakers_off = wii_speakers_off;
    sh.set_mode = [&sh](bool progressive, bool rgb60) {
        gfx::gx_set_mode(progressive && VIDEO_HaveComponentCable(), rgb60);
        sh.frame_ms = VIDEO_GetCurrentTvMode() == VI_PAL ? 20 : 1000.0f / 60;
    };
    sh.component_cable = VIDEO_HaveComponentCable();
    if (VIDEO_GetCurrentTvMode() == VI_PAL) sh.frame_ms = 20;
    read_clock(sh.clock, 0);
    CardSlot card;
    WiiCard sd;                                       // after the slot: let go of before the slot is shut
    card.poll(sh.card, sd);                           // known before anything else runs, so that it is not taken for new
    sh.open_card = [&sd]() -> Nand* { return sd.mount() ? &sd : nullptr; };
    sh.card_store = &sd;
    Menu menu(sh);                                    // it reads its settings from the card
    // As whatever started MeNeWii left the audio hardware, for reports of bad sound.
    report("audio: interface %08x, sound setting %d", (unsigned)*(volatile u32*)0xCD006C00, (int)Sysconf(nand).number("IPL.SND", 1));
    SoundOut out;
    DiscDrive drive(set.region, !set.vwii);
    UsbKeyboard keyboard;
    static WiiUsb usb;
    WiiDumps dumps(drive, sd, usb);
    sh.dumps = &dumps;
    sh.card_decrypt = wii_card_decrypt;
    sh.card_encrypt = wii_card_encrypt;
    sh.sign = wii_sign;
    sh.device_cert = wii_device_cert;
    sh.device_id = wii_device_id;
    sh.open_volume = [&sd](int which) -> Volume* {
        if (which == 0) return sd.ready() ? &sd : nullptr;
        return usb.ready() ? &usb : nullptr;
    };
    sh.common_key = wii_common_key;
    static WiiSaveStore saves(nand.lock);
    sh.verify = wii_verify;
    sh.save_store = &saves;
    static WiiTitleExport titles_out;
    sh.title_export = &titles_out;
    static WiiTitleImport titles_in;
    sh.title_import = &titles_in;
    static WiiGcCards memcards;
    sh.gc_cards = &memcards;
    // Everything else is loaded while the health and safety notice is up.
    static std::string unwritten;
    write_log = [&sd] {
        unwritten += wii_log_take();
        if (!unwritten.empty() && sd.append("/menewii/log.txt", unwritten)) unwritten.clear();
    };
    struct Loader { Menu& menu; Nand& nand; std::string problem; volatile bool done; } loader{menu, nand, "", false};
    lwp_t thread;
    LWP_CreateThread(&thread, [](void* p) -> void* {
        Loader& j = *(Loader*)p;
        try { j.menu.load(); note_settings(j.nand); } catch (const std::bad_alloc&) { j.problem = "Out of memory."; } catch (const std::exception& e) { j.problem = e.what(); }
        j.done = true;
        return nullptr;
    }, &loader, nullptr, 256 * 1024, 40);
    gfx::gx_black(false);
    int frames = 0;
    const u64 started = gettime();
    u64 last = started;
    // The power and Reset buttons are acted on once the picture has faded out.
    while (!menu.shut() && (menu.leave == Leave::kNone || power_pressed || reset_pressed) && loader.problem.empty()) {
        if (power_pressed || reset_pressed) menu.shut_down();
        read_remotes(sh);
        keyboard.read(sh);
        read_clock(sh.clock, sh.clock_shift);
        drive.poll(sh.disc);
        card.poll(sh.card, sd);
        memcards.poll(sh.memcard);
        out.play(sh.sounds);
        for (int k = menu.frame(); k > 0; k--) wii_step_remotes();
        gfx::frame_begin();
        menu.draw();
        gfx::frame_end();
        const u64 now = gettime();                    // a picture that stood still is noted, and when
        if (diff_msec(last, now) > 250) report("stall: %u ms, %u ms after the start, loading %s", (unsigned)diff_msec(last, now), (unsigned)diff_msec(started, last), loader.done ? "over" : "going on");
        last = now;
        if (loader.done && !working && !(++frames % 120)) write_log();
    }
    gfx::gx_black(true);
    VIDEO_WaitVSync();
    VIDEO_WaitVSync();
    set_dimmed(false);                                // whatever comes next gets the full picture
    wii_remotes_quiet();
    dumps.stop();                                     // a copy under way is given up, and what it wrote removed
    sh.dumps = nullptr;
    LWP_JoinThread(thread, nullptr);
    finish_background();
    wii_finish_look_for_lan();
    Chosen chosen{power_pressed ? Leave::kNone : menu.leave, menu.title, sh.disc, Sysconf(sh.nand).number("IPL.PGS", 0) != 0, nullptr, nullptr, nullptr, ""};
    if (chosen.leave == Leave::kBackup) prepare_backup(chosen, menu.backup, nand, sd, usb, sh.memcard[0]);
    if (chosen.leave == Leave::kRiivolution) {        // the disc in the drive or a backup, with mods
        riiv::Disc disc{chosen.disc.id, chosen.disc.number, chosen.disc.version};
        if (!menu.backup.key.empty()) {
            prepare_backup(chosen, menu.backup, nand, sd, usb);
            Volume* v = menu.backup.volume ? (usb.ready() ? (Volume*)&usb : nullptr) : (sd.ready() ? &sd : nullptr);
            u8 head[8] = {};
            if (chosen.backup && v && disc_header(*v, menu.backup.path, head)) disc = {menu.backup.key.substr(5), head[6], head[7]};
            else if (chosen.problem.empty()) chosen.problem = "The game could not be read.";
        }
        if (chosen.problem.empty()) prepare_mods(chosen, disc, sd);
        if (!chosen.problem.empty()) chosen.backup = nullptr;    // not without the mods it was asked for
    }
    write_log();
    write_log = nullptr;
    if (power_pressed) {
        drive.stop_when_done();
        // Nothing is being written any more. What will not let go must not keep the console on.
        static lwp_t watchdog;
        LWP_CreateThread(&watchdog, [](void*) -> void* { sleep(8); SYS_ResetSystem(SYS_POWEROFF, 0, 0); return nullptr; }, nullptr, nullptr, 16 * 1024, 100);
    }
    if (!loader.problem.empty()) throw Error(loader.problem);
    return chosen;
}

}  // namespace

int main(int, char**) {
    reserve_words_memory();                           // before anything is allocated
    SYS_SetPowerCallback([] { power_pressed = true; });
    SYS_SetResetCallback([](u32, void*) { reset_pressed = true; });
    CONF_Init();
    WPAD_Init();
    WPAD_SetPowerButtonCallback([](s32) { power_pressed = true; });
    srand((unsigned)gettime());
    std::string problem;
    Chosen chosen;
    try { chosen = run(); }
    catch (const std::bad_alloc&) { problem = "Out of memory."; }
    catch (const std::exception& e) { problem = e.what(); }
    if (!chosen.problem.empty()) problem = chosen.problem;
    if (chosen.leave == Leave::kTitle || chosen.leave == Leave::kDisc || (chosen.leave == Leave::kRiivolution && chosen.problem.empty()) ||
        (chosen.leave == Leave::kBackup && (chosen.backup || chosen.program))) {   // everything of the menu is shut down by now
        WPAD_Shutdown();
        ISFS_Deinitialize();
        if (chosen.leave == Leave::kTitle) {
            WII_Initialize();
            if (chosen.title == kSystemMenuTitle) {
                // Priiloader stands where the console's menu is started, and may be set to start this
                // program. "Pune" left where it looks (older versions, at the second place) has it start
                // the menu itself, before anything it is set to do. Without Priiloader it means nothing.
                for (const u32 at : {0x817FEFF0u, 0x8132FFFBu}) {
                    *(volatile u32*)at = 0x50756E65;
                    DCFlushRange((void*)at, 4);
                }
            }
            const s32 r = WII_LaunchTitle(chosen.title);          // does not come back if it works
            problem = fmt("The channel could not be started (error %d).", (int)r);
        } else if (chosen.leave == Leave::kBackup || chosen.leave == Leave::kRiivolution) {
            if (chosen.modded) start_wii_disc(chosen.modded->data(), chosen.modded->size());
            if (chosen.program) {                     // it will want the card and drives afresh
                __io_usbstorage.shutdown();
                USB_Deinitialize();
                start_wii_disc(chosen.program->data(), chosen.program->size());
            }
            start_wii_disc(chosen.backup.get(), chosen.backup ? sizeof *chosen.backup : 0);      // or the disc, no mods chosen
        } else if (chosen.disc.state == DiscInfo::kGameCube) {
            problem = start_gamecube(chosen.disc.region, chosen.progressive);
        } else {
            start_wii_disc(nullptr, 0);
        }
        ISFS_Initialize();
        WPAD_Init();
    }
    if (!problem.empty()) {
        VIDEO_Init();
        GXRModeObj* m = VIDEO_GetPreferredMode(nullptr);
        void* fb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(m));
        CON_Init(fb, 40, 40, m->fbWidth - 80, m->xfbHeight - 80, m->fbWidth * VI_DISPLAY_PIX_SZ);
        VIDEO_Configure(m); VIDEO_SetNextFramebuffer(fb); VIDEO_SetBlack(false); VIDEO_Flush(); VIDEO_WaitVSync();
        std::printf("\n  MeNeWii cannot start.\n\n  %s\n\n  Press HOME to go back.\n", problem.c_str());
        for (;;) { WPAD_ScanPads(); if (WPAD_ButtonsDown(0) & WPAD_BUTTON_HOME || power_pressed || reset_pressed) break; VIDEO_WaitVSync(); }
    }
    if (power_pressed) {
        if (*(volatile u32*)0xCD800064 == 0xFFFFFFFF) *(volatile u32*)0xCD8000C0 &= ~0x20u;     // the disc slot's light
        SYS_ResetSystem(SYS_POWEROFF, 0, 0);          // to standby, or on with WiiConnect24, as set
    }
    if (reset_pressed) SYS_ResetSystem(SYS_RESTART, 0, 0);      // the console starts over
    return 0;
}
