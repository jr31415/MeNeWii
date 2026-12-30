// Cards and drives with backups on them, read sector by sector: FAT32, NTFS and ext2, 3 and 4, on
// the whole device or on the partitions of an MBR or GPT table. Read only. Besides reading files it
// says where they lie, for something that reads the sectors itself (the d2x cIOS, when a disc backup
// is started).
#pragma once
#include <functional>
#include <memory>

#include "platform.h"

namespace mnw {

// `count` sectors of the device from `sector` into `out`.
using ReadSectors = std::function<bool(u32 sector, u32 count, u8* out)>;

constexpr u32 kNowhere = ~0u;                         // of a part of a file that is kept nowhere: noughts

struct FileMap {
    struct Run { u32 sector, count; };                // sectors of the device (or kNowhere), in the file's order
    std::vector<Run> runs;
    std::uint64_t size = 0;                           // of the file, in bytes
};

class Filesystem;                                     // one partition's

// A whole device as a place to find backups. Names are matched without heed to case.
class Disk : public Volume {
public:
    Disk(ReadSectors read, u32 sector_size);
    ~Disk() override;
    bool mount();                                     // false: nothing on it can be read
    u32 sector_size() const { return sector_size_; }
    bool map(const std::string& path, FileMap& out);
    std::vector<Entry> entries(const std::string& dir) override;          // of every partition that has it
    bool size(const std::string& path, std::uint64_t& bytes) override;
    bool read(const std::string& path, std::uint64_t off, u32 len, Bytes& out) override;

private:
    const FileMap* cached(const std::string& path);
    ReadSectors read_;
    u32 sector_size_;
    std::vector<std::unique_ptr<Filesystem>> parts_;
    std::vector<std::pair<std::string, FileMap>> maps_;               // of files asked about
};

}  // namespace mnw
