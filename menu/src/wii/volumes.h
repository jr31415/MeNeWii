// Where backups are looked for on the console: the SD card (as WiiCard takes it up) and a drive on a
// USB port. And the console's common key, which what is on them is encrypted with.
#pragma once
#include <ogc/mutex.h>

#include <functional>

#include "platform.h"

namespace mnw {

// Reading from a libfat mount. The last file read stays open, as a banner is many small reads.
class MountedFiles {
public:
    MountedFiles();
    std::vector<Volume::Entry> entries(const std::string& name, const std::string& dir);
    bool size(const std::string& name, const std::string& path, std::uint64_t& bytes);
    bool read(const std::string& name, const std::string& path, std::uint64_t off, u32 len, Bytes& out);
    void forget();                                    // before the mount goes

private:
    mutex_t lock_ = LWP_MUTEX_NULL;
    void* file_ = nullptr;
    std::string open_;
};

// A FAT32 drive on a USB port, taken up when first asked for.
class WiiUsb : public Volume {
public:
    ~WiiUsb() override;
    bool ready();                                     // false: there is none that can be read
    std::vector<Entry> entries(const std::string& dir) override;
    bool size(const std::string& path, std::uint64_t& bytes) override;
    bool read(const std::string& path, std::uint64_t off, u32 len, Bytes& out) override;

private:
    MountedFiles files_;
    bool mounted_ = false;
    std::uint64_t none_at_ = 0;                       // when there was last found to be none
};

// From the console's one-time memory, which full hardware access lets be read. False without it.
bool wii_common_key(u8 key[16]);

}  // namespace mnw
