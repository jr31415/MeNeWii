#include "vff.h"

#include <algorithm>

namespace mnw {

namespace {
constexpr u32 kHeader = 0x20, kRootBytes = 0x1000;
u32 le16(const u8* p) { return p[0] | p[1] << 8; }
u32 le32(const u8* p) { return le16(p) | le16(p + 2) << 16; }

// "CDB~1.CON" from the eleven bytes of a folder entry.
std::string short_name(const u8* e) {
    std::string name((const char*)e, 8), ext((const char*)e + 8, 3);
    name.erase(name.find_last_not_of(' ') + 1);
    ext.erase(ext.find_last_not_of(' ') + 1);
    return ext.empty() ? name : name + "." + ext;
}
}  // namespace

bool Vff::open(Nand& nand, const std::string& file) {
    nand_ = &nand;
    file_ = file;
    fat_.clear();
    blocks_.clear();
    Bytes h;
    if (!nand.read(file, h, 0, kHeader) || h.size() < kHeader || std::memcmp(h.data(), "VFF ", 4)) return false;
    const View v(h);
    const u32 size = v.r32(8);
    cluster_ = v.r16(12) * 16u;
    if (cluster_ < 512 || cluster_ > 0x8000 || (cluster_ & (cluster_ - 1))) return false;
    const u32 count = size / cluster_;
    bits_ = count >= 0xFFF5 ? 32 : count >= 0xFF5 ? 16 : 12;
    if (bits_ == 32 || !count) return false;          // the console's are far smaller than that
    const u32 fat = ((count * bits_ + 7) / 8 + cluster_ - 1) / cluster_ * cluster_;
    root_ = kHeader + 2 * fat;                        // there are two copies of the table
    data_ = root_ + kRootBytes;
    if (!nand.read(file, fat_, kHeader, fat) || fat_.size() != fat) { fat_.clear(); return false; }
    return true;
}

std::vector<u32> Vff::chain(u32 c) const {
    std::vector<u32> out;
    const u32 end = bits_ == 12 ? 0xFF0 : 0xFFF0, limit = (u32)fat_.size() * 8 / bits_;
    while (c >= 2 && c < end && c < limit && out.size() < limit) {             // a looping chain stops at the limit
        out.push_back(c);
        if (bits_ == 16) c = le16(&fat_[c * 2]);
        else { const u32 pair = le16(&fat_[c + c / 2]); c = c & 1 ? pair >> 4 : pair & 0xFFF; }
    }
    return out;
}

const Bytes* Vff::block(u32 c) {
    const auto found = blocks_.find(c);
    if (found != blocks_.end()) return &found->second;
    Bytes b;
    if (!nand_->read(file_, b, data_ + (c - 2) * cluster_, cluster_) || b.size() != cluster_) return nullptr;
    return &(blocks_[c] = std::move(b));
}

std::vector<Vff::Entry> Vff::entries(u32 cluster) {
    Bytes all;
    const std::vector<u32> in = cluster ? chain(cluster) : std::vector<u32>();
    auto offset = [&](size_t at) { return cluster ? data_ + (in[at / cluster_] - 2) * cluster_ + (u32)(at % cluster_) : root_ + (u32)at; };
    std::vector<u32> slots;
    if (!cluster) {
        if (!nand_->read(file_, all, root_, kRootBytes)) all.clear();
    } else {
        for (u32 c : in) {
            const Bytes* b = block(c);
            if (!b) break;
            all.insert(all.end(), b->begin(), b->end());
        }
    }
    std::vector<Entry> out;
    std::vector<u32> longer;                          // a long name comes in pieces ahead of its entry
    for (size_t at = 0; at + 32 <= all.size(); at += 32) {
        const u8* e = &all[at];
        if (!e[0]) break;
        if (e[0] == 0xE5) { longer.clear(); slots.clear(); continue; }
        slots.push_back(offset(at));
        if (e[11] == 0x0F) {
            static const u8 kAt[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
            std::vector<u32> piece;                   // the last piece is stored first
            for (u8 o : kAt) { const u32 ch = le16(e + o); if (!ch || ch == 0xFFFF) break; piece.push_back(ch); }
            longer.insert(longer.begin(), piece.begin(), piece.end());
            continue;
        }
        Entry n;
        for (u32 ch : longer) put_utf8(n.name, ch);
        longer.clear();
        n.slots.swap(slots);
        slots.clear();
        if (e[11] & 0x08) continue;                   // the volume's label
        if (n.name.empty()) n.name = short_name(e);
        if (n.name == "." || n.name == "..") continue;
        n.folder = (e[11] & 0x10) != 0;
        n.cluster = le16(e + 26);
        n.size = le32(e + 28);
        out.push_back(std::move(n));
    }
    return out;
}

bool Vff::find(const std::string& path, Entry& out) {
    out = {"", true, 0, 0, {}};                       // the root
    for (size_t at = 0; at < path.size();) {
        const size_t end = std::min(path.find('/', at), path.size());
        if (end > at) {
            if (!out.folder) return false;
            const std::string want = lower(path.substr(at, end - at));
            bool found = false;
            for (const Entry& e : entries(out.cluster)) if (lower(e.name) == want) { out = e; found = true; break; }
            if (!found) return false;
        }
        at = end + 1;
    }
    return true;
}

std::vector<Vff::Entry> Vff::list(const std::string& folder) {
    Entry e;
    if (fat_.empty() || !find(folder, e) || !e.folder) return {};
    return entries(e.cluster);
}

bool Vff::read(const std::string& path, Bytes& out, u32 off, u32 len) {
    out.clear();
    Entry e;
    if (fat_.empty() || !find(path, e) || e.folder) return false;
    off = std::min(off, e.size);
    len = std::min(len, e.size - off);
    const std::vector<u32> clusters = chain(e.cluster);
    while (out.size() < len) {
        const u32 at = off + (u32)out.size(), first = at / cluster_, in = at % cluster_;
        if (first >= clusters.size()) return false;
        u32 run = 1;                                  // clusters that follow each other are read in one go
        while (first + run < clusters.size() && clusters[first + run] == clusters[first] + run && run * cluster_ - in < len - out.size()) run++;
        const u32 n = std::min(run * cluster_ - in, len - (u32)out.size());
        Bytes part;
        if (!nand_->read(file_, part, data_ + (clusters[first] - 2) * cluster_ + in, n) || part.size() != n) return false;
        out.insert(out.end(), part.begin(), part.end());
    }
    return true;
}

bool Vff::fresh(const std::string& path, Entry& out, std::vector<u32>& clusters) {
    Bytes fat;
    if (!nand_->read(file_, fat, kHeader, (u32)fat_.size()) || fat.size() != fat_.size()) return false;
    fat_.swap(fat);
    blocks_.clear();
    if (!find(path, out) || out.folder || out.slots.empty()) return false;
    clusters = chain(out.cluster);
    return clusters.size() == (out.size + cluster_ - 1) / cluster_;             // not in order: leave it be
}

bool Vff::rewrite(const std::string& path, const std::vector<Part>& parts, u16 date, u16 time, const Patch& patch) {
    Entry e;
    std::vector<u32> clusters;
    if (fat_.empty() || !patch || !fresh(path, e, clusters)) return false;
    for (const Part& part : parts)
        if (part.off > e.size || part.data.size() > e.size - part.off) return false;
    for (const Part& part : parts)
        for (size_t done = 0; done < part.data.size();) {
            const u32 at = part.off + (u32)done, in = at % cluster_;
            const size_t n = std::min<size_t>(cluster_ - in, part.data.size() - done);
            if (!patch(file_, data_ + (clusters[at / cluster_] - 2) * cluster_ + in, Bytes(part.data.begin() + done, part.data.begin() + done + n))) return false;
            done += n;
        }
    // The last of its entries is the plain one: 18 opened on, 22 changed at, 24 changed on.
    const u8 d[2] = {(u8)date, (u8)(date >> 8)}, t[2] = {(u8)time, (u8)(time >> 8)};
    blocks_.clear();
    return patch(file_, e.slots.back() + 18, Bytes(d, d + 2)) && patch(file_, e.slots.back() + 22, Bytes{t[0], t[1], d[0], d[1]});
}

bool Vff::remove(const std::string& path, const Patch& patch) {
    if (fat_.empty() || bits_ != 16 || !patch) return false;
    Entry e;
    std::vector<u32> clusters;
    if (!fresh(path, e, clusters)) return false;
    // The entry first: should the rest not get done, some room is lost, but nothing points at free room.
    for (u32 at : e.slots)
        if (!patch(file_, at, Bytes(1, 0xE5))) return false;
    for (u32 c : clusters) fat_[c * 2] = fat_[c * 2 + 1] = 0;
    std::vector<u32> freed = clusters;
    std::sort(freed.begin(), freed.end());
    for (size_t i = 0; i < freed.size();) {
        size_t run = 1;                               // neighbours are written in one go
        while (i + run < freed.size() && freed[i + run] == freed[i] + run) run++;
        const u32 off = freed[i] * 2;
        const Bytes piece(fat_.begin() + off, fat_.begin() + off + run * 2);
        for (u32 table = 0; table < 2; table++)
            if (!patch(file_, kHeader + table * (u32)fat_.size() + off, piece)) return false;
        i += run;
    }
    return true;
}

}  // namespace mnw
