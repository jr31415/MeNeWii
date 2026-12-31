#include "gc_save.h"

#include <algorithm>

#include "titles.h"

namespace mnw {

namespace {

constexpr u32 kBlock = 0x2000, kFiles = 127;
constexpr u32 kBannerW = 96, kBannerH = 32, kIconSide = 32;
constexpr u8 kNoCopy = 0x08, kNoMove = 0x10;          // of the entry's permissions

// Where things are in an entry.
constexpr int kBannerFmt = 7, kName = 8, kTime = 0x28, kImages = 0x2C, kIconFmt = 0x30, kIconSpeed = 0x32, kPerm = 0x34, kCopies = 0x35,
              kBlocks = 0x38, kComment = 0x3C;

u16 half(const GcCards::Entry& e, int at) { return (u16)(e[at] << 8 | e[at + 1]); }
u32 word(const GcCards::Entry& e, int at) { return (u32)half(e, at) << 16 | half(e, at + 2); }
u32 blocks_of(const GcCards::Entry& e) { return half(e, kBlocks); }

// A game has one file of a name on a card.
bool same_file(const GcCards::Entry& a, const GcCards::Entry& b) {
    return !std::memcmp(a.data(), b.data(), 6) && !std::memcmp(a.data() + kName, b.data() + kName, 32);
}

// Bytes of a file from anywhere in it; the card is read 512 at a time.
bool part(GcCards& cards, const GcCards::Entry& e, u32 off, u32 len, Bytes& out) {
    const u32 size = blocks_of(e) * kBlock;
    if (off > size || len > size - off || !len) return false;
    const u32 from = off & ~511u, to = (off + len + 511) & ~511u;
    Bytes read;
    if (!cards.read(e, from, to - from, read) || read.size() < to - from) return false;
    out.assign(read.begin() + (off - from), read.begin() + (off - from) + len);
    return true;
}

void utf8(std::string& out, u32 c) {
    if (c < 0x80) out += (char)c;
    else if (c < 0x800) out += (char)(0xC0 | c >> 6), out += (char)(0x80 | (c & 0x3F));
    else out += (char)(0xE0 | c >> 12), out += (char)(0x80 | ((c >> 6) & 0x3F)), out += (char)(0x80 | (c & 0x3F));
}

// Shift-JIS to Unicode, as the console's menu program has it: for each lead byte in use, the 189
// places from trail byte 0x40. These are the lead bytes, in the table's order.
constexpr u32 kTrails = 189;
int table_block(u8 lead) {
    if (lead >= 0x81 && lead <= 0x84) return lead - 0x81;
    if (lead == 0x87) return 4;
    if (lead >= 0x88 && lead <= 0x9F) return 5 + lead - 0x88;
    if (lead >= 0xE0 && lead <= 0xEA) return 29 + lead - 0xE0;
    if (lead == 0xED || lead == 0xEE) return 40 + lead - 0xED;
    if (lead >= 0xFA && lead <= 0xFC) return 42 + lead - 0xFA;
    return -1;
}

// Found by how it begins and a few of its places, and kept. Null if the program does not show it.
const Bytes* japanese_table(Nand& console) {
    constexpr size_t kSize = 45 * kTrails * 2;
    static Bytes table;
    static bool looked = false;
    if (!looked) {
        looked = true;
        static const u8 kStart[8] = {0x30, 0x00, 0x30, 0x01, 0x30, 0x02, 0xFF, 0x0C};
        search_menu_programs(console, [&](const Bytes& dol) {
            for (size_t at = 0; at + kSize <= dol.size(); at += 2) {
                if (std::memcmp(&dol[at], kStart, sizeof kStart)) continue;
                const View t(&dol[at], kSize);
                if (t.r16(284 * 2) != 0x3041 || t.r16(378 * 2) != 0x30A1 || t.r16(1040 * 2) != 0x4E9C || t.r16(1134 * 2) != 0x9662) continue;
                table.assign(dol.begin() + at, dol.begin() + at + kSize);
                return true;
            }
            return false;
        });
    }
    return table.empty() ? nullptr : &table;
}

// A line of the comment. A game from Japan writes Shift-JIS; the rest, Windows' Western set.
std::string line(const u8* p, size_t n, const Bytes* table, bool japanese) {
    static const u16 kHigh[32] = {0x20AC, '?', 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, '?', 0x17D, '?',
                                  '?', 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, '?', 0x17E, 0x178};
    std::string out;
    for (size_t i = 0; i < n && p[i]; i++) {
        u32 c = p[i];
        if (!japanese) { if (c >= 0x80 && c < 0xA0) c = kHigh[c - 0x80]; }
        else if (c >= 0xA1 && c <= 0xDF) c += 0xFF61 - 0xA1;                       // half-width kana
        else if ((c >= 0x81 && c <= 0x9F) || c >= 0xE0) {
            if (i + 1 >= n) break;
            const int block = table_block((u8)c);
            const u8 trail = p[++i];
            c = table && block >= 0 && trail >= 0x40 && trail <= 0xFC ? View(*table).r16((block * kTrails + trail - 0x40) * 2) : 0;
            if (!c) c = '?';
        }
        if (c >= 0x20) utf8(out, c);
    }
    return out;
}

// A picture of the card as the screen takes it: RGB5A3 in tiles of 4x4. Its own colors are the
// same in tiles of 4x4, or one byte each into a table of 256 of them, in tiles of 8x4.
void add_picture(Bytes& out, const u8* pixels, const u8* table, u32 w, u32 h) {
    if (!table) { out.insert(out.end(), pixels, pixels + w * h * 2); return; }
    const size_t at = out.size();
    out.resize(at + w * h * 2);
    for (u32 y = 0; y < h; y++)
        for (u32 x = 0; x < w; x++) {
            const u8 c = pixels[(y / 4 * (w / 8) + x / 8) * 32 + y % 4 * 8 + x % 8];
            u8* to = out.data() + at + (y / 4 * (w / 4) + x / 4) * 32 + (y % 4 * 4 + x % 4) * 2;
            to[0] = table[c * 2];
            to[1] = table[c * 2 + 1];
        }
}

// The banner and the icons. Whatever cannot be read is left out.
void pictures(GcCards& cards, const GcCards::Entry& e, Save& s) {
    u32 at = word(e, kImages);
    if (at == 0xFFFFFFFF) return;
    Bytes data, table;
    const int banner = e[kBannerFmt] & 3;
    if (banner == 1 || banner == 2) {
        const u32 size = kBannerW * kBannerH * (banner == 1 ? 1 : 2), colors = banner == 1 ? 512 : 0;
        if (part(cards, e, at, size + colors, data)) add_picture(s.banner, data.data(), colors ? data.data() + size : nullptr, kBannerW, kBannerH);
        at += size + colors;
    }
    // Two bits a frame each: how long it stays (none: that was the last) and what it is.
    const u16 formats = half(e, kIconFmt), speeds = half(e, kIconSpeed);
    int frames = 0;
    u32 table_at = at;                                // the table shared by frames of kind 1 follows them all
    while (frames < 8 && (speeds >> (frames * 2) & 3)) {
        const int kind = formats >> (frames * 2) & 3;
        table_at += kind == 1 ? kIconSide * kIconSide : kind == 2 ? kIconSide * kIconSide * 2 : kind == 3 ? kIconSide * kIconSide + 512 : 0;
        frames++;
    }
    constexpr u32 kFrame = kIconSide * kIconSide * 2;
    for (int i = 0; i < frames; i++) {
        const int kind = formats >> (i * 2) & 3;
        const size_t had = s.icons.size();
        if (kind) {
            const u32 size = kIconSide * kIconSide * (kind == 2 ? 2 : 1);
            const u32 colors = kind == 3 ? 512 : 0;
            if (part(cards, e, at, size + colors, data) && (kind != 1 || part(cards, e, table_at, 512, table)))
                add_picture(s.icons, data.data(), kind == 1 ? table.data() : kind == 3 ? data.data() + size : nullptr, kIconSide, kIconSide);
            at += size + colors;
        }
        if (s.icons.size() == had) {                  // a frame without a picture keeps the one before
            if (had) {
                const Bytes last(s.icons.end() - kFrame, s.icons.end());
                s.icons.insert(s.icons.end(), last.begin(), last.end());
            } else s.icons.resize(kFrame);
        }
    }
    s.speed = speeds;
    s.flags = e[kBannerFmt] & 4 ? 0x10 : 0;           // the icon runs to and fro
}

// The card in a slot, open while this lives.
struct Open {
    GcCards& cards;
    GcCards::State state;
    Open(GcCards& c, int slot) : cards(c), state(c.open(slot)) {}
    ~Open() { cards.close(); }
};

// Whether the card that is open would take the file.
GcCopy fits(GcCards& cards, const GcCards::Entry& file) {
    std::vector<GcCards::Entry> files;
    u32 free = 0;
    if (!cards.files(files, free)) return GcCopy::kFailed;
    for (const GcCards::Entry& f : files) if (same_file(f, file)) return GcCopy::kExists;
    return files.size() >= kFiles || free < blocks_of(file) ? GcCopy::kNoRoom : GcCopy::kOk;
}

}  // namespace

GcCards::State CardImage::open(int) {
    close();
    std::uint64_t size = 0;
    Bytes head;
    // The card's first five blocks: its own record, then the directory and the table of blocks, twice each.
    if (!v_.size(path_, size) || size < 6 * kBlock || size > 2048 * kBlock || size % kBlock || !v_.read(path_, 0, 5 * kBlock, head)) return kNone;
    blocks_ = (u32)(size / kBlock);
    // Of each two, the one written last, by its count.
    auto newer = [&](u32 first, u32 count_at) {
        const View a(head.data() + first * kBlock, kBlock), b(head.data() + (first + 1) * kBlock, kBlock);
        const u32 which = (s16)(b.r16(count_at) - a.r16(count_at)) > 0 ? first + 1 : first;
        return Bytes(head.begin() + which * kBlock, head.begin() + (which + 1) * kBlock);
    };
    directory_ = newer(1, 0x1FFA);
    table_ = newer(3, 4);
    return kOk;
}

bool CardImage::files(std::vector<Entry>& out, u32& free_blocks) {
    out.clear();
    if (directory_.empty()) return false;
    free_blocks = View(table_).r16(6);
    for (u32 i = 0; i < kFiles; i++) {
        Entry e;
        std::memcpy(e.data(), directory_.data() + i * e.size(), e.size());
        if (e[0] != 0xFF) out.push_back(e);
    }
    return true;
}

// A file's blocks are a chain through the table, which has the next one for each from the sixth on.
bool CardImage::read(const Entry& file, u32 off, u32 len, Bytes& out) {
    out.clear();
    if (table_.empty()) return false;
    u32 block = half(file, 0x36);
    for (u32 passed = off / kBlock, within = off % kBlock, steps = 0; len; steps++) {
        if (block < 5 || block >= blocks_ || steps > blocks_) return false;
        if (passed) passed--;
        else {
            const u32 n = std::min(len, kBlock - within);
            Bytes piece;
            if (!v_.read(path_, (std::uint64_t)block * kBlock + within, n, piece)) return false;
            out.insert(out.end(), piece.begin(), piece.end());
            len -= n;
            within = 0;
        }
        block = View(table_).r16(0x0A + (block - 5) * 2);
    }
    return true;
}

bool find_gc_save(GcCards& cards, int slot, const u8 game[6], Save& out) {
    const Open open(cards, slot);
    std::vector<GcCards::Entry> files;
    u32 free = 0;
    if (open.state != GcCards::kOk || !cards.files(files, free)) return false;
    bool found = false;
    for (const GcCards::Entry& e : files) {
        if (std::memcmp(e.data(), game, 6)) continue;
        Save s;
        pictures(cards, e, s);
        if (s.icons.empty() && (found || s.banner.empty())) continue;     // one with an icon is wanted
        out = s;
        found = true;
        if (!s.icons.empty()) break;
    }
    return found;
}

bool list_gc_saves(GcCards& cards, Nand& console, std::vector<Save>& saves, std::vector<GcCards::Entry>& entries, u32& free_blocks) {
    if (!cards.files(entries, free_blocks)) return false;
    for (size_t i = 0; i < entries.size(); i++) {
        const GcCards::Entry& e = entries[i];
        Save s;
        s.id = i;
        s.blocks = blocks_of(e);
        s.no_copy = e[kPerm] & kNoCopy;
        s.no_move = e[kPerm] & kNoMove;
        Bytes comment;
        const u32 at = word(e, kComment);
        if (at != 0xFFFFFFFF && part(cards, e, at, 64, comment)) {
            const bool japanese = e[3] == 'J';        // the game's code ends in its country
            const Bytes* table = japanese ? japanese_table(console) : nullptr;
            s.title = line(comment.data(), 32, table, japanese);
            s.sub = line(comment.data() + 32, 32, table, japanese);
        }
        pictures(cards, e, s);
        saves.push_back(std::move(s));
    }
    return true;
}

GcCopy may_copy_gc_save(GcCards& cards, int from, const GcCards::Entry& file, bool moving) {
    Open to(cards, 1 - from);
    if (to.state == GcCards::kNone) return GcCopy::kNoCard;
    if (to.state != GcCards::kOk) return GcCopy::kUnusable;
    if (file[kPerm] & (moving ? kNoMove : kNoCopy)) return GcCopy::kProtected;
    return fits(cards, file);
}

GcCopy copy_gc_save(GcCards& cards, int from, const GcCards::Entry& file, bool moving, u32 now) {
    Bytes data;
    {
        Open source(cards, from);
        const u32 size = blocks_of(file) * kBlock;
        if (source.state != GcCards::kOk || !size || !cards.read(file, 0, size, data) || data.size() != size) return GcCopy::kFailed;
    }
    {
        Open to(cards, 1 - from);
        if (to.state != GcCards::kOk) return GcCopy::kFailed;
        const GcCopy can = fits(cards, file);
        if (can != GcCopy::kOk) return can;
        GcCards::Entry made = file;
        if (!moving) {
            for (int i = 0; i < 4; i++) made[kTime + i] = (u8)(now >> (24 - 8 * i));
            if (made[kCopies] < 0xFF) made[kCopies]++;
        }
        if (!cards.create(made, data)) return GcCopy::kFailed;
        // What is on the card is read back before the copy is called good, and before a move takes
        // the original away.
        Bytes back;
        if (!cards.read(made, 0, (u32)data.size(), back) || back != data) {
            cards.remove(made);
            return GcCopy::kFailed;
        }
    }
    return !moving || erase_gc_save(cards, from, file) ? GcCopy::kOk : GcCopy::kFailed;
}

bool erase_gc_save(GcCards& cards, int slot, const GcCards::Entry& file) {
    Open card(cards, slot);
    return card.state == GcCards::kOk && cards.remove(file);
}

}  // namespace mnw
