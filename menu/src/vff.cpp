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

bool short_char(char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c && std::strchr("$%'-_@~`!(){}^#&", c)); }

// The eleven bytes of a folder entry for a name, and whether that says all of it. A name with small
// letters or too long for 8.3 is written out in pieces ahead of its entry.
bool short_form(const std::string& name, u8 out[11]) {
    const size_t dot = name.rfind('.');
    const std::string base = name.substr(0, dot), ext = dot == std::string::npos ? "" : name.substr(dot + 1);
    bool whole = !base.empty() && base.size() <= 8 && ext.size() <= 3 && base.find('.') == std::string::npos;
    std::memset(out, ' ', 11);
    for (int part = 0; part < 2; part++) {
        const std::string& from = part ? ext : base;
        size_t n = 0;
        for (char c : from) {
            const char up = c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
            if (up != c || !short_char(up)) whole = false;
            if (short_char(up) && n < (part ? 3u : 8u)) out[(part ? 8 : 0) + n++] = (u8)up;
        }
    }
    // Cut short, it is marked as a stand-in: CDB~1.CON.
    if (base.size() > 8 || ext.size() > 3) {
        size_t n = 0;
        while (n < 6 && out[n] != ' ') n++;
        out[n] = '~';
        out[n + 1] = '1';
    }
    return whole;
}

void put16(u8* p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }

// The entries that name one file or folder, 32 bytes each; names here are plain ASCII.
Bytes entry_for(const std::string& name, bool folder, u32 cluster, u32 size, u16 date, u16 time) {
    u8 brief[11];
    const bool whole = short_form(name, brief);
    Bytes out;
    if (!whole) {
        u8 sum = 0;
        for (u8 c : brief) sum = (u8)(((sum & 1) << 7) + (sum >> 1) + c);
        static const u8 kAt[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
        const size_t pieces = (name.size() + 12) / 13;
        for (size_t i = pieces; i-- > 0;) {            // the last piece first
            u8 e[32] = {};
            e[0] = (u8)((i + 1) | (i + 1 == pieces ? 0x40 : 0));
            e[11] = 0x0F;
            e[13] = sum;
            for (size_t k = 0; k < 13; k++) {
                const size_t at = i * 13 + k;
                put16(e + kAt[k], at < name.size() ? (u8)name[at] : at == name.size() ? 0 : 0xFFFF);
            }
            out.insert(out.end(), e, e + 32);
        }
    }
    u8 e[32] = {};
    std::memcpy(e, brief, 11);
    e[11] = folder ? 0x10 : 0x20;
    put16(e + 14, time);
    put16(e + 16, date);
    put16(e + 18, date);
    put16(e + 22, time);
    put16(e + 24, date);
    put16(e + 26, cluster);
    put16(e + 28, size);
    put16(e + 30, size >> 16);
    out.insert(out.end(), e, e + 32);
    return out;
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
    // The console makes room for a table of entries as wide as the whole file's clusters would need,
    // and then, as FAT has it, goes by the clusters there are for data: its send box, 2 MB, has
    // entries of 12 bits in a table with room for 16.
    const int sized = count >= 0xFFF5 ? 32 : count >= 0xFF5 ? 16 : 12;
    if (sized == 32 || !count) return false;          // the console's are far smaller than that
    const u32 fat = ((count * sized + 7) / 8 + cluster_ - 1) / cluster_ * cluster_;
    root_ = kHeader + 2 * fat;                        // there are two copies of the table
    data_ = root_ + kRootBytes;
    if (size <= data_) return false;
    bits_ = (size - data_) / cluster_ < 0xFF5 ? 12 : 16;
    end_ = std::min(2 + (size - data_) / cluster_, fat * 8 / (u32)bits_);
    if (!nand.read(file, fat_, kHeader, fat) || fat_.size() != fat) { fat_.clear(); return false; }
    return true;
}

u32 Vff::get(u32 c) const {
    if (bits_ == 16) return le16(&fat_[c * 2]);
    const u32 pair = le16(&fat_[c + c / 2]);
    return c & 1 ? pair >> 4 : pair & 0xFFF;
}

void Vff::set(u32 c, u32 v) {
    if (bits_ == 16) { put16(&fat_[c * 2], v); return; }
    const u32 at = c + c / 2, pair = le16(&fat_[at]);
    put16(&fat_[at], c & 1 ? (pair & 0x000F) | (v & 0xFFF) << 4 : (pair & 0xF000) | (v & 0xFFF));
}

bool Vff::store(u32 first, u32 last, const Patch& patch) {
    const u32 from = bits_ == 16 ? first * 2 : first + first / 2, to = (bits_ == 16 ? last * 2 : last + last / 2) + 2;
    const Bytes piece(fat_.begin() + from, fat_.begin() + to);
    return patch(file_, kHeader + from, piece) && patch(file_, kHeader + (u32)fat_.size() + from, piece);
}

std::vector<u32> Vff::chain(u32 c) const {
    std::vector<u32> out;
    const u32 end = bits_ == 12 ? 0xFF0 : 0xFFF0, limit = (u32)fat_.size() * 8 / bits_;
    while (c >= 2 && c < end && c < limit && out.size() < limit) {             // a looping chain stops at the limit
        out.push_back(c);
        c = get(c);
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

bool Vff::reload() {
    Bytes fat;
    if (fat_.empty() || !nand_->read(file_, fat, kHeader, (u32)fat_.size()) || fat.size() != fat_.size()) return false;
    fat_.swap(fat);
    blocks_.clear();
    return true;
}

bool Vff::fresh(const std::string& path, Entry& out, std::vector<u32>& clusters) {
    if (!reload() || !find(path, out) || out.folder || out.slots.empty()) return false;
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

u32 Vff::free_bytes() const {
    if (fat_.empty()) return 0;
    u32 n = 0;
    for (u32 c = 2; c < end_; c++) n += !get(c);
    return n * cluster_;
}

bool Vff::create(const std::string& path, const Bytes& data, u16 date, u16 time, const Patch& patch) {
    if (!patch || !reload()) return false;
    std::vector<std::string> parts;
    for (size_t at = 0; at < path.size();) {
        const size_t end = std::min(path.find('/', at), path.size());
        if (end > at) parts.push_back(path.substr(at, end - at));
        at = end + 1;
    }
    if (parts.empty()) return false;
    // How far the way is there already.
    u32 into = 0;                                      // the deepest folder there is; 0: the root
    size_t have = 0;
    for (; have < parts.size(); have++) {
        bool found = false;
        for (const Entry& e : entries(into))
            if (lower(e.name) == lower(parts[have])) {
                if (have + 1 == parts.size() || !e.folder) return false;        // there is such a file already
                into = e.cluster;
                found = true;
                break;
            }
        if (!found) break;
    }
    // Clusters nothing uses, handed out from the front.
    u32 next = 2;
    std::vector<u32> taken;
    auto take = [&](size_t n, std::vector<u32>& out) {
        for (; out.size() < n && next < end_; next++)
            if (!get(next)) { out.push_back(next); taken.push_back(next); }
        return out.size() == n;
    };
    std::vector<u32> body, made;                       // the file's clusters, and one for each new folder
    if (!take((data.size() + cluster_ - 1) / cluster_, body)) return false;
    const size_t folders = parts.size() - 1 - have;
    if (!take(folders, made)) return false;
    // What goes into the folder that is there: the first new folder, or the file itself.
    const Bytes link = folders ? entry_for(parts[have], true, made[0], 0, date, time)
                               : entry_for(parts[have], false, body.empty() ? 0 : body[0], (u32)data.size(), date, time);
    // Free places for it there, one after the other.
    std::vector<u32> in = into ? chain(into) : std::vector<u32>();
    Bytes all;
    if (!into) { if (!nand_->read(file_, all, root_, kRootBytes) || all.size() != kRootBytes) return false; }
    else for (u32 c : in) {
        const Bytes* b = block(c);
        if (!b) return false;
        all.insert(all.end(), b->begin(), b->end());
    }
    const size_t wanted = link.size() / 32;
    std::vector<u32> places;
    for (size_t at = 0; at + 32 <= all.size() && places.size() < wanted; at += 32) {
        if (all[at] && all[at] != 0xE5) { places.clear(); continue; }
        places.push_back(into ? data_ + (in[at / cluster_] - 2) * cluster_ + (u32)(at % cluster_) : root_ + (u32)at);
    }
    std::vector<u32> longer;                           // the folder grows by one cluster
    if (places.size() < wanted) {
        if (!into || !take(1, longer)) return false;   // the root cannot
        places.clear();
    }

    auto at_cluster = [&](u32 c) { return data_ + (c - 2) * cluster_; };
    for (size_t i = 0; i < body.size(); i++) {
        Bytes piece(data.begin() + i * cluster_, data.begin() + std::min<size_t>((i + 1) * cluster_, data.size()));
        piece.resize(cluster_, 0);
        if (!patch(file_, at_cluster(body[i]), piece)) return false;
    }
    for (size_t i = folders; i-- > 0;) {               // the deepest first
        auto dots = [&](const char* name, u32 to) {   // "." and "..": never written out long
            Bytes e = entry_for(name, true, to, 0, date, time);
            e.erase(e.begin(), e.end() - 32);
            std::memset(e.data(), ' ', 11);
            std::memcpy(e.data(), name, std::strlen(name));
            return e;
        };
        Bytes b = dots(".", made[i]);
        const Bytes up = dots("..", i ? made[i - 1] : into);
        b.insert(b.end(), up.begin(), up.end());
        const bool last = i + 1 == folders;
        const Bytes child = entry_for(parts[have + i + 1], !last, last ? (body.empty() ? 0 : body[0]) : made[i + 1], last ? (u32)data.size() : 0, date, time);
        b.insert(b.end(), child.begin(), child.end());
        b.resize(cluster_, 0);
        if (!patch(file_, at_cluster(made[i]), b)) return false;
    }
    if (!longer.empty()) {
        Bytes b = link;
        b.resize(cluster_, 0);
        if (!patch(file_, at_cluster(longer[0]), b)) return false;
    }

    // The table, both copies: what is new first, then (if the folder grew) the join to it.
    auto mark = [&](u32 c, u32 v) {
        set(c, v);
        return store(c, c, patch);
    };
    for (size_t i = 0; i < body.size(); i++)
        if (!mark(body[i], i + 1 < body.size() ? body[i + 1] : 0xFFFF)) return false;
    for (u32 c : made) if (!mark(c, 0xFFFF)) return false;
    blocks_.clear();
    if (!longer.empty()) {
        // A folder is read up to its first place never used, so there must be none before the new cluster.
        for (size_t at = 0; at + 32 <= all.size(); at += 32)
            if (!all[at] && !patch(file_, data_ + (in[at / cluster_] - 2) * cluster_ + (u32)(at % cluster_), Bytes(1, 0xE5))) return false;
        return mark(longer[0], 0xFFFF) && mark(in.back(), longer[0]);
    }
    // The entry that makes it all there; the plain one last.
    for (size_t i = 0; i < wanted; i++)
        if (!patch(file_, places[i], Bytes(link.begin() + i * 32, link.begin() + (i + 1) * 32))) return false;
    return true;
}

bool Vff::replace(const std::string& path, const Bytes& data, u16 date, u16 time, const Patch& patch) {
    if (fat_.empty() || !patch || data.empty()) return false;
    Entry e;
    std::vector<u32> old;
    if (!fresh(path, e, old)) return false;
    std::vector<u32> body;
    const size_t wanted = (data.size() + cluster_ - 1) / cluster_;
    for (u32 c = 2; c < end_ && body.size() < wanted; c++)
        if (!get(c)) body.push_back(c);
    if (body.size() < wanted) return false;
    for (size_t i = 0; i < body.size(); i++) {
        Bytes piece(data.begin() + i * cluster_, data.begin() + std::min<size_t>((i + 1) * cluster_, data.size()));
        piece.resize(cluster_, 0);
        if (!patch(file_, data_ + (body[i] - 2) * cluster_, piece)) return false;
    }
    auto mark = [&](u32 c, u32 v) {
        set(c, v);
        return store(c, c, patch);
    };
    for (size_t i = 0; i < body.size(); i++)
        if (!mark(body[i], i + 1 < body.size() ? body[i + 1] : 0xFFFF)) return false;
    // From byte 18 of the plain entry: opened on, (nothing), changed at, changed on, first cluster, size.
    u8 tail[14] = {};
    put16(tail, date);
    put16(tail + 4, time);
    put16(tail + 6, date);
    put16(tail + 8, body[0]);
    put16(tail + 10, (u32)data.size());
    put16(tail + 12, (u32)data.size() >> 16);
    blocks_.clear();
    if (!patch(file_, e.slots.back() + 18, Bytes(tail, tail + 14))) return false;
    for (u32 c : old) if (!mark(c, 0)) return false;
    return true;
}

bool Vff::remove(const std::string& path, const Patch& patch) {
    if (fat_.empty() || !patch) return false;
    Entry e;
    std::vector<u32> clusters;
    if (!fresh(path, e, clusters)) return false;
    // The entry first: should the rest not get done, some room is lost, but nothing points at free room.
    for (u32 at : e.slots)
        if (!patch(file_, at, Bytes(1, 0xE5))) return false;
    for (u32 c : clusters) set(c, 0);
    std::vector<u32> freed = clusters;
    std::sort(freed.begin(), freed.end());
    for (size_t i = 0; i < freed.size();) {
        size_t run = 1;                               // neighbours are written in one go
        while (i + run < freed.size() && freed[i + run] == freed[i] + run) run++;
        if (!store(freed[i], freed[i + run - 1], patch)) return false;
        i += run;
    }
    return true;
}

}  // namespace mnw
