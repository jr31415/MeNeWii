#include "disc_copy.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>

namespace mnw {

namespace {

constexpr std::uint64_t kGameCubeDisc = 1459978240ull, kOneLayer = 4699979776ull, kTwoLayers = 8511160320ull;
constexpr u32 kSector = 0x800, kPiece = 0x40000;
// A WBFS file: blocks of 2 MB, the first holding its own records, then those of the disc that are kept.
constexpr u32 kBlockShift = 21, kBlock = 1u << kBlockShift, kBlocks = (143432u * 2) >> (kBlockShift - 15);
constexpr u32 kRecords = 0x4000;                      // of the first block, what is not noughts
constexpr std::uint64_t kPart = 0xFFFF8000ull;        // the most to a file: 4 GB less 32 KB, as other tools split
constexpr std::uint64_t kSpare = 8u << 20;            // left free, for the folders and the drive's own tables
constexpr const char* kUnfinished = ".part";

u32 be32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
void set32(Bytes& b, size_t at, u32 v) { for (int i = 0; i < 4; i++) b[at + i] = (u8)(v >> (24 - 8 * i)); }

// The disc's title as part of a folder's name: what every file system takes.
std::string folder_name(const u8* title, const std::string& id) {
    std::string out;
    for (int i = 0; i < 0x40 && title[i]; i++) {
        const char c = (char)title[i];
        if (title[i] < 0x20 || title[i] >= 0x7F || std::strchr("\\/:*?\"<>|", c)) continue;
        if (c != ' ' || (!out.empty() && out.back() != ' ')) out += c;
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    return (out.empty() ? id : out) + " [" + id + "]";
}

}  // namespace

bool DiscCopy::bytes(std::uint64_t off, u32 len, Bytes& out) {
    const std::uint64_t from = off & ~(std::uint64_t)(kSector - 1);
    const u32 span = (u32)((off + len - from + kSector - 1) & ~(std::uint64_t)(kSector - 1));
    Bytes read(span);
    if (!ends_.disc->read(from, span, read.data())) return false;
    out.assign(read.begin() + (off - from), read.begin() + (off - from) + len);
    return true;
}

// What the disc is, and so what the copy will be.
bool DiscCopy::plan() {
    Bytes head;
    if (!bytes(0, 0x440, head)) return fail(Tr::kDiscUnreadable);
    wii_ = be32(&head[0x18]) == 0x5D1C9EA3;
    const std::string id((const char*)head.data(), 6);
    bool named = wii_ || be32(&head[0x1C]) == 0xC2339F3D;
    for (const char c : id) named = named && c > ' ' && c <= '~';
    if (!named) {                                     // read, and not the start of a disc
        char what[16];
        std::snprintf(what, sizeof what, "H %08X", (unsigned)be32(head.data()));
        trouble_ = what;
        return fail(Tr::kDiscUnreadable);
    }
    const std::string folder = folder_name(&head[0x20], id);
    paths_.clear();
    if (!wii_) {
        key_ = "gc:" + id;
        if (head[6]) key_ += "_" + std::to_string(head[6] + 1);
        disc_size_ = size_ = kGameCubeDisc;
        paths_.push_back("/games/" + folder + (head[6] ? "/disc2.iso" : "/game.iso"));
    } else {
        key_ = "game:" + id;
        // Only what lies in a partition is kept, with the disc's own records before them: what is
        // between is filler that nothing reads.
        std::vector<bool> used(kBlocks, false);
        auto use = [&](std::uint64_t from, std::uint64_t to) {
            for (std::uint64_t b = from >> kBlockShift; b < kBlocks && (b << kBlockShift) < to; b++) used[b] = true;
        };
        use(0, 0x50000);
        Bytes groups;
        if (!bytes(0x40000, 32, groups)) return fail(Tr::kDiscUnreadable);
        std::uint64_t last = 0;
        int found = 0;
        for (int g = 0; g < 4; g++) {
            const u32 count = be32(&groups[g * 8]);
            const std::uint64_t table = (std::uint64_t)be32(&groups[g * 8 + 4]) << 2;
            if (!count) continue;
            Bytes entries;
            if (count > 64 || table >= kOneLayer || !bytes(table, count * 8, entries)) return fail(Tr::kDiscUnreadable);
            for (u32 i = 0; i < count; i++) {
                const std::uint64_t at = (std::uint64_t)be32(&entries[i * 8]) << 2;
                Bytes where;
                if (at < 0x50000 || at >= kTwoLayers || !bytes(at + 0x2B8, 8, where)) return fail(Tr::kDiscUnreadable);
                const std::uint64_t end = at + ((std::uint64_t)be32(&where[0]) << 2) + ((std::uint64_t)be32(&where[4]) << 2);
                if (end > kTwoLayers) return fail(Tr::kDiscUnreadable);
                use(at, end);
                last = std::max(last, end);
                found++;
            }
        }
        if (!found) return fail(Tr::kDiscUnreadable);
        disc_size_ = last > kOneLayer ? kTwoLayers : kOneLayer;
        kept_.clear();
        head_.assign(kRecords, 0);
        for (u32 b = 0; b < kBlocks; b++)
            if (used[b]) {
                kept_.push_back(b);
                head_[0x300 + b * 2] = (u8)(kept_.size() >> 8);
                head_[0x300 + b * 2 + 1] = (u8)kept_.size();
            }
        size_ = (std::uint64_t)(kept_.size() + 1) * kBlock;
        std::memcpy(head_.data(), "WBFS", 4);
        set32(head_, 4, (u32)(size_ / 512));
        head_[8] = 9;                                 // sectors of 512 bytes, blocks of 2 MB
        head_[9] = kBlockShift;
        head_[12] = 1;                                // one disc in it
        std::memcpy(&head_[0x200], head.data(), 0x100);
        const std::string base = "/wbfs/" + folder + "/" + id;
        for (std::uint64_t i = 0; i * kPart < size_; i++) paths_.push_back(base + (i ? ".wbf" + std::to_string(i) : ".wbfs"));
    }
    total_ = (u32)(size_ >> 10);
    return true;
}

bool DiscCopy::fail(Tr why) {
    if (why == Tr::kDiscUnreadable && trouble_.empty() && ends_.disc) trouble_ = ends_.disc->trouble();
    abandon();
    why_ = why;
    phase_ = kFailed;
    return false;
}

void DiscCopy::abandon() {
    if (!ends_.to) return;
    if (open_part_) ends_.to->close();
    open_part_ = false;
    if (phase_ == kCopying)
        for (const std::string& p : paths_) ends_.to->remove(p + kUnfinished);
}

// Room is made and checked: the old copy goes first, but only if the new one will fit then.
bool DiscCopy::start() {
    std::uint64_t old = 0;
    for (const std::string& p : paths_) old += ends_.to->size(p);
    if (ends_.to->room() + old < size_ + kSpare) return fail(Tr::kNoRoom);
    // A part more than the new copy has must go too, or it would be read as the new one's.
    for (size_t i = 0; i < paths_.size() + 2; i++) {
        std::string p = paths_.front();
        if (wii_ && i) p.back() = (char)('0' + i);
        else if (i >= paths_.size()) break;
        ends_.to->remove(p);
    }
    at_ = 0;
    part_ = 0;
    phase_ = kCopying;
    return true;
}

bool DiscCopy::put(const u8* data, u32 len) {
    while (len) {
        const size_t part = wii_ ? (size_t)(at_ / kPart) : 0;
        if (open_part_ && part != part_) {
            open_part_ = false;
            if (!ends_.to->close()) return false;
        }
        if (!open_part_) {
            part_ = part;
            if (!ends_.to->create(paths_[part_] + kUnfinished)) return false;
            open_part_ = true;
        }
        const u32 n = wii_ ? (u32)std::min<std::uint64_t>(len, (part_ + 1) * kPart - at_) : len;
        if (!ends_.to->write(data, n)) return false;
        data += n;
        len -= n;
        at_ += n;
    }
    return true;
}

bool DiscCopy::piece() {
    Bytes read;
    const u8* from = nullptr;
    u32 len = 0;
    if (wii_ && at_ < kBlock) {                       // the records first
        len = std::min<u32>(kPiece, kBlock - (u32)at_);
        read.assign(len, 0);
        if (at_ < kRecords) std::memcpy(read.data(), head_.data() + at_, std::min<u32>(len, kRecords - (u32)at_));
        from = read.data();
    } else {
        std::uint64_t disc_at = at_;
        len = (u32)std::min<std::uint64_t>(kPiece, size_ - at_);
        if (wii_) {
            const std::uint64_t past = at_ - kBlock;
            disc_at = (std::uint64_t)kept_[past >> kBlockShift] * kBlock + (past & (kBlock - 1));
            len = std::min<u32>(len, kBlock - (u32)(past & (kBlock - 1)));
        }
        // The last block reaches past the end of the disc: noughts there.
        read.assign(len, 0);
        const u32 there = disc_at >= disc_size_ ? 0 : (u32)std::min<std::uint64_t>(len, disc_size_ - disc_at);
        if (there && !ends_.disc->read(disc_at, there, read.data())) return fail(Tr::kDiscUnreadable);
        from = read.data();
    }
    if (!put(from, len)) return fail(Tr::kNotWritten);
    done_ = (u32)(at_ >> 10);
    if (at_ < size_) return true;
    open_part_ = false;
    if (!ends_.to->close()) return fail(Tr::kNotWritten);
    for (const std::string& p : paths_)
        if (!ends_.to->rename(p + kUnfinished, p)) {
            for (const std::string& q : paths_) ends_.to->remove(q);
            return fail(Tr::kNotWritten);
        }
    phase_ = kDone;
    return false;
}

bool DiscCopy::work() {
    if (over()) return false;
    try {
        if (cancel_) {
            abandon();
            phase_ = kCancelled;
            return false;
        }
        if (phase_ == kPlanning) {
            Tr why = Tr::kDiscUnreadable;
            ends_ = open_(why);
            if (!ends_.disc || !ends_.to) return fail(why);
            if (!plan()) return false;
            if (ends_.to->size(paths_.front())) { phase_ = kAskReplace; return true; }
            return start();
        }
        if (phase_ == kAskReplace) return replace_ ? start() : true;
        return piece();
    } catch (const std::bad_alloc&) { return fail(Tr::kNotWritten); }
}

}  // namespace mnw
