#include "volumes.h"

#include <dirent.h>
#include <malloc.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/usbstorage.h>
#include <sdcard/wiisd_io.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "report.h"

namespace mnw {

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

namespace {
// Sectors through a buffer of our own, which is as the hardware wants it.
ReadSectors sectors_of(const DISC_INTERFACE* device, u32 size) {
    const std::shared_ptr<u8> buffer((u8*)memalign(32, 32 * size), std::free);
    return [device, size, buffer](u32 sector, u32 count, u8* out) {
        while (count && buffer) {
            const u32 n = count > 32 ? 32 : count;
            if (!device->readSectors(sector, n, buffer.get())) return false;
            std::memcpy(out, buffer.get(), n * size);
            sector += n; out += n * size; count -= n;
        }
        return !count;
    };
}
}  // namespace

std::unique_ptr<Disk> wii_card_disk() {
    std::unique_ptr<Disk> d(new Disk(sectors_of(&__io_wiisd, 512), 512));
    if (!d->mount()) d.reset();
    return d;
}

WiiUsb::WiiUsb() { LWP_MutexInit(&lock_, false); }

WiiUsb::~WiiUsb() {
    if (disk_) __io_usbstorage.shutdown();
}

bool WiiUsb::ready() {
    LWP_MutexLock(lock_);
    // Not waited for again straight away: the menu asks once for each channel added from it.
    if (!disk_ && !(none_at_ && diff_msec(none_at_, gettime()) < 5000)) {
        // A drive that has been standing still takes a moment to answer.
        bool there = false;
        for (int i = 0; i < 10 && !there; i++) {
            there = __io_usbstorage.startup() && __io_usbstorage.isInserted();
            if (!there) usleep(200000);
        }
        if (there) {
            const u32 size = __io_usbstorage_sector_size ? __io_usbstorage_sector_size : 512;
            disk_.reset(new Disk(sectors_of(&__io_usbstorage, size), size));
            if (!disk_->mount()) disk_.reset();
        }
        none_at_ = disk_ ? 0 : gettime();
        report("usb: %s", disk_ ? "a drive is there" : there ? "nothing on the drive can be read" : "no drive");
    }
    const bool on = disk_ != nullptr;
    LWP_MutexUnlock(lock_);
    return on;
}

void WiiUsb::forget() {
    LWP_MutexLock(lock_);
    disk_.reset();
    none_at_ = 0;
    LWP_MutexUnlock(lock_);
}

std::vector<Volume::Entry> WiiUsb::entries(const std::string& dir) {
    LWP_MutexLock(lock_);
    std::vector<Entry> out;
    if (disk_) out = disk_->entries(dir);
    LWP_MutexUnlock(lock_);
    return out;
}

bool WiiUsb::size(const std::string& path, std::uint64_t& bytes) {
    LWP_MutexLock(lock_);
    const bool ok = disk_ && disk_->size(path, bytes);
    LWP_MutexUnlock(lock_);
    return ok;
}

bool WiiUsb::read(const std::string& path, std::uint64_t off, u32 len, Bytes& out) {
    LWP_MutexLock(lock_);
    const bool ok = disk_ && disk_->read(path, off, len, out);
    LWP_MutexUnlock(lock_);
    return ok;
}

bool wii_common_key(u8 key[16]) {
    // Kept from the first time: opening a disc's partition, as is done to show its banner, takes hardware
    // access away (Priiloader patches IOS against that), so it is read at the start, before the drive is touched.
    static u8 kept[16];
    static bool have = false;
    if (!have) {
        if (*(volatile u32*)0xCD800064 != 0xFFFFFFFF) { report("no hardware access: the common key cannot be read"); return false; }
        // Words 5 to 8 of it (wiibrew.org/wiki/Hardware/OTP).
        u32 any = 0;
        for (int i = 0; i < 4; i++) {
            *(volatile u32*)0xCD8001EC = 0x80000000u | (5 + i);
            const u32 word = *(volatile u32*)0xCD8001F0;
            std::memcpy(kept + i * 4, &word, 4);
            any |= word;
        }
        have = any != 0;
    }
    if (have) std::memcpy(key, kept, 16);
    return have;
}

}  // namespace mnw
