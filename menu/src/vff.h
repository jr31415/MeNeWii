// The small file system the console keeps inside one file (cdb.vff: the Message Board's records).
// It is FAT with a header of its own. Format as WiiBrew (WiiVFF) describes it.
#pragma once
#include <functional>
#include <map>

#include "platform.h"

namespace mnw {

class Vff {
public:
    struct Entry {
        std::string name;
        bool folder;
        u32 cluster, size;
        std::vector<u32> slots;                       // where in the file its folder entries are
    };
    // Writes into the file, without changing its size.
    using Patch = std::function<bool(const std::string& path, u32 off, const Bytes& data)>;
    // Reads the header and the table of clusters; false if the file is not such a file system.
    bool open(Nand& nand, const std::string& file);
    // What is in a folder, "/2025/11/28" ("" for the root). Names are matched without regard to case.
    std::vector<Entry> list(const std::string& folder);
    // Up to len bytes of a file, from off. False if there is no such file.
    bool read(const std::string& path, Bytes& out, u32 off = 0, u32 len = 0xFFFFFFFF);
    // Deletes a file as the Wii Menu does: its entry is marked as gone and its clusters as free, in both
    // tables. Nothing else is touched.
    bool remove(const std::string& path, const Patch& patch);
    // Writes over parts of a file where it lies, its size unchanged, and gives its folder entry the
    // date and time of the change, both as FAT writes them.
    struct Part { u32 off; Bytes data; };
    bool rewrite(const std::string& path, const std::vector<Part>& parts, u16 date, u16 time, const Patch& patch);
    // Adds a file, and the folders on the way to it that are not there yet, all dated as given. False if
    // there is such a file already or no room. Nothing shows until the last write: cut short, the file
    // system is as it was, at worst with some room lost.
    bool create(const std::string& path, const Bytes& data, u16 date, u16 time, const Patch& patch);
    // Puts new contents, of any length but nothing, in place of a file's. They go into room of their
    // own first: the file is the old one up to the one write that changes its folder entry.
    bool replace(const std::string& path, const Bytes& data, u16 date, u16 time, const Patch& patch);
    u32 free_bytes() const;                           // in clusters nothing uses

private:
    // A file to be written to, found with the table as it is now, not as it was when the board was opened.
    bool fresh(const std::string& path, Entry& out, std::vector<u32>& clusters);
    bool reload();                                    // the table and what was read, as they are now
    bool find(const std::string& path, Entry& out);
    std::vector<Entry> entries(u32 cluster);          // of a folder; 0 for the root
    const Bytes* block(u32 cluster);
    std::vector<u32> chain(u32 cluster) const;
    u32 get(u32 cluster) const;                       // its entry in the table
    void set(u32 cluster, u32 value);
    bool store(u32 first, u32 last, const Patch& patch);    // those entries, into both copies of the table

    Nand* nand_ = nullptr;
    std::string file_;
    u32 cluster_ = 512, root_ = 0, data_ = 0;
    u32 end_ = 2;                                     // one past the last cluster that lies within the file
    int bits_ = 16;
    Bytes fat_;
    std::map<u32, Bytes> blocks_;                     // clusters read so far
};

}  // namespace mnw
