#include "erase.h"

#include "titles.h"

namespace mnw {

namespace {

// The menu's own backup of the descriptions (TMDs) of titles it has removed.
const char* const kBackupDir = "/title/00000001/00000002/data";
const char* const kBackup = "/title/00000001/00000002/data/tmds.sys";
// The TV Remote's channel, which goes altogether even with save data left.
constexpr u32 kRemote = 0x48414F00;                   // "HAO", the last letter being the region's

std::string title_dir(u64 id) { return fmt("/title/%08x/%08x", (unsigned)(id >> 32), (unsigned)id); }

// Games, channels and what they leave: never the system's own titles.
bool deletable(u64 id) {
    const u32 type = (u32)(id >> 32);
    return (u32)id && (type == 0x00010000 || type == 0x00010001 || type == 0x00010004 || type == 0x00010006 || type == 0x00010007);
}

bool listed(Nand& n, const std::string& dir, const std::string& name) {
    for (const std::string& f : n.list(dir)) if (f == name) return true;
    return false;
}

// Gone, or never there.
bool remove(Shared& s, const std::string& dir, const std::string& name) {
    return !listed(s.nand, dir, name) || (s.remove_file && s.remove_file(dir + "/" + name));
}

bool is_program(const std::string& f) { return f.size() > 4 && f.compare(f.size() - 4, 4, ".app") == 0; }

// Nothing in the title but its description: no program, no data. When in doubt, no.
bool empty_title(Shared& s, u64 id) {
    const std::string dir = title_dir(id);
    bool described = false;
    for (const std::string& f : s.nand.list(dir + "/content")) {
        if (is_program(f)) return false;
        if (f == "title.tmd") described = true;
    }
    u32 blocks = 0, inodes = 0;
    return described && s.nand.usage(dir + "/data", blocks, inodes) && inodes == 1;
}

// Puts the title's TMD at the end of the menu's backup, unless it is there. The title is removed
// whether or not this comes off, as by the menu.
void back_up_tmd(Shared& s, u64 id) {
    Bytes tmd, file;
    if (!s.make_file || !s.nand.read(title_dir(id) + "/content/title.tmd", tmd) || tmd.empty()) return;
    if (!s.nand.read(kBackup, file)) {
        if (listed(s.nand, kBackupDir, "tmds.sys")) return;      // there, but not to be read: left alone
        file.clear();
    }
    if (file.size() & 31) return;
    for (size_t at = 0; at + 32 <= file.size();) {
        const View v(file.data() + at, 32);
        if (v.r64(0) == id) return;
        at += 32 + ((v.r32(8) + 31) & ~31u);
    }
    const size_t head = file.size();
    file.resize(head + 32 + ((tmd.size() + 31) & ~(size_t)31), 0);
    for (int i = 0; i < 8; i++) file[head + i] = (u8)(id >> (56 - 8 * i));
    for (int i = 0; i < 4; i++) file[head + 8 + i] = (u8)((u32)tmd.size() >> (24 - 8 * i));
    std::memcpy(&file[head + 32], tmd.data(), tmd.size());
    s.make_file(kBackup, file);
}

bool delete_title(Shared& s, u64 id) {
    back_up_tmd(s, id);
    if (s.es_delete && s.es_delete(id, false)) return true;
    return s.remove_file && s.remove_file(title_dir(id));
}

bool delete_contents(Shared& s, u64 id) {
    if (s.es_delete && s.es_delete(id, true)) return true;
    const std::string dir = title_dir(id) + "/content";
    for (const std::string& f : s.nand.list(dir))
        if (is_program(f) && !(s.remove_file && s.remove_file(dir + "/" + f))) return false;
    return true;
}

bool delete_meta(Shared& s, u64 id) {
    return remove(s, fmt("/meta/%08x", (unsigned)(id >> 32)), fmt("%08x", (unsigned)id));
}

}  // namespace

bool erase_save(Shared& s, u64 id) {
    if (!deletable(id) || !s.remove_file) return false;
    if (data_only_title(id)) return delete_title(s, id) && delete_meta(s, id);

    const std::string data = title_dir(id) + "/data";
    if (!remove(s, data, "banner.bin")) return false;          // first, so a save half erased shows as one
    for (const std::string& f : s.nand.list(data))
        if (!s.remove_file(data + "/" + f)) return false;      // folders go with what is in them
    return !empty_title(s, id) || delete_title(s, id);
}

bool erase_channel(Shared& s, u64 id) {
    if (!deletable(id) || data_only_title(id) || !s.remove_file) return false;
    if (!delete_meta(s, id) || !delete_contents(s, id)) return false;
    if (((u32)id & 0xFFFFFF00) == kRemote || empty_title(s, id)) return delete_title(s, id);
    return true;
}

}  // namespace mnw
