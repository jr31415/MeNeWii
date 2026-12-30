#include "card.h"

#include <dirent.h>
#include <fat.h>
#include <gccore.h>
#include <ogc/es.h>
#include <sdcard/wiisd_io.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <malloc.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include <cstring>

#include "report.h"

namespace mnw {

namespace {
const char* const kName = "mnwsd";                    // our own, so no other mount of the card is disturbed
}

WiiCard::WiiCard() { LWP_MutexInit(&lock, false); }
WiiCard::~WiiCard() { unmount(); }

void WiiCard::unmount() {
    if (mounted_) fatUnmount(kName);
    mounted_ = false;
}

bool WiiCard::mount() {
    LWP_MutexLock(lock);
    unmount();
    __io_wiisd.shutdown();
    mounted_ = __io_wiisd.startup() && __io_wiisd.isInserted() && fatMountSimple(kName, &__io_wiisd);
    LWP_MutexUnlock(lock);
    if (!mounted_) report("sd: the card could not be taken up");
    return mounted_;
}

bool WiiCard::read(const std::string& path, Bytes& out, u32 off, u32 len) {
    out.clear();
    if (!mounted_) return false;
    const std::string f = std::string(kName) + ":" + path;
    struct stat st;
    if (stat(f.c_str(), &st) || !S_ISREG(st.st_mode)) return false;
    FILE* h = std::fopen(f.c_str(), "rb");
    if (!h) return false;
    const u32 size = (u32)st.st_size, n = off >= size ? 0 : std::min(len, size - off);
    out.resize(n);
    const bool ok = !n || (!std::fseek(h, (long)off, SEEK_SET) && std::fread(out.data(), 1, n, h) == n);
    std::fclose(h);
    return ok;
}

std::vector<std::string> WiiCard::list(const std::string& path) {
    std::vector<std::string> v;
    if (!mounted_) return v;
    if (DIR* d = opendir((std::string(kName) + ":" + path).c_str())) {
        while (dirent* e = readdir(d)) if (e->d_name[0] != '.') v.push_back(e->d_name);
        closedir(d);
    }
    return v;
}

std::uint64_t WiiCard::room() {
    struct statvfs v;
    if (!mounted_ || statvfs((std::string(kName) + ":/").c_str(), &v)) return 0;
    return (std::uint64_t)v.f_frsize * v.f_bfree;
}

bool WiiCard::create(const std::string& path) {
    close();
    if (!mounted_) return false;
    const std::string f = std::string(kName) + ":" + path;
    for (size_t i = f.find('/', std::strlen(kName) + 2); i != std::string::npos; i = f.find('/', i + 1)) mkdir(f.substr(0, i).c_str(), 0777);
    file_ = std::fopen(f.c_str(), "w+b");
    if (!file_) report("sd: cannot create %s (errno %d)", path.c_str(), errno);
    return file_ != nullptr;
}

bool WiiCard::write(u32 at, const u8* data, size_t len) {
    FILE* h = (FILE*)file_;
    const bool ok = h && !std::fseek(h, (long)at, SEEK_SET) && std::fwrite(data, 1, len, h) == len;
    if (!ok) report("sd: write of %u at %u failed (errno %d, file %s)", (unsigned)len, (unsigned)at, errno, h ? "open" : "not open");
    return ok;
}

bool WiiCard::close() {
    const bool ok = !file_ || !std::fclose((FILE*)file_);
    if (!ok) report("sd: closing the file failed (errno %d)", errno);
    file_ = nullptr;
    return ok;
}

bool WiiCard::append(const std::string& path, const std::string& text) {
    if (!mounted_ && !(__io_wiisd.isInserted() && mount())) return false;
    const std::string f = std::string(kName) + ":" + path;
    for (size_t i = f.find('/', std::strlen(kName) + 2); i != std::string::npos; i = f.find('/', i + 1)) mkdir(f.substr(0, i).c_str(), 0777);
    struct stat st;
    const bool full = !stat(f.c_str(), &st) && st.st_size > 256 * 1024;    // begun again when it has grown long
    FILE* h = std::fopen(f.c_str(), full ? "wb" : "ab");
    if (!h) return false;
    const bool ok = std::fwrite(text.data(), 1, text.size(), h) == text.size();
    return !std::fclose(h) && ok;
}

bool WiiCard::remove(const std::string& path) {
    close();
    return mounted_ && !std::remove((std::string(kName) + ":" + path).c_str());
}

bool WiiCard::size(const std::string& path, u32& bytes) {
    struct stat st;
    if (!mounted_ || stat((std::string(kName) + ":" + path).c_str(), &st) || !S_ISREG(st.st_mode)) return false;
    bytes = (u32)st.st_size;
    return true;
}

namespace {
// The console's SD card key, held by IOS, which works in pieces from aligned memory.
bool with_card_key(s32 (*work)(u32, u32*, const void*, u32, void*), bool encrypting, const u8 iv[16], Bytes& data) {
    if (data.size() % 16) return false;
    constexpr u32 kChunk = 16 * 1024;
    static u8 in[kChunk] ATTRIBUTE_ALIGN(64), out[kChunk] ATTRIBUTE_ALIGN(64);     // used from one thread at a time
    static u32 chain[4] ATTRIBUTE_ALIGN(32);
    u8 from[16];
    std::memcpy(from, iv, 16);
    for (size_t at = 0; at < data.size();) {
        const u32 n = (u32)std::min<size_t>(kChunk, data.size() - at);
        std::memcpy(in, &data[at], n);
        std::memcpy(chain, from, 16);
        if (!encrypting) std::memcpy(from, in + n - 16, 16);             // where the next piece goes on from
        const s32 r = work(ES_KEY_SDCARD, chain, in, n, out);
        if (r < 0) { report("es: %s with the card key failed: %d", encrypting ? "encrypting" : "decrypting", (int)r); return false; }
        if (encrypting) std::memcpy(from, out + n - 16, 16);
        std::memcpy(&data[at], out, n);
        at += n;
    }
    return true;
}
}  // namespace

bool wii_card_decrypt(const u8 iv[16], Bytes& data) { return with_card_key(ES_Decrypt, false, iv, data); }
bool wii_card_encrypt(const u8 iv[16], Bytes& data) { return with_card_key(ES_Encrypt, true, iv, data); }

namespace {
// A whole file of internal memory, in memory IOS can take; freed by the caller.
u8* whole_file(const char* name, u32& size) {
    static char path[ISFS_MAXPATH] ATTRIBUTE_ALIGN(32);
    static fstats st ATTRIBUTE_ALIGN(32);
    std::strcpy(path, name);
    const s32 fd = ISFS_Open(path, ISFS_OPEN_READ);
    if (fd < 0) return nullptr;
    u8* data = nullptr;
    if (ISFS_GetFileStats(fd, &st) >= 0 && st.file_length) {
        size = st.file_length;
        data = (u8*)memalign(32, (size + 31) & ~31u);
        if (data && ISFS_Read(fd, data, size) != (s32)size) { std::free(data); data = nullptr; }
    }
    ISFS_Close(fd);
    return data;
}

// IOS's two checks of a signature, turned off or back on in the running IOS (RAM only). The places are
// the ones libruntimeiospatch names "hash_check" and "new_hash_check". Returns how many there were.
int signature_checks(bool on) {
    static u8* found[8];
    static int n = 0;
    if (*(volatile u32*)0xCD800064 != 0xFFFFFFFF) return 0;
    *(volatile u16*)0xCD8B420A = 0;                   // lift write protection on IOS memory
    if (!on) {
        static const u8 old_check[] = {0x20, 0x07, 0x23, 0xA2}, new_check[] = {0x20, 0x07, 0x4B, 0x0B};
        u32 from = *(volatile u32*)0x80003134;
        if (from < 0x90000000 || from >= 0x93F00000) from = 0x93400000;
        n = 0;
        for (u8* p = (u8*)from; p < (u8*)0x94000000 - sizeof old_check && n < 8; p += 2)
            if (p[0] == 0x20 && (!std::memcmp(p, old_check, sizeof old_check) || !std::memcmp(p, new_check, sizeof new_check))) found[n++] = p;
    }
    for (int i = 0; i < n; i++) {
        found[i][1] = on ? 0x07 : 0x00;
        DCFlushRange((void*)((u32)found[i] & ~31), 64);
    }
    return n;
}

}  // namespace

// Makes this program the Wii Menu as far as IOS is concerned, from the console's own certificates
// and the menu's ticket and description; nothing of ours is written. A save is then signed as the
// menu signs one. Dolphin, and an IOS that has not been relaxed, refuse.
bool wii_identify_as_menu() {
    static u64 title ATTRIBUTE_ALIGN(32);
    if (ES_GetTitleID(&title) >= 0 && title == 0x0000000100000002ull) return true;
    u32 certs_size = 0, tmd_size = 0, ticket_size = 0, key = 0;
    u8* certs = whole_file("/sys/cert.sys", certs_size);
    u8* tmd = whole_file("/title/00000001/00000002/content/title.tmd", tmd_size);
    u8* ticket = whole_file("/ticket/00000001/00000002.tik", ticket_size);
    auto identify = [&]() -> s32 { return ES_Identify((signed_blob*)certs, certs_size, (signed_blob*)tmd, tmd_size, (signed_blob*)ticket, ticket_size, &key); };
    s32 r = certs && tmd && ticket ? identify() : -1;
    // On a Wii U's Wii mode the menu's own files do not pass IOS's check of their signatures (-2011).
    // For this one call the check is set aside, as homebrew does, and then put back.
    if (r < 0 && certs && tmd && ticket) {
        const int places = signature_checks(false);
        const s32 first = r;
        if (places) r = identify();
        signature_checks(true);
        report("es: identifying as the menu gave %d; with the signature check set aside (%d places): %d", (int)first, places, (int)r);
    }
    const bool ok = r >= 0;
    if (!ok) report("es: cannot identify as the menu: %d (certificates %s, tmd %s, ticket %s)", (int)r, certs ? "read" : "unread", tmd ? "read" : "unread", ticket ? "read" : "unread");
    std::free(certs);
    std::free(tmd);
    std::free(ticket);
    return ok;
}

bool wii_sign(const u8 hash[20], u8 signature[60], u8 certificate[0x180]) {
    static u8 in[64] ATTRIBUTE_ALIGN(64), sig[64] ATTRIBUTE_ALIGN(32), cert[0x180] ATTRIBUTE_ALIGN(32);     // libogc wants 64 for what is signed
    std::memcpy(in, hash, 20);
    // The signature is made for the title this program is. Started in the menu's place it may be the
    // menu already; otherwise it says it is, and if it may not, signs as whatever it was started as.
    static u64 title ATTRIBUTE_ALIGN(32);
    if (ES_GetTitleID(&title) < 0 || title != 0x0000000100000002ull) wii_identify_as_menu();
    const s32 r = ES_Sign(in, 20, sig, (signed_blob*)cert);
    if (r < 0) { report("es: signing failed: %d", (int)r); return false; }
    std::memcpy(signature, sig, 60);
    std::memcpy(certificate, cert, 0x180);
    return true;
}

bool wii_device_cert(u8 certificate[0x180]) {
    static u8 cert[0x180] ATTRIBUTE_ALIGN(32);
    const s32 r = ES_GetDeviceCert(cert);
    if (r < 0) { report("es: no device certificate: %d", (int)r); return false; }
    std::memcpy(certificate, cert, 0x180);
    return true;
}

bool wii_device_id(u32& id) {
    static u32 out[8] ATTRIBUTE_ALIGN(32);
    const s32 r = ES_GetDeviceID(out);
    if (r < 0) { report("es: no device id: %d", (int)r); return false; }
    id = out[0];
    return true;
}

}  // namespace mnw
