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
// The slot as libogc gives it, but that what an old mount still holds is never written to a card put in
// since: it may be another, or have been changed on a computer.
bool drop_writes = false;
bool write_unless_dropped(sec_t at, sec_t count, const void* data) { return !drop_writes && __io_wiisd.writeSectors(at, count, data); }
const DISC_INTERFACE* slot() {
    static DISC_INTERFACE io = [] { DISC_INTERFACE copy = __io_wiisd; copy.writeSectors = &write_unless_dropped; return copy; }();
    return &io;
}
}

WiiCard::WiiCard() { LWP_MutexInit(&lock, false); }
WiiCard::~WiiCard() { unmount(); }

const char* WiiCard::name() { return kName; }

void WiiCard::unmount() {
    files_.forget();
    drop_writes = taken_out_;
    if (mounted_) fatUnmount(kName);
    drop_writes = false;
    mounted_ = false;
}

bool WiiCard::mount() {
    LWP_MutexLock(lock);
    unmount();
    __io_wiisd.shutdown();
    taken_out_ = false;
    mounted_ = __io_wiisd.startup() && __io_wiisd.isInserted() && fatMountSimple(kName, slot());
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

bool WiiCard::ready() {
    if (!__io_wiisd.isInserted()) { seen(false); return false; }
    return (mounted_ && !taken_out_) || mount();
}
std::vector<Volume::Entry> WiiCard::entries(const std::string& dir) { return files_.entries(kName, dir); }
bool WiiCard::size(const std::string& path, std::uint64_t& bytes) { return files_.size(kName, path, bytes); }
bool WiiCard::read(const std::string& path, std::uint64_t off, u32 len, Bytes& out) { return files_.read(kName, path, off, len, out); }

std::uint64_t WiiCard::room() {
    struct statvfs v;
    if (!mounted_ || statvfs((std::string(kName) + ":/").c_str(), &v)) return 0;
    return (std::uint64_t)v.f_frsize * v.f_bfree;
}

bool WiiCard::create(const std::string& path) {
    close();
    files_.forget();                                  // it may be the one last read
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
    if (!ready()) return false;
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
    files_.forget();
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
    const s32 r = certs && tmd && ticket ? ES_Identify((signed_blob*)certs, certs_size, (signed_blob*)tmd, tmd_size, (signed_blob*)ticket, ticket_size, &key) : -1;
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
