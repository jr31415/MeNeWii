// The small file system the console keeps inside one file (cdb.vff: the Message Board's records).
// It is FAT with a header of its own. Format as WiiBrew (WiiVFF) describes it.
#pragma once
#include <map>

#include "platform.h"

namespace mnw {

class Vff {
public:
    struct Entry { std::string name; bool folder; u32 cluster, size; };
    // Reads the header and the table of clusters; false if the file is not such a file system.
    bool open(Nand& nand, const std::string& file);
    // What is in a folder, "/2025/11/28" ("" for the root). Names are matched without regard to case.
    std::vector<Entry> list(const std::string& folder);
    // Up to len bytes of a file, from off. False if there is no such file.
    bool read(const std::string& path, Bytes& out, u32 off = 0, u32 len = 0xFFFFFFFF);

private:
    bool find(const std::string& path, Entry& out);
    std::vector<Entry> entries(u32 cluster);          // of a folder; 0 for the root
    const Bytes* block(u32 cluster);
    std::vector<u32> chain(u32 cluster) const;

    Nand* nand_ = nullptr;
    std::string file_;
    u32 cluster_ = 512, root_ = 0, data_ = 0;
    int bits_ = 16;
    Bytes fat_;
    std::map<u32, Bytes> blocks_;                     // clusters read so far
};

}  // namespace mnw
