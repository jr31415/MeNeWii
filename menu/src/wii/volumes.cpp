#include "volumes.h"

#include <dirent.h>
#include <fat.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/usbstorage.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>

#include "report.h"

namespace mnw {

namespace {
const char* const kUsbName = "mnwusb";
}

MountedFiles::MountedFiles() { LWP_MutexInit(&lock_, false); }

void MountedFiles::forget() {
    LWP_MutexLock(lock_);
    if (file_) std::fclose((FILE*)file_);
    file_ = nullptr;
    open_.clear();
    LWP_MutexUnlock(lock_);
}

std::vector<Volume::Entry> MountedFiles::entries(const std::string& name, const std::string& dir) {
    std::vector<Volume::Entry> out;
    const std::string at = name + ":" + dir;
    LWP_MutexLock(lock_);
    if (DIR* d = opendir(at.c_str())) {
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            struct stat st;
            const bool known = e->d_type != DT_UNKNOWN;
            const bool folder = known ? e->d_type == DT_DIR : !stat((at + "/" + e->d_name).c_str(), &st) && S_ISDIR(st.st_mode);
            out.push_back({e->d_name, folder});
        }
        closedir(d);
    }
    LWP_MutexUnlock(lock_);
    return out;
}

bool MountedFiles::size(const std::string& name, const std::string& path, std::uint64_t& bytes) {
    struct stat st;
    LWP_MutexLock(lock_);
    const bool there = !stat((name + ":" + path).c_str(), &st) && S_ISREG(st.st_mode);
    LWP_MutexUnlock(lock_);
    if (there) bytes = (u32)st.st_size;               // FAT32: less than 4 GB
    return there;
}

bool MountedFiles::read(const std::string& name, const std::string& path, std::uint64_t off, u32 len, Bytes& out) {
    const std::string at = name + ":" + path;
    out.resize(len);
    LWP_MutexLock(lock_);
    if (at != open_) {
        if (file_) std::fclose((FILE*)file_);
        file_ = std::fopen(at.c_str(), "rb");
        open_ = file_ ? at : "";
    }
    const bool ok = file_ && !fseeko((FILE*)file_, (off_t)off, SEEK_SET) && std::fread(out.data(), 1, len, (FILE*)file_) == len;
    LWP_MutexUnlock(lock_);
    if (!ok) out.clear();
    return ok;
}

WiiUsb::~WiiUsb() {
    files_.forget();
    if (mounted_) { fatUnmount(kUsbName); __io_usbstorage.shutdown(); }
}

bool WiiUsb::ready() {
    if (mounted_) return true;
    // Not waited for again straight away: the menu asks once for each channel added from it.
    if (none_at_ && diff_msec(none_at_, gettime()) < 5000) return false;
    // A drive that has been standing still takes a moment to answer.
    bool there = false;
    for (int i = 0; i < 10 && !there; i++) {
        there = __io_usbstorage.startup() && __io_usbstorage.isInserted();
        if (!there) usleep(200000);
    }
    mounted_ = there && fatMountSimple(kUsbName, &__io_usbstorage);
    none_at_ = mounted_ ? 0 : gettime();
    report("usb: %s", mounted_ ? "a drive is there" : there ? "the drive is not FAT32" : "no drive");
    return mounted_;
}

std::vector<Volume::Entry> WiiUsb::entries(const std::string& dir) { return files_.entries(kUsbName, dir); }
bool WiiUsb::size(const std::string& path, std::uint64_t& bytes) { return files_.size(kUsbName, path, bytes); }
bool WiiUsb::read(const std::string& path, std::uint64_t off, u32 len, Bytes& out) { return files_.read(kUsbName, path, off, len, out); }

bool wii_common_key(u8 key[16]) {
    if (*(volatile u32*)0xCD800064 != 0xFFFFFFFF) { report("no hardware access: the common key cannot be read"); return false; }
    // Words 5 to 8 of it (wiibrew.org/wiki/Hardware/OTP).
    u32 any = 0;
    for (int i = 0; i < 4; i++) {
        *(volatile u32*)0xCD8001EC = 0x80000000u | (5 + i);
        const u32 word = *(volatile u32*)0xCD8001F0;
        std::memcpy(key + i * 4, &word, 4);
        any |= word;
    }
    return any != 0;
}

}  // namespace mnw
