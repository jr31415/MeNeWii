#include "backups.h"

#include <algorithm>

#include "aes.h"
#include "titles.h"

namespace mnw {

const char* const kVolumeNames[kVolumes] = {"SD card", "USB drive"};

namespace {

constexpr u32 kDiscMagic = 0x5D1C9EA3;                // at 0x18 of a Wii disc
constexpr u32 kCluster = 0x8000, kClusterData = 0x7C00;
constexpr u32 kBannerRoom = 24u << 20;

// A disc's image: one file as the disc is, or a WBFS file, which keeps only the parts the disc uses
// and may be cut into .wbfs, .wbf1, .wbf2...
class Image {
public:
    Image(Volume& v, const std::string& path) : v_(v) {
        if (!ends_with(lower(path), ".wbfs")) { parts_.push_back({path, ~0ull}); return; }
        for (int i = 0; i < 10; i++) {
            const std::string p = i ? path.substr(0, path.size() - 1) + std::to_string(i) : path;
            u64 size = 0;
            if (!v_.size(p, size)) break;
            parts_.push_back({p, size});
        }
        Bytes head;
        if (parts_.empty() || !file(0, 12, head) || !View(head).tag(0, "WBFS")) throw Error("not a WBFS file");
        const int disk_shift = head[8], block_shift = head[9];
        if (disk_shift < 9 || disk_shift > 12 || block_shift < 15 || block_shift > 28) throw Error("a WBFS file of an odd shape");
        start_ = 1u << disk_shift;                    // the disc's own record: its first bytes, then the table
        shift_ = block_shift;
        const u32 blocks = (143432u * 2) >> (shift_ - 15);        // of the biggest disc
        Bytes table;
        if (!file(start_ + 0x100, blocks * 2, table)) throw Error("a cut-off WBFS file");
        for (u32 i = 0; i < blocks; i++) table_.push_back(View(table).r16(i * 2));
    }

    // The file or its parts, and for a WBFS file where each block of the disc is in them.
    const std::vector<std::pair<std::string, u64>>& parts() const { return parts_; }
    const std::vector<u16>& table() const { return table_; }
    int block_shift() const { return shift_; }

    // Bytes of the disc. What the file leaves out reads as noughts.
    bool read(u64 off, u32 len, Bytes& out) {
        if (table_.empty()) return file(off, len, out);
        out.assign(len, 0);
        for (u32 done = 0; done < len;) {
            const u64 at = off + done, block = at >> shift_, within = at & ((1ull << shift_) - 1);
            const u32 n = (u32)std::min<u64>(len - done, (1ull << shift_) - within);
            if (block >= table_.size()) return false;
            if (table_[block]) {
                Bytes b;
                if (!file(((u64)table_[block] << shift_) + within, n, b)) return false;
                std::copy(b.begin(), b.end(), out.begin() + done);
            }
            done += n;
        }
        return true;
    }

private:
    // Bytes of the file, or of its parts one after another.
    bool file(u64 off, u32 len, Bytes& out) {
        out.clear();
        for (const auto& part : parts_) {
            if (!len) break;
            if (off >= part.second) { off -= part.second; continue; }
            const u32 n = (u32)std::min<u64>(len, part.second - off);
            Bytes b;
            if (!v_.read(part.first, off, n, b)) return false;
            out.insert(out.end(), b.begin(), b.end());
            len -= n;
            off = 0;
        }
        return !len;
    }

    Volume& v_;
    std::vector<std::pair<std::string, u64>> parts_;
    std::vector<u16> table_;                          // where each block of the disc is; empty: a plain image
    u32 start_ = 0;
    int shift_ = 0;
};

// The title's own key, out of a ticket.
AesDecrypt title_key_of(View ticket, const u8 common_key[16]) {
    ticket.need(0, 0x2A4);
    if (ticket.r8(0x1F1) != 0) throw Error("made with another key than this console's");
    u8 iv[16] = {}, key[16];
    std::memcpy(iv, ticket.p + 0x1DC, 8);             // the title's number
    std::memcpy(key, ticket.p + 0x1BF, 16);
    AesDecrypt(common_key).cbc(iv, key, 16);
    return AesDecrypt(key);
}

// A disc's game partition, decrypted: clusters of 32 KB, a block of check sums at the head of each.
class Partition {
public:
    Partition(Image& image, const u8 common_key[16]) : image_(image), at_(find(image)), key_(ticket(image, at_, common_key)) {
        Bytes b;
        if (!image_.read(at_ + 0x2B8, 4, b)) throw Error("a cut-off disc image");
        data_ = at_ + ((u64)View(b).r32(0) << 2);
    }

    Bytes read(u64 off, u32 len) {
        Bytes out;
        while (len) {
            const u64 cluster = off / kClusterData;
            const u32 within = (u32)(off % kClusterData), n = std::min(len, kClusterData - within);
            if (cluster != held_) {
                Bytes raw;
                if (!image_.read(data_ + cluster * kCluster, kCluster, raw)) throw Error("a cut-off disc image");
                plain_.assign(raw.begin() + 0x400, raw.end());
                key_.cbc(raw.data() + 0x3D0, plain_.data(), plain_.size());
                held_ = cluster;
            }
            out.insert(out.end(), plain_.begin() + within, plain_.begin() + within + n);
            off += n;
            len -= n;
        }
        return out;
    }

private:
    static u64 find(Image& image) {
        Bytes groups;
        if (!image.read(0x40000, 32, groups)) throw Error("no partitions");
        for (int g = 0; g < 4; g++) {
            const u32 count = View(groups).r32(g * 8);
            const u64 table = (u64)View(groups).r32(g * 8 + 4) << 2;
            Bytes t;
            if (!count || count > 64 || !image.read(table, count * 8, t)) continue;
            for (u32 i = 0; i < count; i++)
                if (View(t).r32(i * 8 + 4) == 0) return (u64)View(t).r32(i * 8) << 2;    // the game's
        }
        throw Error("no game partition");
    }
    static AesDecrypt ticket(Image& image, u64 at, const u8 common_key[16]) {
        Bytes b;
        if (!image.read(at, 0x2A4, b)) throw Error("a cut-off disc image");
        return title_key_of(View(b), common_key);
    }

    Image& image_;
    u64 at_, data_ = 0, held_ = ~0ull;
    AesDecrypt key_;
    Bytes plain_;
};

// opening.bnr, from the root of the partition's table of files.
Bytes disc_banner(Partition& p) {
    const Bytes boot = p.read(0x420, 16);
    const u64 table = (u64)View(boot).r32(4) << 2, size = (u64)View(boot).r32(8) << 2;
    if (!size || size > (8u << 20)) throw Error("no table of files");
    const Bytes fst = p.read(table, (u32)size);
    const View f(fst);
    const u32 entries = f.r32(8);
    f.need(0, (size_t)entries * 12);
    const size_t names = (size_t)entries * 12;
    for (u32 i = 1; i < entries;) {
        const size_t o = i * 12;
        const bool folder = f.r8(o) != 0;
        if (folder) { i = std::max(i + 1, f.r32(o + 8)); continue; }      // past all that is in it
        if (lower(f.str(names + f.r24(o + 1))) == "opening.bnr") {
            const u32 len = f.r32(o + 8);
            if (len > kBannerRoom) break;
            return p.read((u64)f.r32(o + 4) << 2, len);
        }
        i++;
    }
    throw Error("no banner on the disc");
}

// A WAD's parts, one after another, each from a multiple of 64.
struct Wad {
    u64 title = 0;
    u32 ticket_at = 0, ticket_len = 0, tmd_at = 0, tmd_len = 0, data_at = 0;
};

u32 up(u32 n) { return (n + 63) & ~63u; }

bool wad_layout(Volume& v, const std::string& path, Wad& w) {
    Bytes head;
    if (!v.read(path, 0, 0x20, head)) return false;
    const View h(head);
    if (h.r32(0) != 0x20 || (h.r16(4) != 0x4973 && h.r16(4) != 0x6962)) return false;       // "Is" or "ib"
    const u32 certs = h.r32(8), crl = h.r32(12);
    w.ticket_len = h.r32(16);
    w.tmd_len = h.r32(20);
    if (certs > 0x10000 || crl > 0x10000 || w.ticket_len > 0x10000 || w.tmd_len > 0x10000) return false;
    w.ticket_at = up(0x20) + up(certs) + up(crl);
    w.tmd_at = w.ticket_at + up(w.ticket_len);
    w.data_at = w.tmd_at + up(w.tmd_len);
    Bytes t;
    if (w.tmd_len < 0x1E4 || !v.read(path, w.tmd_at + 0x18C, 8, t)) return false;
    w.title = View(t).r64(0);
    return true;
}

// The content numbered 0 is the banner. `most`: no more than this of it, from its start.
Bytes wad_banner(Volume& v, const std::string& path, const u8 common_key[16], u32 most) {
    Wad w;
    Bytes ticket, tmd;
    if (!wad_layout(v, path, w) || !v.read(path, w.ticket_at, w.ticket_len, ticket) || !v.read(path, w.tmd_at, w.tmd_len, tmd)) throw Error("not a WAD");
    const View t(tmd);
    u64 at = w.data_at;
    for (u32 i = 0; i < t.r16(0x1DE); i++) {
        const size_t o = 0x1E4 + i * 36;
        const u64 size = t.r64(o + 8), padded = (size + 63) & ~63ull;
        if (t.r16(o + 4) != 0) { at += padded; continue; }
        if (size > kBannerRoom) break;
        const u32 want = (u32)std::min<u64>(size, most), whole = (want + 15) & ~15u;
        Bytes b;
        if (!v.read(path, at, whole, b)) throw Error("a cut-off WAD");
        u8 iv[16] = {};                               // the content's index, which is 0
        title_key_of(View(ticket), common_key).cbc(iv, b.data(), b.size());
        b.resize(want);
        return b;
    }
    throw Error("no banner in the WAD");
}

std::string without_spaces(std::string s) {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

std::string code_of(u64 title) {
    std::string c;
    for (int k = 24; k >= 0; k -= 8) { const char x = (char)(title >> k); c += x > 32 && x < 127 ? x : '?'; }
    return c;
}

// One file, if it is a backup of a kind the menu can show.
bool look_at(Volume& v, int which, const std::string& path, const std::string& file, Backup& b) {
    const std::string l = lower(file);
    b = Backup();
    b.volume = which;
    b.path = path;
    b.name = file.substr(0, file.rfind('.'));
    try {
        if (ends_with(l, ".wad")) {
            Wad w;
            if (!wad_layout(v, path, w)) return false;
            const u32 type = (u32)(w.title >> 32);
            if (type != 0x00010001 && type != 0x00010004 && type != 0x00010008) return false;    // channels
            b.disc = false;
            b.code = code_of(w.title);
            b.key = fmt("wad:%016llx", (unsigned long long)w.title);
            return true;
        }
        if (!ends_with(l, ".wbfs") && !ends_with(l, ".iso")) return false;
        Image image(v, path);
        Bytes head;
        if (!image.read(0, 0x60, head) || View(head).r32(0x18) != kDiscMagic) return false;      // not a Wii disc
        const std::string id((const char*)head.data(), 6);
        for (const char c : id) if (c <= ' ' || c > '~') return false;
        const std::string title = without_spaces(View(head).str(0x20, 0x40));
        if (!title.empty()) b.name = title;
        b.code = id.substr(0, 4);
        b.key = "game:" + id;
        return true;
    } catch (const Error&) { return false; }
}

void look_in(Volume& v, int which, const std::string& dir, int deeper, std::vector<Backup>& out) {
    std::vector<Volume::Entry> entries = v.entries(dir);
    std::sort(entries.begin(), entries.end(), [](const Volume::Entry& a, const Volume::Entry& b) { return lower(a.name) < lower(b.name); });
    for (const Volume::Entry& e : entries) {
        const std::string path = dir + "/" + e.name;
        if (e.folder) { if (deeper) look_in(v, which, path, deeper - 1, out); continue; }
        Backup b;
        if (look_at(v, which, path, e.name, b)) out.push_back(std::move(b));
    }
}

}  // namespace

std::vector<Backup> find_backups(Volume& v, int which) {
    std::vector<Backup> out;
    for (const char* dir : {"/wbfs", "/games", "/wad"}) look_in(v, which, dir, 2, out);
    return out;
}

Bytes read_banner(Volume& v, const Backup& b, const u8 common_key[16]) {
    if (!b.disc) return wad_banner(v, b.path, common_key, kBannerRoom);
    Image image(v, b.path);
    Partition p(image, common_key);
    return disc_banner(p);
}

bool map_disc(Volume& v, Disk& disk, const std::string& path, DiscMap& out, std::string& why) {
    out = DiscMap();
    try {
        const Image image(v, path);
        // The file's own sectors, its parts one after another.
        FileMap whole;
        u64 bytes = 0;
        for (const auto& part : image.parts()) {
            FileMap m;
            if (!disk.map(part.first, m)) { why = "where it lies on the drive could not be followed"; return false; }
            if (bytes % disk.sector_size()) { why = "a part of it ends in the middle of a sector"; return false; }
            whole.runs.insert(whole.runs.end(), m.runs.begin(), m.runs.end());
            bytes += m.size;
        }
        const u32 ssize = disk.sector_size();
        const u64 sectors = (bytes + ssize - 1) / ssize;
        out.sector_size = ssize;
        // `count` sectors of the file from `from`, as sectors of the disc from `at`.
        size_t run = 0;
        u64 run_start = 0;                            // the file's sector the run begins at
        auto put = [&](u64 at, u64 from, u64 count) {
            if (from < run_start) { run = 0; run_start = 0; }
            while (count && run < whole.runs.size()) {
                const FileMap::Run& r = whole.runs[run];
                if (from >= run_start + r.count) { run_start += r.count; run++; continue; }
                const u32 within = (u32)(from - run_start), n = (u32)std::min<u64>(count, r.count - within);
                DiscMap::Run next{(u32)at, r.sector + within, n};
                if (r.sector == kNowhere) {}              // kept nowhere: noughts, as d2x reads what is left out
                else if (!out.runs.empty() && out.runs.back().at + out.runs.back().count == next.at && out.runs.back().sector + out.runs.back().count == next.sector)
                    out.runs.back().count += n;
                else out.runs.push_back(next);
                at += n;
                from += n;
                count -= n;
            }
        };
        if (image.table().empty()) {
            put(0, 0, sectors);
            out.size = (u32)sectors;
        } else {
            const u64 block = (1ull << image.block_shift()) / ssize;
            for (size_t i = 0; i < image.table().size(); i++) {
                const u64 from = image.table()[i] * block;
                if (image.table()[i] && from < sectors) put(i * block, from, std::min(block, sectors - from));
            }
            out.size = (u32)(143432ull * 2 * kCluster / ssize);       // the biggest disc there is
        }
        if (out.runs.empty()) { why = "there is nothing in it"; return false; }
        if (out.runs.size() > kMostRuns) { why = "it is in too many pieces on the drive"; return false; }
        return true;
    } catch (const Error& e) { why = e.what(); return false; }
}

std::shared_ptr<const Bytes> BackupSource::banner(const Backup& b) {
    const std::string of = fmt("%d:", b.volume) + b.path;
    if (of == last_key_ && last_) return last_;
    Volume* v = volume ? volume(b.volume) : nullptr;
    u8 key[16];
    if (!v || !common_key || !common_key(key)) return nullptr;
    try { last_ = std::make_shared<const Bytes>(read_banner(*v, b, key)); }
    catch (const Error&) { return nullptr; }
    last_key_ = of;
    return last_;
}

bool BackupSource::load(const Backup& b, int language, Channel& c) {
    const std::shared_ptr<const Bytes> data = banner(b);
    if (!data) return false;
    c.key = b.key;
    c.code = b.code;
    c.path = b.path;
    c.startable = b.disc && can_play;                 // nothing can start a WAD yet
    try { if (!parse_banner(View(*data), language, c)) return false; }
    catch (const Error&) { return false; }
    if (c.name.empty()) c.name = b.name;
    const Backup copy = b;
    c.load = [this, copy] { return banner(copy); };
    return true;
}

std::vector<Channel> BackupSource::channels(Nand&, int language) {
    std::vector<Channel> out;
    if (!library) return out;
    for (const Library::Added& a : library->added()) {
        Backup b;
        b.disc = a.key.compare(0, 5, "game:") == 0;
        b.volume = a.volume;
        b.path = a.path;
        b.key = a.key;
        b.code = b.disc && a.key.size() >= 9 ? a.key.substr(5, 4) : "????";
        if (!b.disc && a.key.size() == 20) b.code = code_of(std::strtoull(a.key.c_str() + 4, nullptr, 16));
        const size_t slash = a.path.rfind('/');
        b.name = a.path.substr(slash + 1);
        Channel c;
        if (load(b, language, c)) out.push_back(std::move(c));     // a drive that is not there: nothing
    }
    return out;
}

}  // namespace mnw
