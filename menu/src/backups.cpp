#include "backups.h"

#include "compress.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "aes.h"
#include "channel_art.h"
#include "gc_save.h"
#include "tr.h"
#include "titles.h"

namespace mnw {

const char* const kVolumeNames[kVolumes] = {"SD card", "USB drive"};

namespace {

constexpr u32 kDiscMagic = 0x5D1C9EA3;                // at 0x18 of a Wii disc
constexpr u32 kGcMagic = 0xC2339F3D;                  // at 0x1C of a GameCube disc
constexpr u32 kCluster = 0x8000, kClusterData = 0x7C00;
// The two sizes a Wii disc comes in, and where d2x looks to tell them apart: it takes a list that
// reaches that far for a dual-layer disc.
constexpr u64 kOneLayer = 143432ull * kCluster, kTwoLayers = 2 * kOneLayer, kLayerProbe = 0x11C000000ull;
constexpr u32 kBannerRoom = 24u << 20;

// A disc's image: one file as the disc is, or a WBFS file, which keeps only the parts the disc uses
// and may be cut into .wbfs, .wbf1, .wbf2...
class Image {
public:
    Image(Volume& v, const std::string& path) : v_(v) {
        const std::string l = lower(path);
        if (ends_with(l, ".ciso") || ends_with(l, ".cso")) { read_ciso(path); return; }
        if (!ends_with(l, ".wbfs")) { parts_.push_back({path, ~0ull}); return; }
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
        if (!ciso_.empty()) return read_kept(off, len, out);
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
    // A CISO file: a map of the disc's 2 MB blocks, then those of them that have anything in them, in
    // order. Only that block size, which is all Nintendont takes.
    static constexpr u32 kCisoHead = 0x8000, kCisoBlock = 2u << 20, kCisoBlocks = 1024;
    void read_ciso(const std::string& path) {
        parts_.push_back({path, ~0ull});
        Bytes head;
        if (!file(0, 8 + kCisoBlocks, head) || std::memcmp(head.data(), "CISO\0\0\x20\0", 8)) throw Error("not a CISO file");
        u32 kept = 0;
        for (u32 i = 0; i < kCisoBlocks; i++) ciso_.push_back(head[8 + i] ? ++kept : 0);
        u64 size = 0;                                 // the last block may stop short
        if (!kept || !v_.size(path, size) || size <= kCisoHead + (u64)(kept - 1) * kCisoBlock) throw Error("the file is incomplete");
    }
    bool read_kept(u64 off, u32 len, Bytes& out) {
        out.assign(len, 0);
        for (u32 done = 0; done < len;) {
            const u64 at = off + done, block = at / kCisoBlock, within = at % kCisoBlock;
            const u32 n = (u32)std::min<u64>(len - done, kCisoBlock - within);
            if (block >= ciso_.size()) return false;
            if (ciso_[block]) {
                Bytes b;
                if (!file(kCisoHead + (u64)(ciso_[block] - 1) * kCisoBlock + within, n, b)) return false;
                std::copy(b.begin(), b.end(), out.begin() + done);
            }
            done += n;
        }
        return true;
    }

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
    std::vector<u32> ciso_;                           // of a CISO file: which of those kept each block is, from 1
    u32 start_ = 0;
    int shift_ = 0;
};

// The title's own key, out of a ticket.
AesDecrypt title_key_of(View ticket, const u8 common_key[16]) {
    ticket.need(0, 0x2A4);
    // Which key: 0 the ordinary one, 1 the Korean, 2 the vWii's. Many WADs have rubbish there, which WAD
    // managers take for 0; the check sums tell if that was wrong.
    const u8 which = ticket.r8(0x1F1);
    if (which == 1 || which == 2) throw Error("made with another key than this console's");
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
                check(raw);
                held_ = cluster;
            }
            out.insert(out.end(), plain_.begin() + within, plain_.begin() + within + n);
            off += n;
            len -= n;
        }
        return out;
    }

public:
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

private:
    // The head of a cluster has the SHA-1 of each KB of its data, as the drive checks them.
    void check(const Bytes& raw) const {
        Bytes head(raw.begin(), raw.begin() + 0x270);
        const u8 iv[16] = {};
        key_.cbc(iv, head.data(), head.size());
        for (size_t i = 0; i < 31; i++) {
            u8 sum[20];
            sha1(plain_.data() + i * 0x400, 0x400, sum);
            if (std::memcmp(sum, head.data() + i * 20, 20)) throw Error("the file is damaged");
        }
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

// Whether all of the disc the file says it has is there: not a copy cut short, or with a part missing.
void check_whole(Volume& v, Image& image, const std::string& path) {
    u64 bytes = 0;
    if (image.table().empty()) {                      // a plain image reaches the end of the game's partition
        const u64 at = Partition::find(image);
        Bytes b;
        if (!v.size(path, bytes) || !image.read(at + 0x2B8, 8, b) || at + (((u64)View(b).r32(0) + View(b).r32(4)) << 2) > bytes)
            throw Error("the file is incomplete");
        return;
    }
    for (const auto& part : image.parts()) bytes += part.second;
    for (const u16 block : image.table())
        if (block && ((u64)block << image.block_shift()) >= bytes) throw Error("the file is incomplete");
}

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

// The disc in the drive as a file on a volume, for what reads disc images. It gives whole sectors.
struct DriveVolume : Volume {
    DiscReader& disc;
    explicit DriveVolume(DiscReader& d) : disc(d) {}
    std::vector<Entry> entries(const std::string&) override { return {}; }
    bool size(const std::string&, u64& bytes) override { bytes = kTwoLayers; return true; }
    bool read(const std::string&, u64 off, u32 len, Bytes& out) override {
        const u64 from = off & ~0x7FFull;
        Bytes sectors((size_t)((off + len - from + 0x7FF) & ~0x7FFull));
        if (!disc.read(from, (u32)sectors.size(), sectors.data())) return false;
        out.assign(sectors.begin() + (size_t)(off - from), sectors.begin() + (size_t)(off - from) + len);
        return true;
    }
};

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

// The content numbered 0 is the banner.
Bytes wad_banner(Volume& v, const std::string& path, const u8 common_key[16]) {
    Wad w;
    Bytes ticket, tmd;
    if (!wad_layout(v, path, w) || !v.read(path, w.ticket_at, w.ticket_len, ticket) || !v.read(path, w.tmd_at, w.tmd_len, tmd)) throw Error("not a WAD");
    const View t(tmd);
    u64 at = w.data_at, end = w.data_at, bytes = 0;
    for (u32 i = 0; i < t.r16(0x1DE); i++) {
        end = ((end + 63) & ~63ull) + t.r64(0x1E4 + i * 36 + 8);
    }
    if (!v.size(path, bytes) || end > bytes) throw Error("the file is incomplete");
    for (u32 i = 0; i < t.r16(0x1DE); i++) {
        const size_t o = 0x1E4 + i * 36;
        const u64 size = t.r64(o + 8), padded = (size + 63) & ~63ull;
        if (t.r16(o + 4) != 0) { at += padded; continue; }
        if (size > kBannerRoom) break;
        const u32 want = (u32)size, whole = (want + 15) & ~15u;
        Bytes b;
        if (!v.read(path, at, whole, b)) throw Error("a cut-off WAD");
        u8 iv[16] = {};                               // the content's index, which is 0
        title_key_of(View(ticket), common_key).cbc(iv, b.data(), b.size());
        b.resize(want);
        u8 sum[20];
        sha1(b.data(), b.size(), sum);
        t.need(o + 16, 20);
        if (std::memcmp(sum, t.p + o + 16, 20)) throw Error("the file is damaged");
        return b;
    }
    throw Error("no banner in the WAD");
}

// A part of a WAD: where it lies in the file, and what the description says of it.
struct WadPart { u64 at, size; u16 index; u8 sum[20]; };

std::string without_spaces(std::string s) {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

std::string code_of(u64 title) {
    std::string c;
    for (int k = 24; k >= 0; k -= 8) { const char x = (char)(title >> k); c += x > 32 && x < 127 ? x : '?'; }
    return c;
}

// One that is named as a backup and cannot be read as one: listed, so that it is known why.
bool damaged(Backup& b) {
    b.damaged = true;
    b.key = fmt("bad:%d:", b.volume) + b.path;
    return true;
}

// One file, if it is a backup of a kind the menu can show.
bool look_at(Volume& v, int which, const std::string& path, const std::string& file, Backup& b) {
    const std::string l = lower(file);
    b = Backup();
    b.volume = which;
    b.path = path;
    b.name = file.substr(0, file.rfind('.'));
    const bool wad = ends_with(l, ".wad"), wbfs = ends_with(l, ".wbfs"), gcm = ends_with(l, ".gcm");
    const bool ciso = ends_with(l, ".ciso") || ends_with(l, ".cso");     // GameCube discs only
    // Names starting with a dot are what a computer leaves beside files (macOS: "._Game.wbfs").
    if (file[0] == '.' || (!wad && !wbfs && !gcm && !ciso && !ends_with(l, ".iso"))) return false;
    b.kind = wad ? Backup::kWad : Backup::kDisc;
    try {
        if (wad) {
            Wad w;
            if (!wad_layout(v, path, w)) return damaged(b);
            const u32 type = (u32)(w.title >> 32);
            if (type != 0x00010001 && type != 0x00010004 && type != 0x00010008) return false;    // channels
            b.code = code_of(w.title);
            b.key = fmt("wad:%016llx", (unsigned long long)w.title);
            return true;
        }
        Image image(v, path);
        Bytes head;
        if (!image.read(0, 0x60, head)) return wbfs && damaged(b);
        const bool gamecube = !wbfs && View(head).r32(0x1C) == kGcMagic;
        if (!gamecube && ciso) return false;
        if (!gamecube && View(head).r32(0x18) != kDiscMagic) return wbfs && damaged(b);   // not a disc's
        const std::string id((const char*)head.data(), 6);
        for (const char c : id) if (c <= ' ' || c > '~') return damaged(b);
        const std::string title = without_spaces(View(head).str(0x20, 0x40));
        if (!title.empty()) b.name = title;
        b.code = id.substr(0, 4);
        b.key = "game:" + id;
        if (gamecube) {
            // A second disc kept beside the first as Nintendont wants it goes with that one.
            if (l == "disc2.iso" || l == "disc2.gcm" || l == "disc2.ciso" || l == "disc2.cso") return false;
            b.kind = Backup::kGameCube;
            b.key = "gc:" + id;
            if (head[6]) b.key += fmt("_%d", head[6] + 1);
        }
        return true;
    } catch (const std::exception&) { return damaged(b); }
}

// --- GameCube games and apps: channels made here ----------------------------------------

// Windows' Western characters, as GameCube discs outside Japan have their names. A Japanese disc's are
// Shift-JIS, which is not read here: then "" unless they are plain.
std::string disc_words(View v, size_t at, size_t room, bool japanese) {
    std::string out;
    v.need(at, room);
    for (size_t i = 0; i < room && v.p[at + i]; i++) {
        const u8 c = v.p[at + i];
        if (japanese && c >= 0x80) return "";
        put_utf8(out, c < 0x20 ? ' ' : c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// The picture and the names in a GameCube disc's opening.bnr.
bool gc_art(Volume& v, const std::string& path, int language, Art& art) {
    try {
        Image image(v, path);
        Bytes head, at;
        if (!image.read(0, 8, head) || !image.read(0x424, 8, at)) return false;
        const u32 table = View(at).r32(0), size = View(at).r32(4);
        Bytes fst;
        if (size < 12 || size > (4u << 20) || !image.read(table, size, fst)) return false;
        const View f(fst);
        const u32 entries = f.r32(8);
        f.need(0, (size_t)entries * 12);
        const size_t names = (size_t)entries * 12;
        for (u32 i = 1; i < entries;) {
            const size_t o = i * 12;
            if (f.r8(o)) { i = std::max(i + 1, f.r32(o + 8)); continue; }
            if (lower(f.str(names + f.r24(o + 1))) != "opening.bnr") { i++; continue; }
            const u32 len = f.r32(o + 8);
            Bytes b;
            if (len < 0x1960 || len > 0x10000 || !image.read(f.r32(o + 4), len, b)) return false;
            const View bnr(b);
            const bool many = bnr.tag(0, "BNR2");
            if (!many && !bnr.tag(0, "BNR1")) return false;
            art.picture = disc_banner_picture(b.data() + 0x20);
            // A European disc has its words six times over, from English to Dutch.
            const size_t words = 0x1820 + (many && language >= 1 && language <= 6 && len >= 0x1FE0 ? (language - 1) * 0x140 : 0);
            const bool japanese = !many && head.size() == 8 && head[3] == 'J';
            art.title = disc_words(bnr, words + 0x40, 0x40, japanese);
            if (art.title.empty()) art.title = disc_words(bnr, words, 0x20, japanese);
            return true;
        }
    } catch (const Error&) {}
    return false;
}

// What is between <tag> and </tag>, on one line.
std::string xml_words(const std::string& xml, const std::string& tag, size_t& from) {
    const size_t open = xml.find("<" + tag, from);
    if (open == std::string::npos) return from = std::string::npos, "";
    const size_t a = xml.find('>', open), b = xml.find("</" + tag + ">", open);
    if (a == std::string::npos || b == std::string::npos || b <= a) return from = std::string::npos, "";
    from = b + tag.size() + 3;
    std::string in = xml.substr(a + 1, b - a - 1);
    if (!in.compare(0, 9, "<![CDATA[") && in.size() >= 12) in = in.substr(9, in.size() - 12);
    std::string out;
    for (size_t i = 0; i < in.size(); i++) {
        char c = in[i];
        if (c == '&') {
            static const std::pair<const char*, char> kNamed[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
            for (const auto& e : kNamed)
                if (!in.compare(i, std::strlen(e.first), e.first)) { c = e.second; i += std::strlen(e.first) - 1; break; }
        }
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if (c != ' ' || (!out.empty() && out.back() != ' ')) out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}
std::string xml_words(const std::string& xml, const std::string& tag) {
    size_t from = 0;
    return xml_words(xml, tag, from);
}

std::string folder_of(const std::string& path) { return path.substr(0, path.rfind('/')); }
std::string last_of(const std::string& path) { return path.substr(path.rfind('/') + 1); }

std::string meta_of(Volume& v, const std::string& folder) {
    Bytes b;
    std::uint64_t size = 0;
    if (!v.size(folder + "/meta.xml", size) || !size || size > 0x10000 || !v.read(folder + "/meta.xml", 0, (u32)size, b)) return "";
    return std::string(b.begin(), b.end());
}

void find_apps(Volume& v, int which, std::vector<Backup>& out) {
    std::vector<Volume::Entry> entries = v.entries("/apps");
    std::sort(entries.begin(), entries.end(), [](const Volume::Entry& a, const Volume::Entry& b) { return lower(a.name) < lower(b.name); });
    for (const Volume::Entry& e : entries) {
        if (!e.folder || e.name.empty() || e.name[0] == '.' || lower(e.name) == "menewii") continue;
        const std::string folder = "/apps/" + e.name;
        Backup b;
        b.kind = Backup::kApp;
        b.volume = which;
        std::uint64_t size = 0;
        for (const char* name : {"/boot.dol", "/boot.elf"})
            if (b.path.empty() && v.size(folder + name, size)) b.path = folder + name;
        if (b.path.empty()) continue;
        b.name = xml_words(meta_of(v, folder), "name");
        if (b.name.empty()) b.name = e.name;
        b.key = "app:" + lower(e.name);
        std::replace(b.key.begin(), b.key.end(), ' ', '_');        // the menu's record ends a key at a space
        out.push_back(std::move(b));
    }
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
    find_apps(v, which, out);
    return out;
}

int find_nintendont(const std::function<Volume*(int)>& volume) {
    for (int i = 0; volume && i < kVolumes; i++) {
        std::uint64_t size = 0;
        Volume* v = volume(i);
        if (v && v->size(kNintendont, size)) return i;
    }
    return -1;
}

// NIN_CFG, from Nintendont's common/include/CommonConfig.h: 548 bytes, the words big-endian. Its loader
// takes it as the second of the words it is started with, and boots at once with the bit kAutoBoot.
Bytes nintendont_settings(const Bytes& saved, int which, const std::string& path, const u8 game_id[4], bool card_in_slot) {
    constexpr size_t kSize = 548, kConfig = 8, kPath = 20, kPathRoom = 255, kCheatPath = 275, kMaxPads = 532, kGameId = 536, kBlocks = 540;
    constexpr u32 kMagic = 0x01070CF6, kVersion = 11;
    constexpr u32 kEmulateCard = 1u << 3, kOwnCheats = 1u << 4, kDebugWait = 1u << 2, kAutoBoot = 1u << 7, kUseUsb = 1u << 10;
    auto set = [](Bytes& b, size_t at, u32 v) { for (int i = 0; i < 4; i++) b[at + i] = (u8)(v >> (24 - 8 * i)); };
    Bytes b;
    // What the user chose in Nintendont, where it has kept it in the shape this one is.
    if (saved.size() == kSize && View(saved).r32(0) == kMagic && View(saved).r32(4) == kVersion && View(saved).r32(kMaxPads) <= 4) b = saved;
    else {
        b.assign(kSize, 0);
        set(b, 0, kMagic);
        set(b, 4, kVersion);
        set(b, kConfig, kEmulateCard);                // saves on the card or drive: a real Memory Card is left alone
        set(b, 16, ~0u);                              // the language: by the disc and the console
        set(b, kMaxPads, 4);
        b[kBlocks] = 2;                               // 251 blocks
    }
    u32 config = View(b).r32(kConfig);
    config = (config & ~(kOwnCheats | kDebugWait | kUseUsb)) | kAutoBoot | (which ? kUseUsb : 0);
    if (!card_in_slot) config |= kEmulateCard;
    if (b[kBlocks] > 5) b[kBlocks] = 2;
    set(b, kConfig, config);
    std::fill(b.begin() + kPath, b.begin() + kCheatPath + kPathRoom, 0);
    std::memcpy(&b[kPath], path.data(), std::min(path.size(), kPathRoom - 1));
    std::memcpy(&b[kGameId], game_id, 4);
    return b;
}

std::vector<std::string> app_arguments(Volume& v, const std::string& folder) {
    const std::string meta = meta_of(v, folder);
    std::vector<std::string> out;
    size_t from = meta.find("<arguments>");
    if (from != std::string::npos) from += 11;
    const size_t end = meta.find("</arguments>");
    while (from != std::string::npos && end != std::string::npos) {
        const std::string word = xml_words(meta, "arg", from);
        if (from == std::string::npos || from > end) break;
        out.push_back(word);
    }
    return out;
}

bool disc_header(Volume& v, const std::string& path, u8 head[8]) {
    try {
        Image image(v, path);
        Bytes b;
        if (!image.read(0, 8, b) || b.size() != 8) return false;
        std::memcpy(head, b.data(), 8);
        return true;
    } catch (const Error&) { return false; }
}

Bytes read_banner(Volume& v, const Backup& b, const u8 common_key[16]) {
    if (b.kind == Backup::kWad) return wad_banner(v, b.path, common_key);
    Image image(v, b.path);
    check_whole(v, image, b.path);
    Partition p(image, common_key);
    return disc_banner(p);
}

Bytes drive_banner(DiscReader& disc, const u8 common_key[16]) {
    DriveVolume v(disc);
    Image image(v, "drive.iso");                      // a plain one: the disc as it is
    Partition p(image, common_key);
    return disc_banner(p);
}

bool map_disc(Volume& v, Disk& disk, const std::string& path, DiscMap& out, std::string& why) {
    out = DiscMap();
    try {
        u64 size = 0;
        if (!v.size(path, size)) { why = "the file is no longer there"; return false; }
        Image image(v, path);
        check_whole(v, image, path);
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
        // How long a disc d2x is told it has matters: a game reads past the end of a single-layer
        // disc to see that the drive refuses, and says the drive is not a real one if it does not.
        bool two_layers;
        u64 end;                                      // of what the list covers, in the disc's sectors
        if (image.table().empty()) {
            put(0, 0, sectors);
            two_layers = bytes > kLayerProbe;
            end = sectors;
        } else {
            const u64 block = (1ull << image.block_shift()) / ssize;
            u64 last = 0;
            for (size_t i = 0; i < image.table().size(); i++) {
                const u64 from = image.table()[i] * block;
                if (!image.table()[i] || from >= sectors) continue;
                put(i * block, from, std::min(block, sectors - from));
                last = i;
            }
            two_layers = last * block * ssize >= kOneLayer;
            end = std::min((last + 1) * block, kTwoLayers / ssize);
        }
        out.size = (u32)(two_layers ? end : kOneLayer / ssize);
        while (!out.runs.empty() && out.runs.back().at >= out.size) out.runs.pop_back();
        if (!out.runs.empty()) out.runs.back().count = std::min(out.runs.back().count, out.size - out.runs.back().at);
        if (out.runs.empty()) { why = "there is nothing in it"; return false; }
        if (out.runs.size() > kMostRuns) { why = "it is in too many pieces on the drive"; return false; }
        return true;
    } catch (const Error& e) { why = e.what(); return false; }
}

bool is_program(const u8* head, u64 size) {
    if (size < 0x100 || size > kMostProgram) return false;
    const View h(head, 0x100);
    const u32 entry = h.r32(0xE0);
    bool entered = false;
    for (int i = 0; i < 18; i++) {                    // 7 of code, then 11 of data
        const u32 off = h.r32(i * 4), at = h.r32(0x48 + i * 4), len = h.r32(0x90 + i * 4);
        if (!len) continue;
        if (off < 0x100 || off > size || len > size - off) return false;
        const u64 end = (u64)at + len;
        if (!((at >= kProgramLow && end <= kProgramHigh) || (at >= kProgramLow2 && end <= kProgramHigh2))) return false;
        if (i < 7 && entry >= at && entry < end) entered = true;
    }
    return entered;
}

bool to_program(Bytes& file) {
    try {
        const View e(file);
        if (file.size() > kMostProgram) return false;
        if (!(file.size() > 0x34 && e.tag(0, "\x7F" "ELF"))) return file.size() >= 0x100 && is_program(file.data(), file.size());
        if (e.r8(4) != 1 || e.r8(5) != 2) return false;          // 32 bits, big-endian
        const u32 table = e.r32(0x1C), each = e.r16(0x2A), count = e.r16(0x2C);
        u32 head[64] = {};                                       // the .dol's: offsets, places, lengths, noughts, entry
        int code = 0, data = 7;
        u32 low = ~0u, high = 0;
        Bytes out(0x100, 0);
        for (u32 i = 0; i < count; i++) {
            const size_t o = table + (size_t)i * each;
            if (e.r32(o) != 1) continue;                         // only what is loaded
            const u32 off = e.r32(o + 4), at = e.r32(o + 8), len = e.r32(o + 16), all = e.r32(o + 20);
            if (all > len) { low = std::min(low, at + len); high = std::max(high, at + all); }
            if (!len) continue;
            int slot;
            if ((e.r32(o + 24) & 1) && code < 7) slot = code++;
            else if (data < 18) slot = data++;
            else return false;
            e.need(off, len);
            head[slot] = (u32)out.size();
            head[18 + slot] = at;
            head[36 + slot] = len;
            out.insert(out.end(), file.begin() + off, file.begin() + off + len);
            out.resize((out.size() + 31) & ~(size_t)31);
        }
        if (high > low) { head[54] = low; head[55] = high - low; }
        head[56] = e.r32(0x18);
        for (int i = 0; i < 57; i++)
            for (int k = 0; k < 4; k++) out[i * 4 + k] = (u8)(head[i] >> (24 - 8 * k));
        file = std::move(out);
        return is_program(file.data(), file.size());
    } catch (const Error&) { return false; }
}

bool app_program(Volume& card, const std::string& folder, Bytes* dol) {
    for (const char* name : {"/boot.dol", "/boot.elf"}) {
        const std::string path = folder + name;
        std::uint64_t size = 0;
        if (!card.size(path, size)) continue;
        return !dol || (size <= kMostProgram && card.read(path, 0, (u32)size, *dol) && to_program(*dol));
    }
    return false;
}

bool wad_channel(Volume& v, const std::string& path) {
    Wad w;
    Bytes count;
    return wad_layout(v, path, w) && w.title >> 32 == 0x00010001 && v.read(path, w.tmd_at + 0x1DE, 2, count) && View(count).r16(0) >= 2;
}

namespace {
// One of a WAD's contents, decrypted, written to the card a piece at a time. Its check sum must agree.
bool unpack_part(Volume& from, const std::string& path, const WadPart& part, const AesDecrypt& key, CardStore& store, const std::string& to) {
    constexpr u32 kPiece = 0x10000;
    if (!store.create(to)) return false;
    u8 iv[16] = {(u8)(part.index >> 8), (u8)part.index}, sum[20];
    Sha1 sha;
    Bytes piece;
    bool ok = true;
    for (u64 done = 0; ok && done < part.size; done += kPiece) {
        const u32 n = (u32)std::min<u64>(kPiece, part.size - done), whole = (n + 15) & ~15u;
        ok = from.read(path, part.at + done, whole, piece);
        if (!ok) break;
        u8 next[16];                                   // the piece's last block, still encrypted
        std::memcpy(next, piece.data() + whole - 16, 16);
        key.cbc(iv, piece.data(), whole);
        std::memcpy(iv, next, 16);
        sha.add(piece.data(), n);
        ok = store.write((u32)done, piece.data(), n);
    }
    ok = store.close() && ok;
    if (ok) { sha.finish(sum); ok = !std::memcmp(sum, part.sum, 20); }
    if (!ok) store.remove(to);                         // half of one would pass for it next time
    return ok;
}

bool put_file(CardStore& store, const std::string& path, const Bytes& data) {
    if (!store.create(path)) return false;
    const bool ok = store.write(0, data.data(), data.size());
    return store.close() && ok;
}

// The console's list of the parts its titles share: a name and a check sum each.
bool console_has(const Bytes& map, const u8 sum[20]) {
    for (size_t at = 0; at + 28 <= map.size(); at += 28)
        if (!std::memcmp(map.data() + at + 8, sum, 20)) return true;
    return false;
}
}  // namespace

bool wad_unpack(Volume& from, const std::string& path, const u8 common_key[16], Nand& console, Volume& card, CardStore& store, Unpacked& out, std::string& why) {
    try {
        Wad w;
        Bytes ticket, tmd, map;
        std::uint64_t bytes = 0;
        why = "the file could not be read";
        if (!wad_layout(from, path, w) || !from.size(path, bytes) || !from.read(path, w.ticket_at, w.ticket_len, ticket) || !from.read(path, w.tmd_at, w.tmd_len, tmd)) return false;
        const View t(tmd);
        const AesDecrypt key = title_key_of(View(ticket), common_key);
        const std::string ids = fmt("/%08x/%08x", (unsigned)(w.title >> 32), (unsigned)w.title);
        const std::string content = std::string(kEmuNand) + "/title" + ids + "/content/";
        const u16 boot = t.r16(0x1E0);
        console.read("/shared1/content.map", map);
        std::vector<std::pair<WadPart, u32>> parts;       // each with its number
        u64 at = w.data_at, need = 0;
        for (u32 i = 0; i < t.r16(0x1DE); i++) {
            const size_t o = 0x1E4 + i * 36;
            WadPart part{at, t.r64(o + 8), t.r16(o + 4), {}};
            t.need(o + 16, 20);
            std::memcpy(part.sum, t.p + o + 16, 20);
            at = (at + part.size + 63) & ~63ull;
            if (part.at + ((part.size + 15) & ~15ull) > bytes) { why = "the file is incomplete"; return false; }
            if (t.r16(o + 6) & 0x8000) {                  // shared: the console's own copy serves
                if (!console_has(map, part.sum)) { why = "it needs a part of the system that this console does not have"; return false; }
                continue;
            }
            parts.push_back({part, t.r32(o)});
            std::uint64_t there = 0;
            if (!card.size(content + fmt("%08x.app", (unsigned)t.r32(o)), there) || there != part.size) need += part.size;
        }
        if (need + (1u << 20) > store.room()) { why = "there is not enough room on the SD card"; return false; }
        why = "it could not be unpacked onto the SD card";
        const std::string data = std::string(kEmuNand) + "/title" + ids + "/data/";
        // Where the saves go. The folder has to be there; a file made and taken away leaves it.
        if (!put_file(store, data + "new", Bytes(1))) return false;
        store.remove(data + "new");
        ticket[0x1F1] = 0;                                // the rubbish some have there, not kept
        if (!put_file(store, std::string(kEmuNand) + "/ticket" + ids + ".tik", ticket) || !put_file(store, content + "title.tmd", tmd)) return false;
        for (const auto& p : parts) {
            const std::string to = content + fmt("%08x.app", (unsigned)p.second);
            std::uint64_t there = 0;
            if (card.size(to, there) && there == p.first.size) continue;
            if (!unpack_part(from, path, p.first, key, store, to)) return false;
        }
        // The program: by custom the content numbered 1; else the largest that is one, leaving the small
        // loader the console would start, which only an installed title could run, to the last.
        std::sort(parts.begin(), parts.end(), [boot](const std::pair<WadPart, u32>& a, const std::pair<WadPart, u32>& b) {
            auto rank = [boot](const WadPart& p) { return p.index == boot ? 2 : p.index == 1 ? 0 : 1; };
            return rank(a.first) != rank(b.first) ? rank(a.first) < rank(b.first) : a.first.size > b.first.size;
        });
        why = "no program that can be started was found in it";
        for (const auto& p : parts) {
            if (p.first.index == 0 || p.first.size < 0x100 || p.first.size > kMostProgram) continue;
            Bytes file, plain;
            if (!card.read(content + fmt("%08x.app", (unsigned)p.second), 0, (u32)p.first.size, file)) continue;
            try { if (!decompress(View(file), plain).empty()) file.swap(plain); }
            catch (const Error&) { continue; }
            if (file.size() > kMostProgram || !is_program(file.data(), file.size())) continue;
            out.title = w.title;
            out.program = std::move(file);
            return true;
        }
        return false;
    } catch (const std::exception&) { return false; }
}

bool wad_program(Volume& v, const std::string& path, const u8 common_key[16], Bytes* dol) {
    try {
        Wad w;
        Bytes ticket, tmd;
        u64 bytes = 0;
        if (!wad_layout(v, path, w) || !v.size(path, bytes) || !v.read(path, w.ticket_at, w.ticket_len, ticket) || !v.read(path, w.tmd_at, w.tmd_len, tmd)) return false;
        const View t(tmd);
        const AesDecrypt key = title_key_of(View(ticket), common_key);
        const u16 boot = t.r16(0x1E0);
        std::vector<WadPart> programs;
        u64 at = w.data_at;
        for (u32 i = 0; i < t.r16(0x1DE); i++) {
            const size_t o = 0x1E4 + i * 36;
            WadPart part{at, t.r64(o + 8), t.r16(o + 4), {}};
            t.need(o + 16, 20);
            std::memcpy(part.sum, t.p + o + 16, 20);
            at = (at + part.size + 63) & ~63ull;
            if (part.index == 0) continue;            // the banner
            Bytes head;
            if (part.size < 0x100 || part.size > kMostProgram || !v.read(path, part.at, 0x100, head)) return false;
            const u8 iv[16] = {(u8)(part.index >> 8), (u8)part.index};
            key.cbc(iv, head.data(), head.size());
            if (!is_program(head.data(), part.size)) return false;     // something only an install would reach
            programs.push_back(part);
        }
        if (programs.empty() || programs.size() > 2) return false;
        // Of two, one is the loader the console would start and the other what it then loads: the larger.
        const WadPart* run = &programs[0];
        for (const WadPart& p : programs)
            if (p.size > run->size) run = &p;
        if (programs.size() == 1 && run->index != boot) return false;
        if (!dol) return true;
        if (run->at + ((run->size + 15) & ~15ull) > bytes || !v.read(path, run->at, (u32)((run->size + 15) & ~15ull), *dol)) return false;
        const u8 iv[16] = {(u8)(run->index >> 8), (u8)run->index};
        key.cbc(iv, dol->data(), dol->size());
        dol->resize((size_t)run->size);
        u8 sum[20];
        sha1(dol->data(), dol->size(), sum);
        return !std::memcmp(sum, run->sum, 20);
    } catch (const std::exception&) { return false; }
}

std::shared_ptr<const Bytes> BackupSource::banner(const Backup& b) {
    const std::string of = fmt("%d:", b.volume) + b.path;
    if (of == last_key_ && last_) return last_;
    Volume* v = volume ? volume(b.volume) : nullptr;
    u8 key[16];
    if (!v || !common_key || !common_key(key)) return nullptr;
    try { last_ = std::make_shared<const Bytes>(read_banner(*v, b, key)); }
    catch (const std::exception&) { return nullptr; }
    last_key_ = of;
    return last_;
}

namespace {
std::string cache_file(const std::string& key, const char* kind) {
    std::string name = key;
    for (char& c : name) if (!std::isalnum((unsigned char)c)) c = '_';
    return "/menewii/cache/" + name + kind;
}
constexpr u32 kCacheTag = 0x4D4E5743, kCacheVersion = 3, kCacheHead = 0x48;     // "MNWC"
void put32(Bytes& b, u32 v) { for (int k = 24; k >= 0; k -= 8) b.push_back((u8)(v >> k)); }

bool read_whole(Volume& card, const std::string& path, u32 most, Bytes& out) {
    std::uint64_t size = 0;
    return card.size(path, size) && size && size <= most && card.read(path, 0, (u32)size, out);
}

// The head of the small file: 'MNWC', version, language, the source's size (two words), where the icon,
// banner and sound are in the banner file, that file's length and SHA-1; then the two names with their
// lengths, the icon, and the SHA-1 of all that is before it. Before the names: for a WAD, whether it has
// a program that can be run.
struct Kept {
    u32 language;
    std::uint64_t size;
    Channel::Part icon, banner, sound;
    u32 whole;                                        // of the banner file
    u8 sum[20];
    u32 runs;                                         // of a WAD: 0 not, 1 as a program, 2 unpacked for d2x
    std::string name, line2;
    Bytes picture;
};
bool read_kept(Volume& card, const std::string& key, Kept& k) {
    Bytes file;
    if (!read_whole(card, cache_file(key, ".ico"), kBannerRoom, file)) return false;
    if (file.size() < kCacheHead + 20) return false;
    u8 sum[20];
    sha1(file.data(), file.size() - 20, sum);
    if (std::memcmp(sum, file.data() + file.size() - 20, 20)) return false;
    try {
        const View v(file.data(), file.size() - 20);
        if (v.r32(0) != kCacheTag || v.r32(4) != kCacheVersion) return false;
        k.language = v.r32(8);
        k.size = v.r64(12);
        k.icon = {v.r32(20), v.r32(24)};
        k.banner = {v.r32(28), v.r32(32)};
        k.sound = {v.r32(36), v.r32(40)};
        k.whole = v.r32(44);
        v.need(48, 20);
        std::memcpy(k.sum, v.p + 48, 20);
        k.runs = v.r32(68);
        size_t at = kCacheHead;
        for (std::string* s : {&k.name, &k.line2}) {
            const u32 n = v.r32(at);
            v.need(at + 4, n);
            s->assign((const char*)v.p + at + 4, n);
            at += 4 + n;
        }
        v.need(at, k.icon.len);
        k.picture.assign(v.p + at, v.p + at + k.icon.len);
        return true;
    } catch (const Error&) { return false; }
}
}  // namespace

bool BackupSource::from_cache(const Backup& b, int language, std::uint64_t size, Channel& c) {
    Volume* card = volume ? volume(0) : nullptr;
    Kept k;
    if (!card || !read_kept(*card, b.key, k) || k.language != (u32)language || k.size != size) return false;
    std::uint64_t whole = 0;
    if (!card->size(cache_file(b.key, ".bnr"), whole) || whole != k.whole) return false;
    c.name = k.name;
    c.line2 = k.line2;
    c.icon = k.icon;
    c.banner = k.banner;
    c.sound = k.sound;
    if (b.kind == Backup::kWad) c.startable = k.runs == 1 || (k.runs == 2 && can_play);
    c.icon_data = std::make_shared<const Bytes>(std::move(k.picture));
    return true;
}

void BackupSource::to_cache(const Backup& b, int language, std::uint64_t size, u32 runs, const Channel& c, const Bytes& data) {
    if (!store || !volume || !volume(0) || c.icon.off > data.size() || c.icon.len > data.size() - c.icon.off) return;
    auto write = [this](const std::string& path, const Bytes& bytes) {
        if (!store->create(path)) return false;
        const bool ok = store->write(0, bytes.data(), bytes.size());
        return store->close() && ok;
    };
    Bytes small;
    for (const u32 v : {kCacheTag, kCacheVersion, (u32)language, (u32)(size >> 32), (u32)size, c.icon.off, c.icon.len, c.banner.off, c.banner.len, c.sound.off, c.sound.len, (u32)data.size()})
        put32(small, v);
    u8 sum[20];
    sha1(data.data(), data.size(), sum);
    small.insert(small.end(), sum, sum + 20);
    put32(small, runs);
    for (const std::string* s : {&c.name, &c.line2}) {
        put32(small, (u32)s->size());
        small.insert(small.end(), s->begin(), s->end());
    }
    small.insert(small.end(), data.begin() + c.icon.off, data.begin() + c.icon.off + c.icon.len);
    sha1(small.data(), small.size(), sum);
    small.insert(small.end(), sum, sum + 20);
    // The whole first: the small one says that both are there.
    if (write(cache_file(b.key, ".bnr"), data)) write(cache_file(b.key, ".ico"), small);
}

void BackupSource::forget(const std::string& key) {
    if (!store || !volume || !volume(0)) return;
    store->remove(cache_file(key, ".ico"));
    store->remove(cache_file(key, ".bnr"));
    last_key_.clear();
    last_.reset();
}

std::string BackupSource::kept_name(const std::string& key) {
    Volume* card = volume ? volume(0) : nullptr;
    Kept k;
    return card && read_kept(*card, key, k) ? k.name : "";
}

bool BackupSource::load(const Backup& b, int language, Channel& c) {
    // A file that has gone (or a drive that is not there) is not shown, whatever the card still has of it.
    Volume* v = volume ? volume(b.volume) : nullptr;
    std::uint64_t size = 0;
    if (!v || !v->size(b.path, size)) return false;
    c.key = b.key;
    c.code = b.code;
    c.path = b.path;
    if (b.kind == Backup::kGameCube || b.kind == Backup::kApp) return load_made(b, language, c);
    c.startable = b.kind == Backup::kDisc && can_play;
    if (!from_cache(b, language, size, c)) {
        u8 key[16];
        u32 runs = 0;
        if (b.kind == Backup::kWad) {
            runs = common_key && common_key(key) && wad_program(*v, b.path, key, nullptr) ? 1 : wad_channel(*v, b.path) ? 2 : 0;
            c.startable = runs == 1 || (runs == 2 && can_play);
        }
        const std::shared_ptr<const Bytes> data = banner(b);
        if (!data) return false;
        try { if (!parse_banner(View(*data), language, c)) return false; }
        catch (const Error&) { return false; }
        if (c.name.empty()) c.name = b.name;
        to_cache(b, language, size, runs, c, *data);
    }
    const Backup copy = b;
    c.load = [this, copy]() -> std::shared_ptr<const Bytes> {
        const std::string of = "kept:" + copy.key;
        if (of == last_key_ && last_) return last_;
        Volume* card = volume ? volume(0) : nullptr;
        Bytes whole;
        Kept k;
        u8 sum[20];
        bool good = card && read_kept(*card, copy.key, k) && read_whole(*card, cache_file(copy.key, ".bnr"), kBannerRoom, whole);
        if (good) { sha1(whole.data(), whole.size(), sum); good = !std::memcmp(sum, k.sum, 20); }
        if (!good) {                                  // gone bad on the card: made again next time
            if (store) store->remove(cache_file(copy.key, ".ico"));
            return banner(copy);
        }
        last_ = std::make_shared<const Bytes>(std::move(whole));
        last_key_ = of;
        return last_;
    };
    return true;
}

// The channel of a GameCube game or an app, made from what is with it.
bool BackupSource::make(const Backup& b, int language, Channel& c) {
    Volume* v = volume ? volume(b.volume) : nullptr;
    std::uint64_t size = 0;
    if (!v || !v->size(b.path, size)) return false;
    Art art;
    const std::string folder = folder_of(b.path);
    if (b.kind == Backup::kGameCube) {
        u8 head[8];
        if (!disc_header(*v, b.path, head)) return false;
        art.gamecube = true;
        gc_art(*v, b.path, language, art);            // without its banner it has its name alone
        // The icon of its save, if it has been played: from a virtual Memory Card as Nintendont keeps
        // them, on the game's card or drive first, or from a real one.
        Save save;
        bool saved = false;
        const std::string own = "/saves/" + std::string((const char*)head, 4) + ".raw";
        for (int i = 0; !saved && i < kVolumes; i++)
            if (Volume* at = volume((b.volume + i) % kVolumes))
                for (const std::string& file : {own, std::string("/saves/ninmem.raw"), std::string("/saves/ninmemj.raw")}) {
                    CardImage image(*at, file);
                    if (!saved) saved = find_gc_save(image, 0, head, save) && save_icon(save, art);
                }
        for (int slot = 0; !saved && memory_cards && slot < 2; slot++)
            saved = find_gc_save(*memory_cards, slot, head, save) && save_icon(save, art);
        if (art.title.empty()) {                      // the file's name, or the folder's for a "game.iso"
            const std::string file = last_of(b.path);
            art.title = file.substr(0, file.rfind('.'));
            if (lower(art.title) == "game") art.title = last_of(folder);
        }
        c.startable = find_nintendont(volume) >= 0;
    } else {
        const std::string meta = meta_of(*v, folder);
        art.title = xml_words(meta, "name");
        if (art.title.empty()) art.title = last_of(folder);
        art.maker = xml_words(meta, "coder");
        if (art.maker.empty()) art.maker = xml_words(meta, "author");
        Bytes png;
        std::uint64_t bytes = 0;
        const std::string icon = folder + "/icon.png";
        if (v->size(icon, bytes) && bytes && bytes <= (1u << 20) && v->read(icon, 0, (u32)bytes, png) && !png_texels(png, art.picture)) art.picture = Texels();
        c.startable = true;
    }
    c.name = art.title;
    make_channel_art(art, c);
    return true;
}

// Nothing of these is kept on the card: what they are made from is small and quick to read. The icon
// stays in memory, and the banner is made again when it is wanted.
bool BackupSource::load_made(const Backup& b, int language, Channel& c) {
    if (!make(b, language, c)) return false;
    c.icon_data = std::make_shared<const Bytes>(c.data->begin() + c.icon.off, c.data->begin() + c.icon.off + c.icon.len);
    c.data.reset();
    const Backup copy = b;
    c.load = [this, copy, language]() -> std::shared_ptr<const Bytes> {
        const std::string of = "made:" + copy.key;
        if (of == last_key_ && last_) return last_;
        Channel again;
        if (!make(copy, language, again)) return nullptr;
        last_ = again.data;
        last_key_ = of;
        return last_;
    };
    return true;
}

Backup backup_of(const Library::Added& a) {
    Backup b;
    b.kind = !a.key.compare(0, 5, "game:") ? Backup::kDisc : !a.key.compare(0, 3, "gc:") ? Backup::kGameCube : !a.key.compare(0, 4, "app:") ? Backup::kApp : Backup::kWad;
    b.volume = a.volume;
    b.path = a.path;
    b.key = a.key;
    b.code = b.kind == Backup::kDisc && a.key.size() >= 9 ? a.key.substr(5, 4) : b.kind == Backup::kGameCube && a.key.size() >= 7 ? a.key.substr(3, 4) : "????";
    if (b.kind == Backup::kWad && a.key.size() == 20) b.code = code_of(std::strtoull(a.key.c_str() + 4, nullptr, 16));
    b.name = b.kind == Backup::kApp ? last_of(folder_of(a.path)) : a.path.substr(a.path.rfind('/') + 1);
    return b;
}

std::vector<Channel> BackupSource::channels(Nand&, int language) {
    std::vector<Channel> out;
    if (!library) return out;
    for (const Library::Added& a : library->added()) {
        Channel c;
        try { if (load(backup_of(a), language, c)) out.push_back(std::move(c)); }     // a drive that is not there: nothing
        catch (const std::exception&) {}
    }
    return out;
}

}  // namespace mnw
