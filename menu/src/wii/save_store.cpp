#include "save_store.h"

#include <ogc/es.h>

#include <algorithm>
#include <cstring>

#include "card.h"
#include "report.h"

namespace mnw {

namespace {
constexpr u64 kMenu = 0x0000000100000002ull;
const char* const kAside = "/tmp/mnwsave";

struct Owner { u32 user = 0; u16 group = 0; };

// IOS takes paths only from aligned memory. One thread at a time writes a save.
char* aligned(const std::string& path, int which = 0) {
    static char buf[2][ISFS_MAXPATH] ATTRIBUTE_ALIGN(32);
    std::snprintf(buf[which], ISFS_MAXPATH, "%s", path.c_str());
    return buf[which];
}

bool owner_of(const std::string& path, Owner& o) {
    static u32 user ATTRIBUTE_ALIGN(32);
    static u16 group ATTRIBUTE_ALIGN(32);
    static u8 b[4][32] ATTRIBUTE_ALIGN(32);
    if (ISFS_GetAttr(aligned(path), &user, &group, b[0], b[1], b[2], b[3]) < 0) return false;
    o.user = user;
    o.group = group;
    return true;
}

bool is_file(const std::string& path) {
    const s32 fd = ISFS_Open(aligned(path), ISFS_OPEN_READ);
    if (fd < 0) return false;
    ISFS_Close(fd);
    return true;
}

// Becomes a title, or the menu again. IOS gives a title its own user only once the filesystem is
// opened anew.
bool become(u64 title) {
    const s32 r = ES_SetUID(title);
    if (r < 0) { report("es: cannot become %08x%08x: %d", (unsigned)(title >> 32), (unsigned)title, (int)r); return false; }
    ISFS_Deinitialize();
    return ISFS_Initialize() >= 0;
}

// The folder a save is put together in, made by whoever this now is.
bool make_aside(Owner& o) { return ISFS_CreateDir(aligned(kAside), 0, ISFS_OPEN_RW, 0, 0) >= 0 && owner_of(kAside, o); }

std::string title_dir(u64 title) { return fmt("/title/%08x/%08x", (unsigned)(title >> 32), (unsigned)title); }
}  // namespace

SaveStore::Result WiiSaveStore::check(u64 title) {
    LWP_MutexLock(nand_);
    const std::string dir = title_dir(title);
    Owner o;     // only asked whether the folder is there
    const Result r = is_file(dir + "/data/banner.bin") ? kExists
                   : !is_file(dir + "/content/title.tmd") || !owner_of(dir + "/data", o) ? kNotPlayed : kOk;
    LWP_MutexUnlock(nand_);
    return r;
}

SaveStore::Result WiiSaveStore::begin(u64 title) {
    const Result r = check(title);
    if (r != kOk) return r;
    LWP_MutexLock(nand_);
    data_ = title_dir(title) + "/data";
    top_.clear();
    static u64 now ATTRIBUTE_ALIGN(32);
    // Only the menu may become another title.
    if (ES_GetTitleID(&now) < 0 || now != kMenu) wii_identify_as_menu();
    // Whom the menu's own files belong to, to tell that the change of user took.
    Owner menu, mine;
    ISFS_Delete(aligned(kAside));
    const bool probed = make_aside(menu);
    ISFS_Delete(aligned(kAside));
    if (probed && become(title)) {
        begun_ = true;
        ISFS_Delete(aligned(kAside));
        // What is made now must be the title's, or the game may not be able to read it.
        if (make_aside(mine) && mine.user != menu.user) {
            owner_ = mine.user;
            return kOk;
        }
        end();
        return kFailed;
    }
    become(kMenu);
    LWP_MutexUnlock(nand_);
    return kFailed;
}

void WiiSaveStore::close() {
    if (fd_ >= 0) ISFS_Close(fd_);
    fd_ = -1;
}

bool WiiSaveStore::folder(const std::string& name, u8 perm, u8 attr) {
    close();
    if (name.find('/') == std::string::npos) top_.push_back(name);
    return ISFS_CreateDir(aligned(std::string(kAside) + "/" + name), attr, (perm >> 4) & 3, (perm >> 2) & 3, perm & 3) >= 0;
}

bool WiiSaveStore::create(const std::string& name, u8 perm, u8 attr) {
    close();
    if (name.find('/') == std::string::npos) top_.push_back(name);
    char* path = aligned(std::string(kAside) + "/" + name);
    if (ISFS_CreateFile(path, attr, (perm >> 4) & 3, (perm >> 2) & 3, perm & 3) < 0) return false;
    fd_ = ISFS_Open(path, ISFS_OPEN_WRITE);
    return fd_ >= 0;
}

bool WiiSaveStore::write(const u8* data, size_t len) {
    constexpr size_t kChunk = 16 * 1024;
    static u8 buf[kChunk] ATTRIBUTE_ALIGN(32);
    for (size_t at = 0; fd_ >= 0 && at < len;) {
        const size_t n = std::min(kChunk, len - at);
        std::memcpy(buf, data + at, n);
        if (ISFS_Write(fd_, buf, n) != (s32)n) return false;
        at += n;
    }
    return fd_ >= 0;
}

bool WiiSaveStore::commit() {
    close();
    // The banner last: with it there, the console takes the save to be there.
    std::stable_partition(top_.begin(), top_.end(), [](const std::string& n) { return n != "banner.bin"; });
    for (size_t i = 0; i < top_.size(); i++) {
        const std::string to = data_ + "/" + top_[i];
        Owner o;
        if (owner_of(to, o)) ISFS_Delete(aligned(to));     // left over beside no banner
        if (ISFS_Rename(aligned(std::string(kAside) + "/" + top_[i], 0), aligned(to, 1)) >= 0) continue;
        while (i--) ISFS_Delete(aligned(data_ + "/" + top_[i]));
        return false;
    }
    Owner banner;
    return owner_of(data_ + "/banner.bin", banner) && banner.user == owner_;
}

void WiiSaveStore::end() {
    if (!begun_) return;
    close();
    ISFS_Delete(aligned(kAside));
    become(kMenu);
    begun_ = false;
    LWP_MutexUnlock(nand_);
}

bool wii_verify(const u8 hash[20], const u8 signature[60], const Bytes& certificates) {
    static u8 in[64] ATTRIBUTE_ALIGN(64), sig[64] ATTRIBUTE_ALIGN(32), certs[0x1000] ATTRIBUTE_ALIGN(32);
    if (certificates.size() > sizeof certs) return false;
    static u64 now ATTRIBUTE_ALIGN(32);
    std::memcpy(in, hash, 20);
    std::memcpy(sig, signature, 60);
    std::memcpy(certs, certificates.data(), certificates.size());
    if (ES_GetTitleID(&now) < 0 || now != kMenu) wii_identify_as_menu();
    return ES_VerifySign(in, 20, sig, (const signed_blob*)certs, certificates.size()) >= 0;
}

}  // namespace mnw
