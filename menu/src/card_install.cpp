#include "card_install.h"

#include <algorithm>
#include <cstring>

#include "erase.h"
#include "saves.h"
#include "sd_channels.h"
#include "sysconf.h"

namespace mnw {

namespace {

constexpr u32 kHead = 0x640, kInfo = 0x80, kIconMost = 0x20000, kTmdHead = 0x1E4, kRecord = 36;
constexpr u32 kRead = 256 * 1024, kWrite = 16 * 1024;      // off the card at a time, and into IOS

u32 padded(u32 size) { return (size + 63) & ~63u; }

struct Part { u32 cid, size, at; };
struct Found {
    Bytes tmd;
    std::vector<Part> parts;                          // those in the file, in the description's order
    bool same = false;                                // the installed description is this very one
};

CardInstall look(Shared& s, Nand& card, u64 id, Found& f) {
    // Channels only, never one of the system's titles.
    const u32 type = (u32)(id >> 32);
    if ((type != 0x00010001 && type != 0x00010004) || data_only_title(id)) return CardInstall::kCantHere;
    if (!s.card_decrypt || !s.device_id || !s.title_import) return CardInstall::kFailed;
    const std::string path = card_channel_path(id);
    Bytes head, info;
    if (!SdChannels::header(card, s.nand, s.card_decrypt, id, head) || View(head).r64(0) != id) return CardInstall::kBad;
    const u32 icon = View(head).r32(8);
    if (!icon || icon > kIconMost) return CardInstall::kBad;
    const u32 info_at = kHead + padded(icon);
    if (!card.read(path, info, info_at, kInfo) || info.size() != kInfo) return CardInstall::kBad;
    const View in(info);
    if (in.r32(0) != 0x70 || in.r32(4) != 0x426B0001) return CardInstall::kBad;
    u32 console = 0;
    if (!s.device_id(console)) return CardInstall::kFailed;
    if (in.r32(8) != console) return CardInstall::kCantHere;      // another console's: it cannot be read here

    const u32 tmd_size = in.r32(0x14);
    if (tmd_size < kTmdHead + kRecord || tmd_size > kTmdHead + 512 * kRecord) return CardInstall::kBad;
    if (!card.read(path, f.tmd, info_at + kInfo, tmd_size) || f.tmd.size() != tmd_size) return CardInstall::kBad;
    const View t(f.tmd);
    const u32 count = t.r16(0x1DE);
    if (t.r64(0x18C) != id || kTmdHead + count * kRecord != tmd_size) return CardInstall::kBad;

    u32 size = 0;
    if (!s.nand.size(fmt("/ticket/%08x/%08x.tik", (unsigned)type, (unsigned)id), size) || !size) return CardInstall::kCantHere;
    Bytes have;
    const bool described = s.nand.read(fmt("/title/%08x/%08x/content/title.tmd", (unsigned)type, (unsigned)id), have) && have.size() >= kTmdHead;
    f.same = described && have == f.tmd;
    if (described && title_installed(s.nand, id)) return s.library.erased(id) ? CardInstall::kShown : CardInstall::kExists;
    if (described && View(have).r16(0x1DC) >> 8 > t.r16(0x1DC) >> 8) return CardInstall::kNewer;

    Bytes shared;                                     // the contents titles have in common, by checksum
    s.nand.read("/shared1/content.map", shared);
    u32 at = info_at + kInfo + padded(tmd_size);
    std::uint64_t blocks = 0;                         // of 16 KB
    for (u32 i = 0; i < count; i++) {
        const size_t o = kTmdHead + i * kRecord;
        const u32 index = t.r16(o + 4), kind = t.r16(o + 6);
        const std::uint64_t length = t.r64(o + 8);
        if (kind & 0x8000) {                          // not in the file: it has to be on the console
            bool there = false;
            for (size_t m = 0; m + 28 <= shared.size() && !there; m += 28) there = !std::memcmp(&shared[m + 8], &f.tmd[o + 16], 20);
            if (!there && !(kind & 0x4000)) return CardInstall::kCantHere;
            continue;
        }
        if (index >= 512 || length > 0x40000000u) return CardInstall::kBad;
        if (!(info[0x20 + index / 8] & 1 << (index % 8))) {
            if (kind & 0x4000) continue;              // one it can do without
            return CardInstall::kBad;
        }
        f.parts.push_back({t.r32(o), (u32)length, at});
        at += padded((u32)length);
        blocks += (length + 16383) / 16384;
    }
    if (f.parts.empty() || !card.size(path, size) || size < at) return CardInstall::kBad;
    const int room = free_blocks(s.nand);             // of 128 KB
    if ((room >= 0 && (blocks + 7) / 8 > (std::uint64_t)room) || !Sysconf(s.nand).number("IPL.FRC", 1)) return CardInstall::kNoRoom;
    return CardInstall::kOk;
}

}  // namespace

CardInstall may_install_channel(Shared& s, Nand& card, u64 id) {
    Found f;
    const CardInstall r = look(s, card, id, f);
    return r == CardInstall::kShown ? CardInstall::kOk : r;
}

CardInstall install_channel_from_card(Shared& s, Nand& card, u64 id) {
    Found f;
    const CardInstall r = look(s, card, id, f);
    if (r == CardInstall::kShown) {
        s.library.restore(id);
        s.library.save(s);
        return f.same ? CardInstall::kOk : CardInstall::kShown;
    }
    if (r != CardInstall::kOk) return r;

    TitleImport& in = *s.title_import;
    if (!in.begin(f.tmd)) return CardInstall::kFailed;
    struct End { TitleImport& in; ~End() { in.end(); } } end{in};
    const std::string path = card_channel_path(id);
    Bytes piece;
    for (const Part& p : f.parts) {
        if (!in.open(id, p.cid)) return CardInstall::kFailed;
        for (u32 off = 0; off < padded(p.size);) {
            const u32 n = std::min(kRead, padded(p.size) - off);
            if (!card.read(path, piece, p.at + off, n) || piece.size() != n) return CardInstall::kFailed;
            for (u32 k = 0; k < n; k += kWrite)
                if (!in.write(&piece[k], std::min(kWrite, n - k))) return CardInstall::kFailed;
            off += n;
        }
        if (!in.close()) return CardInstall::kFailed; // its checksum is wrong
    }
    if (!in.commit()) return CardInstall::kFailed;
    count_channels(s, 1);
    s.library.restore(id);
    s.library.save(s);
    return CardInstall::kOk;
}

}  // namespace mnw
