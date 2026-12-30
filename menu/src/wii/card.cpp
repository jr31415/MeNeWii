#include "card.h"

#include <dirent.h>
#include <fat.h>
#include <gccore.h>
#include <ogc/es.h>
#include <sdcard/wiisd_io.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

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

bool wii_card_decrypt(const u8 iv[16], Bytes& data) {
    if (data.size() % 16) return false;
    constexpr u32 kChunk = 16 * 1024;
    static u8 in[kChunk] ATTRIBUTE_ALIGN(32), out[kChunk] ATTRIBUTE_ALIGN(32);     // used from one thread at a time
    static u32 chain[4] ATTRIBUTE_ALIGN(32);
    u8 from[16];
    std::memcpy(from, iv, 16);
    for (size_t at = 0; at < data.size();) {
        const u32 n = (u32)std::min<size_t>(kChunk, data.size() - at);
        std::memcpy(in, &data[at], n);
        std::memcpy(chain, from, 16);
        std::memcpy(from, in + n - 16, 16);           // where the next piece goes on from
        if (ES_Decrypt(ES_KEY_SDCARD, chain, in, n, out) < 0) return false;
        std::memcpy(&data[at], out, n);
        at += n;
    }
    return true;
}

}  // namespace mnw
