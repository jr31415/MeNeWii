#include "save_card.h"

#include <algorithm>
#include <cstdlib>

#include "card_values.h"
#include "report.h"
#include "sd_channels.h"
#include "titles.h"

namespace mnw {

namespace {

constexpr u32 kHead = 0xF0C0, kInfo = 0x80, kEntry = 0x80, kSeal = 0x40 + 0x180 + 0x180, kCert = 0x180;
constexpr u32 kBannerLeast = 0x60A0, kBannerMost = 0xF0A0;
constexpr u32 kNameMost = 0x44, kChunk = 64 * 1024, kPerm = 0x3F;
constexpr u32 kBlock = 128 * 1024;                    // as blocks are shown
constexpr int kDeepest = 8;
constexpr u32 kPathRoom = 63 - 30;                    // past "/title/xxxxxxxx/xxxxxxxx/data/"
constexpr u32 kEntriesMost = 4096;

CardCopy failed(int line) {
    report("copy to the card: gave up at save_card.cpp:%d", line);
    return CardCopy::kFailed;
}

std::string title_dir(u64 id) { return fmt("/title/%08x/%08x", (unsigned)(id >> 32), (unsigned)id); }

void put32(Bytes& b, size_t at, u32 v) {
    for (int i = 0; i < 4; i++) b[at + i] = (u8)(v >> (24 - 8 * i));
}
void put64(Bytes& b, size_t at, u64 v) { put32(b, at, (u32)(v >> 32)); put32(b, at + 4, (u32)v); }
u32 padded(u32 size) { return (size + 63) & ~63u; }

struct Entry {
    std::string name;                                 // from the data folder
    bool folder = false;
    u32 size = 0;
    u8 perm = kPerm, attr = 0;
};

// What is in the data folder, each folder followed by what it holds. False: too deep or too long a
// name for the file to hold.
bool walk(Nand& n, const std::string& data, const std::string& under, int depth, std::vector<Entry>& out) {
    for (const std::string& name : n.list(data + under)) {
        Entry e;
        e.name = (under.empty() ? "" : under.substr(1) + "/") + name;
        const std::string path = data + "/" + e.name;
        e.folder = !n.size(path, e.size);
        if (under.empty() && !e.folder && name == "banner.bin") continue;      // it is the header
        if (under.empty() && e.folder && name == "nocopy") continue;
        if (e.name.size() > kNameMost || depth > kDeepest) return false;
        if (e.folder) e.size = 0;
        n.attributes(path, e.perm, e.attr);
        out.push_back(e);
        if (e.folder && !walk(n, data, "/" + e.name, depth + 1, out)) return false;
    }
    return true;
}

// The header of a card's save, decrypted: whole, by its checksum, and of the title with this code.
bool read_head(Shared& s, Nand& card, const CardValues& values, const std::string& path, u32 code, Bytes& head) {
    if (!s.card_decrypt || !card.read(path, head, 0, kHead) || head.size() != kHead || !s.card_decrypt(values.start, head)) return false;
    u8 kept[16], sum[16];
    std::memcpy(kept, &head[0x0E], 16);
    std::memcpy(&head[0x0E], values.blank, 16);
    md5(head.data(), head.size(), sum);
    const u32 banner = View(head).r32(8);
    return !std::memcmp(kept, sum, 16) && (u32)View(head).r64(0) == code && banner >= kBannerLeast && banner <= kBannerMost;
}

// A name from a card may be used as a path under the data folder: plain parts, none that climbs out,
// and short enough for internal memory's 63 letters.
bool stays_under(const std::string& name) {
    if (name.empty() || name.size() > kPathRoom) return false;
    size_t from = 0;
    for (size_t i = 0; i <= name.size(); i++) {
        if (i < name.size() && name[i] != '/') {
            if ((u8)name[i] < 0x20 || (u8)name[i] > 0x7E || name[i] == ':' || name[i] == '\\') return false;
            continue;
        }
        const std::string part = name.substr(from, i - from);
        if (part.empty() || part == "." || part == ".." || part.size() > 12) return false;
        from = i + 1;
    }
    return true;
}

// How long the file of a save with these entries and a banner is.
u64 file_size(const std::vector<Entry>& entries) {
    u64 size = kHead + kInfo + kSeal;
    for (const Entry& e : entries) size += kEntry + (u64)padded(e.size);
    return size;
}

constexpr u32 kChannelHead = 0x640, kNames = 0x600, kIconMost = 0x20000, kExportChunk = 16 * 1024;

struct Content { u32 id, index, size; };

// What goes into a channel's card file, short of the contents themselves.
struct ChannelParts {
    Bytes tmd, names, icon;
    std::vector<Content> contents;
    u64 contents_bytes = 0, total = 0;
};

bool gather_channel(Shared& s, u64 id, ChannelParts& p) {
    const std::string dir = title_dir(id);
    if (!s.nand.read(dir + "/content/title.tmd", p.tmd) || p.tmd.size() < 0x1E4) return false;
    const View tmd(p.tmd);
    const u32 count = tmd.r16(0x1DE);
    if (p.tmd.size() != 0x1E4 + (size_t)count * 36) return false;
    const std::vector<std::string> have = s.nand.list(dir + "/content");
    for (u32 i = 0; i < count; i++) {
        const size_t o = 0x1E4 + i * 36;
        const u32 cid = tmd.r32(o), index = tmd.r16(o + 4), type = tmd.r16(o + 6);
        const u64 size = tmd.r64(o + 8);
        if (type & 0x8000) continue;                  // shared with other titles
        if (std::find(have.begin(), have.end(), fmt("%08x.app", (unsigned)cid)) == have.end()) {
            if (type & 0x4000) continue;              // one it can do without
            return false;
        }
        if (index >= 512 || size > 0x40000000u) return false;
        p.contents.push_back({cid, index, (u32)size});
        p.contents_bytes += padded((u32)size);
    }
    Channel c;
    Bytes top;
    if (p.contents.empty() || !load_channel(s.nand, id, s.set.language, c) || !c.icon.len || c.icon.len > kIconMost || !s.nand.read(c.path, top, 0, 0x1000))
        return false;
    // The block of names starts 0x40 before its mark, which is at one of two places.
    size_t mark = 0;
    for (size_t at : {0x40, 0x80})
        if (View(top).tag(at, "IMET") && top.size() >= at - 0x40 + kNames) mark = at;
    if (!mark) return false;
    p.names.assign(top.begin() + (mark - 0x40), top.begin() + (mark - 0x40 + kNames));
    std::fill(p.names.end() - 16, p.names.end(), 0);             // its own checksum, which the menu blanks
    if (!s.nand.read(c.path, p.icon, c.icon.off, c.icon.len) || p.icon.size() != c.icon.len) return false;
    p.total = kChannelHead + padded((u32)p.icon.size()) + kInfo + padded((u32)p.tmd.size()) + p.contents_bytes + kSeal;
    return true;
}

bool can_export(Shared& s) {
    return s.card_store && s.card_encrypt && s.sign && s.device_cert && s.device_id && s.title_export && card_values(s.nand);
}

}  // namespace

CardCopy may_copy_channel_to_card(Shared& s, Nand& card, u64 id) {
    if (!can_export(s)) return failed(__LINE__);
    // A file there already stays, unless it is too short to be anything: as the Wii Menu has it.
    Bytes past;
    if (card.read(card_channel_path(id), past, kHead, 1) && !past.empty()) return CardCopy::kExists;
    ChannelParts p;
    if (!gather_channel(s, id, p)) return failed(__LINE__);
    return p.total > s.card_store->room() || p.total > 0xFFFFFFFFull ? CardCopy::kNoRoom : CardCopy::kOk;
}

CardCopy copy_channel_to_card(Shared& s, u64 id) {
    CardStore* card = s.card_store;
    ChannelParts p;
    if (!can_export(s) || !gather_channel(s, id, p)) return failed(__LINE__);
    if (p.total > card->room() || p.total > 0xFFFFFFFFull) return CardCopy::kNoRoom;
    const CardValues* values = card_values(s.nand);

    // The header and the icon, each encrypted on its own.
    const u32 icon_size = (u32)p.icon.size();
    Bytes icon = p.icon;
    icon.resize(padded(icon_size), 0);
    Bytes head(kChannelHead, 0);
    put64(head, 0, id);
    put32(head, 8, icon_size);
    md5(icon.data(), icon.size(), &head[0x1C]);
    std::memcpy(&head[0x40], p.names.data(), kNames);
    std::memcpy(&head[0x0C], values->blank, 16);
    u8 sum[16];
    md5(head.data(), head.size(), sum);
    std::memcpy(&head[0x0C], sum, 16);
    if (!s.card_encrypt(values->start, head) || !s.card_encrypt(values->start, icon)) return failed(__LINE__);

    u32 console = 0;
    Bytes own(kCert, 0), signer(kCert, 0);
    if (!s.device_id(console) || !s.device_cert(own.data())) return failed(__LINE__);

    const std::string path = card_channel_path(id);
    if (!card->create(path)) return failed(__LINE__);
    u32 at = kChannelHead + (u32)icon.size();
    Sha1 hash;
    auto put = [&](const Bytes& b) {
        hash.add(b.data(), b.size());
        const bool ok = card->write(at, b.data(), b.size());
        at += (u32)b.size();
        return ok;
    };
    auto contents = [&] {
        for (const Content& c : p.contents) {
            if (!s.title_export->open(c.id)) return false;
            for (u32 off = 0; off < c.size;) {
                const u32 n = std::min(kExportChunk, c.size - off);
                Bytes chunk;
                if (!s.title_export->read(n, chunk) || chunk.size() != padded(n) || !put(chunk)) return false;
                off += n;
            }
            if (!s.title_export->close()) return false;
        }
        return true;
    };
    // As with a save, the header's place is held until all the rest is there.
    auto all = [&] {
        const Bytes zeros(at, 0);
        if (!card->write(0, zeros.data(), zeros.size())) return false;

        Bytes info(kInfo, 0);
        put32(info, 0x00, 0x70);
        put32(info, 0x04, 0x426B0001);                // "Bk", version 1
        put32(info, 0x08, console);
        put32(info, 0x14, (u32)p.tmd.size());
        put32(info, 0x18, (u32)p.contents_bytes);
        put32(info, 0x1C, (u32)(kInfo + padded((u32)p.tmd.size()) + p.contents_bytes + kSeal));
        for (const Content& c : p.contents) info[0x20 + c.index / 8] |= (u8)(1 << (c.index % 8));     // which are here
        Bytes tmd = p.tmd;
        tmd.resize(padded((u32)tmd.size()), 0);
        if (!put(info) || !put(tmd)) return false;

        if (!s.title_export->begin(id, p.tmd)) return false;
        const bool there = contents();
        s.title_export->end();
        if (!there) return false;

        u8 digest[20];
        hash.finish(digest);
        Bytes seal(0x40, 0);
        if (!s.sign(digest, seal.data(), signer.data())) return false;
        seal.insert(seal.end(), own.begin(), own.end());
        seal.insert(seal.end(), signer.begin(), signer.end());
        return card->write(at, seal.data(), seal.size()) && card->write(kChannelHead, icon.data(), icon.size()) &&
               card->write(0, head.data(), head.size());
    };
    const bool ok = all();
    if (card->close() && ok) return CardCopy::kOk;
    report("copy to the card: the file was not completed");
    card->remove(path);
    return failed(__LINE__);
}

std::string card_save_path(u64 id) {
    const u32 low = (u32)id;
    if (data_only_title(id)) return fmt("/private/wii/title/%08x/data.bin", (unsigned)low);
    return fmt("/private/wii/title/%c%c%c%c/data.bin", low >> 24, (low >> 16) & 255, (low >> 8) & 255, low & 255);
}

std::vector<Save> list_card_saves(Shared& s, Nand& card) {
    std::vector<Save> out;
    const CardValues* values = card_values(s.nand);
    for (const std::string& name : card.list("/private/wii/title")) {
        // A folder is named by the four letters of the title's code, or for a title that is only its
        // data, by the code's eight digits.
        u32 code = 0;
        if (name.size() == 4) {
            for (char c : name) code = code << 8 | (u8)c;
        } else if (name.size() == 8) {
            char* end = nullptr;
            code = (u32)std::strtoul(name.c_str(), &end, 16);
            if (*end || !data_only_title(code) || !(code & 0xFF000000) || !(code & 0xFF0000) || !(code & 0xFF00) || !(code & 0xFF)) continue;
        } else continue;
        const std::string path = "/private/wii/title/" + name + "/data.bin";
        u32 size = 0;
        if (!card.size(path, size) || size <= kHead) continue;

        Save v;
        v.id = 0x0001000000000000ull | code;
        v.blocks = (size + kBlock - 1) / kBlock;
        v.broken = true;
        // The header: whole, by its checksum, and of the title the folder says.
        Bytes head;
        if (values && read_head(s, card, *values, path, code, head) && parse_save_banner(View(head).sub(0x20, View(head).r32(8)), v)) {
            v.id = View(head).r64(0);
            v.broken = false;
            if (v.flags & 1) v.no_copy = v.no_move = true;
        }
        out.push_back(std::move(v));
    }
    return out;
}

int card_free_blocks(Shared& s) { return s.card_store ? (int)std::min<std::uint64_t>(s.card_store->room() / kBlock, 999999) : -1; }

bool save_on_card(Nand& card, u64 id) {
    Bytes past;
    return card.read(card_save_path(id), past, kHead, 1) && !past.empty();
}

CardCopy may_copy_save_to_card(Shared& s, Nand& card, u64 id) {
    if (!s.card_store || !s.card_encrypt || !s.sign || !s.device_cert || !s.device_id || !card_values(s.nand)) return failed(__LINE__);
    if (save_on_card(card, id)) return CardCopy::kExists;
    std::vector<Entry> entries;
    if (!walk(s.nand, title_dir(id) + "/data", "", 0, entries)) return failed(__LINE__);
    return file_size(entries) > s.card_store->room() ? CardCopy::kNoRoom : CardCopy::kOk;
}

CardCopy copy_save_to_card(Shared& s, u64 id) {
    CardStore* card = s.card_store;
    if (!card || !s.card_encrypt || !s.sign || !s.device_cert || !s.device_id) return failed(__LINE__);
    const CardValues* values = card_values(s.nand);
    if (!values) return failed(__LINE__);

    // The banner: a game's is a file of its save, a data-only title's its first content.
    const std::string data = title_dir(id) + "/data";
    Bytes banner;
    u8 perm = kPerm, attr = 0;
    if (data_only_title(id)) {
        const std::string path = content_path(s.nand, title_dir(id), 0);
        if (path.empty() || !s.nand.read(path, banner, 0x40)) return failed(__LINE__);
    } else {
        if (!s.nand.read(data + "/banner.bin", banner)) return failed(__LINE__);
        s.nand.attributes(data + "/banner.bin", perm, attr);
    }
    if (banner.size() < kBannerLeast || banner.size() > kBannerMost || std::memcmp(banner.data(), "WIBN", 4)) return failed(__LINE__);
    if (View(banner).r32(4) & 1) return failed(__LINE__);                       // not to be copied

    std::vector<Entry> entries;
    if (!walk(s.nand, data, "", 0, entries)) return failed(__LINE__);
    const u64 total = file_size(entries), files = total - kHead - kInfo - kSeal;
    if (total > 0xFFFFFFFFull || total > card->room()) return CardCopy::kNoRoom;

    Bytes head(kHead, 0);
    put64(head, 0, id);
    put32(head, 8, (u32)banner.size());
    head[0x0C] = perm;
    head[0x0D] = attr;
    std::memcpy(&head[0x0E], values->blank, 16);
    std::memcpy(&head[0x20], banner.data(), banner.size());
    u8 sum[16];
    md5(head.data(), head.size(), sum);
    std::memcpy(&head[0x0E], sum, 16);
    if (!s.card_encrypt(values->start, head)) return failed(__LINE__);

    u32 console = 0;
    u8 mac[6] = {};
    Bytes own(kCert, 0), signer(kCert, 0);
    if (!s.device_id(console) || !s.device_cert(own.data())) return failed(__LINE__);
    if (s.mac_address) s.mac_address(mac);

    const std::string path = card_save_path(id);
    if (!card->create(path)) return failed(__LINE__);
    u32 at = kHead;
    Sha1 hash;
    auto put = [&](const Bytes& b) {
        hash.add(b.data(), b.size());
        const bool ok = card->write(at, b.data(), b.size());
        at += (u32)b.size();
        return ok;
    };
    // The header's place is held until all the rest is there: a file no longer than it is no save.
    auto all = [&] {
        if (!card->write(0, Bytes(kHead, 0).data(), kHead)) return false;

        Bytes info(kInfo, 0);
        put32(info, 0x00, 0x70);
        put32(info, 0x04, 0x426B0001);                // "Bk", version 1
        put32(info, 0x08, console);
        put32(info, 0x0C, (u32)entries.size());
        put32(info, 0x10, (u32)files);
        put32(info, 0x1C, (u32)files + kInfo + kSeal);           // all from here to the file's end
        put64(info, 0x60, id);
        std::memcpy(&info[0x68], mac, 6);
        if (!put(info)) return false;

        for (const Entry& e : entries) {
            Bytes entry(kEntry, 0);
            put32(entry, 0, 0x03ADF17E);
            put32(entry, 4, e.size);
            entry[8] = e.perm;
            entry[9] = e.attr;
            entry[10] = e.folder ? 2 : 1;
            std::memcpy(&entry[11], e.name.data(), e.name.size());
            // Where this file's encrypting starts from: any value, kept beside it.
            u8 iv[20];
            const std::string of = fmt("%016llx/", (unsigned long long)id) + e.name;
            sha1((const u8*)of.data(), of.size(), iv);
            std::memcpy(&entry[0x50], iv, 16);
            if (!put(entry)) return false;
            for (u32 off = 0; off < e.size;) {
                const u32 n = std::min(kChunk, e.size - off);
                Bytes chunk;
                if (!s.nand.read(data + "/" + e.name, chunk, off, n) || chunk.size() != n) return false;
                chunk.resize(padded(n), 0);
                if (!s.card_encrypt(iv, chunk)) return false;
                std::memcpy(iv, &chunk[chunk.size() - 16], 16);
                if (!put(chunk)) return false;
                off += n;
            }
        }

        u8 digest[20];
        hash.finish(digest);
        Bytes seal(0x40, 0);
        if (!s.sign(digest, seal.data(), signer.data())) return false;
        seal.insert(seal.end(), own.begin(), own.end());
        seal.insert(seal.end(), signer.begin(), signer.end());
        return card->write(at, seal.data(), seal.size()) && card->write(0, head.data(), head.size());
    };
    const bool ok = all();
    if (card->close() && ok) return CardCopy::kOk;
    report("copy to the card: the file was not completed");
    card->remove(path);
    return failed(__LINE__);
}

CardRestore may_restore_save(Shared& s, u64 id) {
    if (!s.save_store) return CardRestore::kFailed;
    return s.save_store->check(id) == SaveStore::kExists ? CardRestore::kExists : CardRestore::kOk;
}

CardRestore restore_save_from_card(Shared& s, Nand& card, u64 id) {
    SaveStore* store = s.save_store;
    const CardValues* values = card_values(s.nand);
    // A title that is only its data would have to be installed; that is not done yet.
    if (!store || !s.card_decrypt || !s.verify || !values || data_only_title(id)) return CardRestore::kFailed;
    const std::string path = card_save_path(id);
    u32 size = 0;
    Bytes head, info;
    if (!card.size(path, size) || size < kHead + kInfo + kSeal) return CardRestore::kBad;
    if (!read_head(s, card, *values, path, (u32)id, head) || View(head).r64(0) != id) return CardRestore::kBad;
    if (!card.read(path, info, kHead, kInfo) || info.size() != kInfo) return CardRestore::kBad;
    const View in(info);
    const u32 count = in.r32(0x0C), files = in.r32(0x10);
    if (in.r32(0) != 0x70 || in.r32(4) != 0x426B0001 || in.r64(0x60) != id || count > kEntriesMost || files > size - kHead - kInfo - kSeal)
        return CardRestore::kBad;

    // Every entry is looked at before anything is written.
    struct Item {
        std::string name;
        bool folder, skip;
        u32 size, at;
        u8 perm, attr, iv[16];
    };
    std::vector<Item> items;
    std::vector<std::string> folders;
    bool left = false;
    u32 at = kHead + kInfo;
    const u32 end = at + files;
    for (u32 i = 0; i < count; i++) {
        Bytes e;
        if (end - at < kEntry || !card.read(path, e, at, kEntry) || e.size() != kEntry || View(e).r32(0) != 0x03ADF17E) return CardRestore::kBad;
        const u8* name = &e[11];
        const u8* stop = (const u8*)std::memchr(name, 0, 0x45);
        const int type = e[10];
        if (!stop || (type != 1 && type != 2)) return CardRestore::kBad;
        Item it;
        it.name.assign((const char*)name, stop - name);
        it.folder = type == 2;
        it.size = it.folder ? 0 : View(e).r32(4);
        it.perm = e[8];
        it.attr = e[9];
        std::memcpy(it.iv, &e[0x50], 16);
        at += kEntry;
        it.at = at;
        if (it.size > end - at || padded(it.size) > end - at) return CardRestore::kBad;
        at += padded(it.size);
        // What a game keeps on the console stays off it, even from a file that holds it.
        it.skip = it.name == "nocopy" || it.name.compare(0, 7, "nocopy/") == 0;
        left = left || it.skip;
        if (!it.skip) {
            if (!stays_under(it.name) || it.name == "banner.bin") return CardRestore::kBad;
            const size_t slash = it.name.rfind('/');
            if (slash != std::string::npos && std::find(folders.begin(), folders.end(), it.name.substr(0, slash)) == folders.end())
                return CardRestore::kBad;
            if (it.folder) folders.push_back(it.name);
        }
        items.push_back(it);
    }
    if (at != end) return CardRestore::kBad;

    Sha1 hash;
    for (u32 off = kHead; off < end;) {
        const u32 n = std::min(kChunk, end - off);
        Bytes chunk;
        if (!card.read(path, chunk, off, n) || chunk.size() != n) return CardRestore::kFailed;
        hash.add(chunk.data(), n);
        off += n;
    }
    u8 digest[20];
    hash.finish(digest);
    Bytes seal;
    if (!card.read(path, seal, end, kSeal) || seal.size() != kSeal) return CardRestore::kBad;
    // The check takes the certificates above the console's too, ahead of the file's two.
    Bytes chain = values->issuers;
    chain.insert(chain.end(), seal.begin() + 0x40, seal.end());
    if (!s.verify(digest, seal.data(), chain))
        return CardRestore::kBad;

    const u32 banner = View(head).r32(8);
    const int room = free_blocks(s.nand);
    if (room >= 0 && ((u64)banner + files + kBlock - 1) / kBlock > (u64)room) return CardRestore::kNoRoom;

    const SaveStore::Result r = store->begin(id);
    if (r == SaveStore::kExists) return CardRestore::kExists;
    if (r == SaveStore::kNotPlayed) return CardRestore::kNotPlayed;
    if (r != SaveStore::kOk) return CardRestore::kFailed;
    auto all = [&] {
        if (!store->create("banner.bin", head[0x0C], head[0x0D]) || !store->write(&head[0x20], banner)) return false;
        for (Item& it : items) {
            if (it.skip) continue;
            if (it.folder) {
                if (!store->folder(it.name, it.perm, it.attr)) return false;
                continue;
            }
            if (!store->create(it.name, it.perm, it.attr)) return false;
            u8 iv[16];
            std::memcpy(iv, it.iv, 16);
            for (u32 off = 0; off < it.size;) {
                const u32 n = std::min(kChunk, it.size - off);
                Bytes chunk;
                if (!card.read(path, chunk, it.at + off, padded(n)) || chunk.size() != padded(n)) return false;
                u8 next[16];
                std::memcpy(next, &chunk[chunk.size() - 16], 16);
                if (!s.card_decrypt(iv, chunk) || !store->write(chunk.data(), n)) return false;
                std::memcpy(iv, next, 16);
                off += n;
            }
        }
        return store->commit();
    };
    const bool ok = all();
    store->end();
    return !ok ? CardRestore::kFailed : left ? CardRestore::kPartly : CardRestore::kOk;
}

}  // namespace mnw
