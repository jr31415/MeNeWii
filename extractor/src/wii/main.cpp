// MeNeWii asset extractor - Wii front-end.
// Reads the System Menu from NAND (strictly read-only) and writes converted assets to SD/USB.
#include <fat.h>
#include <gccore.h>
#include <malloc.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/usbstorage.h>
#include <sdcard/wiisd_io.h>
#include <sys/stat.h>
#include <wiiuse/wpad.h>

#include <cstdlib>

#include "../core/convert.h"

namespace {

void* xfb;
GXRModeObj* rmode;
FILE* logfile;
std::string dev;                                     // "sd:" or "usb:"

void init_video() {
    VIDEO_Init();
    WPAD_Init();
    PAD_Init();
    rmode = VIDEO_GetPreferredMode(nullptr);
    xfb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    CON_Init(xfb, 24, 32, rmode->fbWidth - 48, rmode->xfbHeight - 64, rmode->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(rmode);
    VIDEO_SetNextFramebuffer(xfb);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();
}

enum { KEY_A = 1, KEY_HOME = 2 };
int keys() {
    WPAD_ScanPads();
    PAD_ScanPads();
    u32 w = 0, g = 0;
    for (int i = 0; i < 4; i++) { w |= WPAD_ButtonsDown(i); g |= PAD_ButtonsDown(i); }
    return ((w & (WPAD_BUTTON_A | WPAD_CLASSIC_BUTTON_A)) || (g & PAD_BUTTON_A) ? KEY_A : 0) |
           ((w & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) || (g & PAD_BUTTON_START) ? KEY_HOME : 0);
}
int wait_key(int mask) {
    for (;;) {
        int k = keys() & mask;
        if (k) return k;
        VIDEO_WaitVSync();
    }
}

// The Homebrew Channel hands over full hardware access (<ahb_access/> in meta.xml). Use it
// to relax the NAND permission check in the *running* IOS. RAM only: gone after a reboot.
int patch_ios() {
    if (*(volatile u32*)0xCD800064 != 0xFFFFFFFF) return -1;
    *(volatile u16*)0xCD8B420A = 0;                   // lift write protection on IOS memory
    static const u8 isfs_old[] = {0x42, 0x8B, 0xD0, 0x01, 0x25, 0x66}, isfs_new[] = {0x42, 0x8B, 0xE0, 0x01, 0x25, 0x66};
    int hits = 0;
    for (u8* p = (u8*)0x93400000; p < (u8*)0x94000000 - sizeof isfs_old; p += 2) {
        if (p[0] != isfs_old[0] || std::memcmp(p, isfs_old, sizeof isfs_old)) continue;
        std::memcpy(p, isfs_new, sizeof isfs_new);
        DCFlushRange((void*)((u32)p & ~31), 64);
        hits++;
    }
    return hits;
}

struct IsfsNand : mnw::Nand {
    static constexpr u32 kChunk = 256 * 1024;
    u8* buf = (u8*)memalign(32, kChunk);
    fstats* st = (fstats*)memalign(32, 64);
    char* path = (char*)memalign(32, 64 + ISFS_MAXPATH);

    bool set(const std::string& p) {
        if (p.size() >= ISFS_MAXPATH) return false;
        std::strcpy(path, p.c_str());
        return true;
    }
    bool read(const std::string& p, mnw::Bytes& out) override {
        if (!set(p)) return false;
        s32 fd = ISFS_Open(path, ISFS_OPEN_READ);
        if (fd < 0) { if (logfile) std::fprintf(logfile, "open %s: %ld\n", p.c_str(), (long)fd); return false; }
        bool ok = ISFS_GetFileStats(fd, st) >= 0;
        u32 size = ok ? st->file_length : 0;
        out.clear();
        if (ok) out.resize(size);
        for (u32 at = 0; ok && at < size;) {
            u32 want = size - at < kChunk ? size - at : kChunk;
            s32 got = ISFS_Read(fd, buf, want);
            if (got <= 0) { ok = false; break; }
            std::memcpy(&out[at], buf, got);
            at += got;
        }
        ISFS_Close(fd);
        return ok;
    }
    std::vector<std::string> list(const std::string& p) override {
        std::vector<std::string> v;
        u32* num = (u32*)memalign(32, 32);
        *num = 0;
        if (set(p) && ISFS_ReadDir(path, nullptr, num) >= 0 && *num) {
            u32 n = *num, len = (n * 13 + 31) & ~31;
            char* names = (char*)memalign(32, len);
            std::memset(names, 0, len);
            if (ISFS_ReadDir(path, names, num) >= 0)
                for (char* c = names; n-- && c < names + len; c += std::strlen(c) + 1) v.push_back(c);
            std::free(names);
        }
        std::free(num);
        return v;
    }
};

void progress(const std::string& s) {
    if (logfile) std::fprintf(logfile, "%s\n", s.c_str());
    std::string t = s.size() > 68 ? "..." + s.substr(s.size() - 65) : s;
    if (s.find('/') == std::string::npos) std::printf("\r\x1b[K%s\n", t.c_str());      // milestones stay
    else std::printf("\r\x1b[K%s", t.c_str());                                         // files overwrite
    std::fflush(stdout);
}

int finish(const char* msg) {
    if (logfile) { std::fprintf(logfile, "%s\nEND\n", msg); std::fclose(logfile); logfile = nullptr; }
    if (!dev.empty()) fatUnmount(dev.c_str());         // flush: the card may be pulled right after this
    std::printf("\n\n%s\n", msg);
#ifndef MENEWII_AUTOSTART
    std::printf("\nPress HOME (or START) to exit.\n");
    wait_key(KEY_HOME);
#endif
    return 0;
}

}  // namespace

int main() {
    init_video();
    std::printf("\n  MeNeWii asset extractor\n\n");
    std::printf("  Copies the Wii Menu's graphics, layouts, animations, fonts, text,\n");
    std::printf("  music and sounds to your SD card / USB drive in open formats.\n");
    std::printf("  Your console's memory is only read, never written.\n\n");

    if (fatMountSimple("sd", &__io_wiisd)) dev = "sd:";
    else if (fatMountSimple("usb", &__io_usbstorage)) dev = "usb:";
    if (dev.empty()) return finish("No FAT-formatted SD card or USB drive found.");

    bool channels = true;
#ifndef MENEWII_AUTOSTART
    std::printf("  Output: %s/menewii   (allow about 300 MB of free space)\n\n", dev.c_str());
    std::printf("  A = start    HOME/START = exit\n\n");
    if (wait_key(KEY_A | KEY_HOME) & KEY_HOME) return 0;
#endif

    std::string root = dev + "/menewii";
    mkdir(root.c_str(), 0777);
    logfile = std::fopen((root + "/log.txt").c_str(), "w");
    if (!logfile) return finish("Cannot write to the card (is it locked or full?).");

    int hits = patch_ios();
    progress(mnw::fmt("IOS%ld v%ld, permission patch: %s", (long)IOS_GetVersion(), (long)IOS_GetRevision(),
                      hits < 0 ? "no hardware access" : hits ? "applied" : "pattern not found"));
    s32 rc = ISFS_Initialize();
    if (rc < 0) return finish(mnw::fmt("NAND filesystem unavailable (%ld).", (long)rc).c_str());

    u64 t0 = gettime();
    std::string msg;
    try {
        IsfsNand nand;
        mnw::Sink out(root);
        mnw::Summary s = mnw::extract_all(nand, out, channels, progress);
        msg = mnw::fmt("Done in %u s. Wii Menu %s\n%u of %u contents read, %u MB in %u files\nconverted %d, partly converted %d, already usable %d, raw only %d, errors %d\nDetails: %s/manifest.json",
                       (unsigned)diff_sec(t0, gettime()), s.version.c_str(), (unsigned)(s.contents - s.missing), (unsigned)s.contents,
                       (unsigned)(out.bytes >> 20), (unsigned)out.files, s.converted, s.partial, s.copied, s.raw_only, s.errors, root.c_str());
        if (s.bad_hash) msg += mnw::fmt("\nNote: %d contents differ from the originals (custom theme?)", s.bad_hash);
        if (s.missing) msg += "\nWARNING: some contents could not be read, see log.txt";
    } catch (const std::bad_alloc&) {
        msg = "Stopped: out of memory.";
    } catch (const std::exception& e) {
        msg = std::string("Stopped: ") + e.what();
        if (hits <= 0) msg += "\nStart this app from an up-to-date Homebrew Channel (1.1.0 or newer),\nwith its meta.xml next to boot.dol.";
    }
    ISFS_Deinitialize();
    return finish(msg.c_str());
}
