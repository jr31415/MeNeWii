#include "erase.h"

#include "sysconf.h"
#include "titles.h"

#include <algorithm>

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

// Takes the title's downloads off WiiConnect24's list, as the menu does after erasing: the task's
// entry is left blank and its line in the header's table empty. The console must not be at the list
// meanwhile. Nothing is changed in a file of any other shape.
void delete_downloads(Shared& s, u32 title) {
    const char* const kList = "/shared2/wc24/nwc24dl.bin";
    constexpr u32 kHeader = 2048, kLine = 128, kEntry = 512, kMost = 120;
    if (!s.patch_file || (s.hold_mail && !s.hold_mail(true))) return;
    struct Release { Shared& s; ~Release() { if (s.hold_mail) s.hold_mail(false); } } release{s};
    Bytes list;
    if (!s.nand.read(kList, list) || list.size() < kHeader || std::memcmp(list.data(), "WcDl", 4)) return;
    const u32 count = (u32)list[20] << 8 | list[21];
    if (count > kMost || list.size() < kHeader + count * kEntry) return;
    for (u32 n = 0; n < count; n++) {
        const u32 line = kLine + n * 16, entry = kHeader + n * kEntry;
        const View v(list.data(), list.size());
        if (!v.r32(line) || v.r32(entry + 8) != title) continue;
        Bytes blank(kEntry, 0);
        blank[1] = (u8)n;                                        // its number stays
        blank[2] = 0xFF;                                         // no kind of task
        if (!s.patch_file(kList, entry, blank) || !s.patch_file(kList, line, Bytes(16, 0))) return;
    }
}

}  // namespace

bool erase_save(Shared& s, u64 id) {
    if (!deletable(id) || !s.remove_file) return false;
    if (data_only_title(id)) return delete_title(s, id) && delete_meta(s, id);

    const std::string data = title_dir(id) + "/data";
    if (!remove(s, data, "banner.bin")) return false;          // first, so a save half erased shows as one
    for (const std::string& f : s.nand.list(data))
        if (!s.remove_file(data + "/" + f)) return false;      // folders go with what is in them
    delete_downloads(s, (u32)id);
    return !empty_title(s, id) || delete_title(s, id);
}

bool erase_channel(Shared& s, u64 id) {
    if (!deletable(id) || data_only_title(id) || !s.remove_file) return false;
    if (!delete_meta(s, id) || !delete_contents(s, id)) return false;
    if ((((u32)id & 0xFFFFFF00) == kRemote || empty_title(s, id)) && !delete_title(s, id)) return false;
    delete_downloads(s, (u32)id);
    count_channels(s, -1);
    return true;
}

void count_channels(Shared& s, int delta) {
    constexpr int kMost = 48;
    const Sysconf settings(s.nand);
    const View v = settings.bytes("IPL.INC");
    if (v.n != 4 || !s.save_settings) return;
    const int n = std::max(0, std::min(kMost, (int)v.r32(0) + delta));
    const auto word = [](int x) { return Bytes{0, 0, (u8)(x >> 8), (u8)x}; };
    s.save_settings({{"IPL.INC", word(n)}, {"IPL.FRC", word(kMost - n)}});
}

}  // namespace mnw
