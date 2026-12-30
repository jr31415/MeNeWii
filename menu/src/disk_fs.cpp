#include "disk_fs.h"

#include <algorithm>

namespace mnw {

namespace {
u32 le16(const u8* p) { return (u32)p[0] | (u32)p[1] << 8; }
u32 le32(const u8* p) { return le16(p) | le16(p + 2) << 16; }
u64 le64(const u8* p) { return (u64)le32(p) | (u64)le32(p + 4) << 32; }

constexpr size_t kMostRuns = 1u << 20;                // of one file or folder
constexpr u32 kMostFolder = 8u << 20;                 // bytes of a folder that are looked through
}  // namespace

// One partition. What a format gives is its root, what a folder holds, and where a file's bytes are.
class Filesystem {
public:
    struct Item { std::string name; bool folder; u64 id; };
    Filesystem(const ReadSectors& read, u32 ssize, u64 start) : read_(read), ssize_(ssize), start_(start) {}
    virtual ~Filesystem() {}
    virtual u64 root() = 0;
    virtual bool list(u64 folder, std::vector<Item>& out) = 0;
    virtual bool locate(u64 file, FileMap& out) = 0;
    virtual bool length(u64 file, u64& bytes) = 0;    // without following where it all lies

    // The entry at `path`.
    bool find(const std::string& path, Item& out) {
        out = {"", true, root()};
        for (size_t a = 0; a < path.size();) {
            const size_t b = std::min(path.find('/', a), path.size());
            const std::string name = lower(path.substr(a, b - a));
            a = b + 1;
            if (name.empty()) continue;
            if (!out.folder) return false;
            const std::vector<Item>& items = folder(out.id);
            const auto it = std::find_if(items.begin(), items.end(), [&](const Item& i) { return lower(i.name) == name; });
            if (it == items.end()) return false;
            out = *it;
        }
        return true;
    }

    // A folder's entries, read once: many files are looked up in the same few folders.
    const std::vector<Item>& folder(u64 id) {
        const auto known = folders_.find(id);
        if (known != folders_.end()) return known->second;
        std::vector<Item> items;
        if (!list(id, items)) items.clear();
        return folders_[id] = std::move(items);
    }

private:
    std::map<u64, std::vector<Item>> folders_;

protected:
    // Sectors counted from the partition's start; false if they are beyond what can be numbered.
    bool sectors(u64 sector, u32 count, u8* out) {
        const u64 at = start_ + sector;
        return at + count < kNowhere && read_((u32)at, count, out);
    }
    bool bytes(u64 off, size_t len, u8* out) {
        std::vector<u8> s(ssize_);
        while (len) {
            const u32 within = (u32)(off % ssize_);
            if (!within && len >= ssize_) {
                const u32 n = (u32)std::min<u64>(len / ssize_, 64);
                if (!sectors(off / ssize_, n, out)) return false;
                off += (u64)n * ssize_; out += (size_t)n * ssize_; len -= (size_t)n * ssize_;
                continue;
            }
            if (!sectors(off / ssize_, 1, s.data())) return false;
            const size_t n = std::min<size_t>(ssize_ - within, len);
            std::memcpy(out, s.data() + within, n);
            off += n; out += n; len -= n;
        }
        return true;
    }
    // The whole of something mapped, for folders and tables.
    bool load(const FileMap& m, std::vector<u8>& out, u32 most) {
        if (m.size > most) return false;
        out.assign((size_t)((m.size + ssize_ - 1) / ssize_ * ssize_), 0);
        size_t at = 0;
        for (const FileMap::Run& r : m.runs) {
            const size_t n = std::min<size_t>((size_t)r.count * ssize_, out.size() - at);
            if (r.sector != kNowhere && !read_(r.sector, (u32)(n / ssize_), out.data() + at)) return false;
            at += n;
            if (at == out.size()) break;
        }
        out.resize((size_t)m.size);
        return true;
    }
    // Adds `count` sectors of the partition from `sector` (or of nothing) to a map.
    bool add(FileMap& m, u64 sector, u64 count, bool nowhere) {
        if (!count) return true;
        const u64 at = start_ + sector;
        if (count >= kNowhere || (!nowhere && at + count >= kNowhere) || m.runs.size() >= kMostRuns) return false;
        const u32 s = nowhere ? kNowhere : (u32)at;
        if (!m.runs.empty()) {
            FileMap::Run& last = m.runs.back();
            if ((nowhere && last.sector == kNowhere) || (!nowhere && last.sector != kNowhere && last.sector + last.count == s)) { last.count += (u32)count; return true; }
        }
        m.runs.push_back({s, (u32)count});
        return true;
    }
    // No more than the file fills; what the format left out at its end is nothing.
    bool finish(FileMap& m) {
        u64 left = (m.size + ssize_ - 1) / ssize_;
        for (size_t i = 0; i < m.runs.size(); i++) {
            if (m.runs[i].count >= left) { m.runs[i].count = (u32)left; m.runs.resize(left ? i + 1 : i); return true; }
            left -= m.runs[i].count;
        }
        return !left || (left < kNowhere && (m.runs.push_back({kNowhere, (u32)left}), true));
    }

    ReadSectors read_;
    u32 ssize_;
    u64 start_;
};

namespace {

// ---- FAT32 ----------------------------------------------------------------------------------------

class Fat32 : public Filesystem {
public:
    using Filesystem::Filesystem;
    bool open(const u8* boot) {
        per_cluster_ = boot[13];
        const u32 reserved = le16(boot + 14), copies = boot[16], size = le32(boot + 36);
        if (le16(boot + 11) != ssize_ || !per_cluster_ || per_cluster_ & (per_cluster_ - 1) || !reserved || !copies || copies > 4 || !size || le16(boot + 22) || le16(boot + 17)) return false;
        fat_ = reserved;
        data_ = fat_ + (u64)copies * size;
        root_ = le32(boot + 44);
        table_.resize((size_t)ssize_ * kTable);
        return root_ >= 2;
    }
    u64 root() override { return root_; }

    bool list(u64 folder, std::vector<Item>& out) override {
        FileMap m;
        if (!chain((u32)folder, m)) return false;
        for (const FileMap::Run& r : m.runs) m.size += (u64)r.count * ssize_;
        std::vector<u8> d;
        if (!load(m, d, kMostFolder)) return false;
        std::vector<u16> long_name;
        for (size_t at = 0; at + 32 <= d.size(); at += 32) {
            const u8* e = &d[at];
            if (!e[0]) break;
            if (e[0] == 0xE5) { long_name.clear(); continue; }
            if (e[11] == 0x0F) {                      // a piece of a long name, the last piece first
                static const int kAt[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
                const u32 part = e[0] & 0x1F;
                if (!part || part > 20) { long_name.clear(); continue; }
                if (e[0] & 0x40) long_name.assign(part * 13, 0);
                if (part * 13 <= long_name.size())
                    for (int i = 0; i < 13; i++) long_name[(part - 1) * 13 + i] = (u16)le16(e + kAt[i]);
                continue;
            }
            if (e[11] & 0x08) { long_name.clear(); continue; }      // the volume's own name
            std::string name;
            for (const u16 c : long_name) { if (!c || c == 0xFFFF) break; put_utf8(name, c); }
            long_name.clear();
            if (name.empty()) {
                for (int i = 0; i < 8 && e[i] != ' '; i++) name += (char)e[i];
                if (e[8] != ' ') name += '.';
                for (int i = 8; i < 11 && e[i] != ' '; i++) name += (char)e[i];
            }
            if (name == "." || name == "..") continue;
            const bool is_folder = (e[11] & 0x10) != 0;
            const u32 cluster = le16(e + 20) << 16 | le16(e + 26);
            // A file is known by its first cluster and its length together.
            out.push_back({name, is_folder, (u64)le32(e + 28) << 32 | cluster});
            if (is_folder) out.back().id = cluster;
        }
        return true;
    }

    bool length(u64 file, u64& bytes) override { bytes = file >> 32; return true; }
    bool locate(u64 file, FileMap& out) override {
        out = FileMap();
        out.size = file >> 32;
        return !out.size || (chain((u32)file, out) && finish_exact(out));
    }

private:
    bool finish_exact(FileMap& m) {                   // a chain that ends before the file does is broken
        u64 have = 0;
        for (const FileMap::Run& r : m.runs) have += r.count;
        return have * ssize_ >= m.size && finish(m);
    }
    bool chain(u32 first, FileMap& out) {
        u32 n = 0;
        for (u32 c = first; c < 0x0FFFFFF8;) {
            if (c < 2 || ++n > (1u << 22) || !add(out, data_ + (u64)(c - 2) * per_cluster_, per_cluster_, false)) return false;
            const u64 sector = fat_ + c / (ssize_ / 4) / kTable * kTable;
            if (sector != held_) {
                if (!sectors(sector, kTable, table_.data())) return false;
                held_ = sector;
            }
            c = le32(&table_[c % (ssize_ / 4 * kTable) * 4]) & 0x0FFFFFFF;
        }
        return true;
    }
    static constexpr u32 kTable = 32;                 // sectors of the table held at a time
    u32 per_cluster_ = 0, root_ = 0;
    u64 fat_ = 0, data_ = 0, held_ = ~0ull;
    std::vector<u8> table_;
};

// ---- ext2, ext3 and ext4 --------------------------------------------------------------------------

class Ext : public Filesystem {
public:
    using Filesystem::Filesystem;
    bool open(const u8* super) {                      // the 1024 bytes at byte 1024
        if (le16(super + 0x38) != 0xEF53) return false;
        const u32 log = le32(super + 0x18), incompat = le32(super + 0x60);
        if (log > 6) return false;
        block_ = 1024u << log;
        per_group_ = le32(super + 0x28);
        inode_size_ = le32(super + 0x4C) ? le16(super + 0x58) : 128;
        desc_size_ = incompat & 0x80 ? std::max(32u, le16(super + 0xFE)) : 32;
        table_ = le32(super + 0x14) + 1ull;
        typed_ = (incompat & 0x2) != 0;              // a folder's entries say what each is
        // Known: file types, a journal not yet played back, extents, 64 bits, groups laid out flexibly,
        // the larger folders' index, a checksum seed. Anything else may move things: left alone.
        if (incompat & ~(0x2u | 0x4u | 0x40u | 0x80u | 0x200u | 0x2000u | 0x4000u)) return false;
        return per_group_ && inode_size_ >= 128 && inode_size_ <= block_ && block_ % ssize_ == 0 && desc_size_ <= 1024;
    }
    u64 root() override { return 2; }

    bool list(u64 folder, std::vector<Item>& out) override {
        FileMap m;
        std::vector<u8> d;
        if (!locate(folder, m) || !load(m, d, kMostFolder)) return false;
        for (size_t at = 0; at + 8 <= d.size();) {
            const u32 inode = le32(&d[at]), length = le16(&d[at + 4]), name_length = d[at + 6];
            if (length < 8 || at + length > d.size()) break;
            if (inode && name_length && 8 + name_length <= length) {
                const std::string name((const char*)&d[at + 8], name_length);
                if (name != "." && name != "..") {
                    u8 node[128];
                    const u8 type = d[at + 7];
                    if (typed_ && (type == 1 || type == 2)) out.push_back({name, type == 2, inode});
                    else if (typed_ && type) {}       // neither a file nor a folder
                    else
if (read_inode(inode, node)) {
                        const u32 kind = le16(node) & 0xF000;
                        if (kind == 0x4000 || kind == 0x8000) out.push_back({name, kind == 0x4000, inode});
                    }
                }
            }
            at += length;
        }
        return true;
    }

    bool length(u64 file, u64& bytes) override {
        u8 node[128];
        if (!read_inode((u32)file, node)) return false;
        bytes = le32(node + 4) | (u64)le32(node + 0x6C) << 32;
        return true;
    }
    bool locate(u64 file, FileMap& out) override {
        out = FileMap();
        u8 node[128];
        if (!read_inode((u32)file, node)) return false;
        const u32 flags = le32(node + 0x20);
        if (flags & 0x10000000) return false;         // kept inside the inode
        out.size = le32(node + 4) | (u64)le32(node + 0x6C) << 32;
        const u64 blocks = (out.size + block_ - 1) / block_;
        u64 next = 0;                                 // the file's block the map has got to
        if (flags & 0x80000) {
            if (!extents(node + 0x28, 60, 5, next, out)) return false;
        } else {
            for (int i = 0; i < 12 && next < blocks; i++)
                if (!put(out, next, le32(node + 0x28 + i * 4), 1)) return false;
            for (int level = 1; level <= 3 && next < blocks; level++)
                if (!indirect(le32(node + 0x28 + (11 + level) * 4), level, blocks, next, out)) return false;
        }
        return finish(out);
    }

private:
    bool read_inode(u32 n, u8 out[128]) {
        if (!n) return false;
        const u32 group = (n - 1) / per_group_, index = (n - 1) % per_group_;
        u8 desc[64] = {};
        if (!bytes(table_ * block_ + (u64)group * desc_size_, std::min(desc_size_, 64u), desc)) return false;
        const u64 at = le32(desc + 8) | (desc_size_ >= 64 ? (u64)le32(desc + 0x28) << 32 : 0);
        return at && bytes(at * block_ + (u64)index * inode_size_, 128, out);
    }
    // `count` blocks of the file, from the volume's block `from` (0: a hole).
    bool put(FileMap& m, u64& next, u64 from, u64 count) {
        const u32 per = block_ / ssize_;
        next += count;
        return add(m, from * per, count * per, from == 0);
    }
    bool extents(const u8* node, size_t room, int depth_left, u64& next, FileMap& out) {
        const u32 count = le16(node + 2), depth = le16(node + 6);
        if (le16(node) != 0xF30A || 12 + (size_t)count * 12 > room || (int)depth >= depth_left) return false;
        for (u32 i = 0; i < count; i++) {
            const u8* e = node + 12 + i * 12;
            if (depth) {
                std::vector<u8> child(block_);
                if (!bytes((le32(e + 4) | (u64)le16(e + 8) << 32) * block_, block_, child.data()) || !extents(child.data(), block_, (int)depth, next, out)) return false;
                continue;
            }
            const u64 at = le32(e);
            u32 length = le16(e + 4);
            const bool unwritten = length > 32768;    // set aside, reads as noughts
            if (unwritten) length -= 32768;
            if (at < next) return false;
            if (at > next && !put(out, next, 0, at - next)) return false;
            if (!put(out, next, unwritten ? 0 : le32(e + 8) | (u64)le16(e + 6) << 32, length)) return false;
        }
        return true;
    }
    bool indirect(u32 block, int level, u64 blocks, u64& next, FileMap& out) {
        const u32 per = block_ / 4;
        u64 covers = 1;
        for (int i = 0; i < level; i++) covers *= per;
        if (!block) return put(out, next, 0, std::min(covers, blocks - next));
        std::vector<u8> t(block_);
        if (!bytes((u64)block * block_, block_, t.data())) return false;
        for (u32 i = 0; i < per && next < blocks; i++) {
            if (level > 1) { if (!indirect(le32(&t[i * 4]), level - 1, blocks, next, out)) return false; }
            else if (!put(out, next, le32(&t[i * 4]), 1)) return false;
        }
        return true;
    }
    u32 block_ = 0, per_group_ = 0, inode_size_ = 0, desc_size_ = 0;
    bool typed_ = false;
    u64 table_ = 0;
};

// ---- NTFS -----------------------------------------------------------------------------------------

class Ntfs : public Filesystem {
public:
    using Filesystem::Filesystem;
    bool open(const u8* boot) {
        if (std::memcmp(boot + 3, "NTFS    ", 8) || le16(boot + 11) != ssize_) return false;
        const u32 per = boot[13] <= 0x80 ? boot[13] : 1u << (256 - boot[13]);
        if (!per || per & (per - 1) || per > (1u << 16)) return false;
        cluster_ = (u64)per * ssize_;
        auto length = [&](u8 v) -> u64 { return v < 0x80 ? v * cluster_ : 1ull << std::min(256 - v, 30); };
        record_ = (u32)length(boot[0x40]);
        if (record_ < 512 || record_ > 65536 || record_ % 512) return false;
        // The table of files describes itself in its first record.
        const u64 at = le64(boot + 0x30) * cluster_;
        std::vector<u8> first(record_);
        if (!bytes(at, record_, first.data()) || !fix(first, "FILE")) return false;
        mft_ = FileMap();
        if (!add(mft_, at / ssize_, (record_ + ssize_ - 1) / ssize_, false)) return false;
        mft_.size = record_;
        FileMap all;
        if (!stream(0, 0x80, "", all)) return false;  // further pieces are found through the pieces before
        mft_ = all;
        return true;
    }
    u64 root() override { return 5; }

    bool list(u64 folder, std::vector<Item>& out) override {
        std::vector<Attribute> attributes;
        if (!gather(folder, attributes)) return false;
        const Attribute* root = nullptr;
        for (const Attribute& a : attributes)
            if (a.type == 0x90 && a.name == "$I30") root = &a;
        if (!root || root->data.size() < 0x20) return false;
        Index index;
        index.size = le32(&root->data[8]);
        index.unit = index.size >= cluster_ ? cluster_ : 512;       // what the places of its records count in
        if (index.size < 512 || index.size > 65536 || index.size % 512) return false;
        pieces(attributes, 0xA0, "$I30", index.records);              // none while the root holds all
        return walk(index, &root->data[0x10], root->data.size() - 0x10, 0, out);
    }

    bool length(u64 file, u64& bytes) override {
        std::vector<Attribute> all;
        if (!gather(file, all)) return false;
        for (const Attribute& a : all)
            if (a.type == 0x80 && a.name.empty() && (a.resident || !a.first)) { bytes = a.size; return true; }
        return false;
    }
    bool locate(u64 file, FileMap& out) override {
        out = FileMap();
        return stream(file, 0x80, "", out);
    }

private:
    struct Attribute {
        u32 type;
        std::string name;
        bool resident;
        u16 flags;
        u64 first = 0, size = 0, initialised = 0;     // of one kept outside the record
        std::vector<u8> data;                         // the value, or the list of runs
    };

    // A folder is a tree of names: its root in the record, the rest in records of their own.
    struct Index { u32 size = 0; u64 unit = 0; FileMap records; u32 seen = 0; };
    bool walk(Index& index, const u8* node, size_t room, int depth, std::vector<Item>& out) {
        if (room < 16 || depth > 8) return false;
        const u32 end = le32(node + 4);
        if (end > room) return false;
        for (size_t at = le32(node); at + 16 <= end;) {
            const u8* e = node + at;
            const u32 length = le16(e + 8), key = le16(e + 10), flags = le16(e + 12);
            if (length < 16 || at + length > end) return false;
            if (flags & 1) {                          // the names that come before this one
                std::vector<u8> below(index.size);
                if (length < 24 || ++index.seen > 100000 || !part(index.records, le64(e + length - 8) * index.unit, index.size, below.data()) || !fix(below, "INDX") ||
                    !walk(index, &below[0x18], below.size() - 0x18, depth + 1, out))
                    return false;
            }
            if (flags & 2) return true;               // the last, which has no name
            const u8* n = e + 16;
            // Each file is also listed under an old-style short name, which is passed over.
            if (key >= 0x42 && 16 + key <= length && n[0x41] != 2 && 0x42 + (size_t)n[0x40] * 2 <= key) {
                std::string name;
                for (u32 i = 0; i < n[0x40]; i++) {
                    u32 c = le16(n + 0x42 + i * 2);
                    if (c >= 0xD800 && c < 0xDC00 && i + 1 < n[0x40]) c = 0x10000 + ((c - 0xD800) << 10) + (le16(n + 0x42 + ++i * 2) - 0xDC00);
                    put_utf8(name, c);
                }
                const u64 file = le64(e) & 0xFFFFFFFFFFFFull;
                if (file >= 16) out.push_back({name, (le32(n + 0x38) & 0x10000000) != 0, file});       // before that: its own
            }
            at += length;
        }
        return true;
    }

    // Puts back the two bytes at the end of each 512 that a record keeps elsewhere.
    static bool fix(std::vector<u8>& r, const char* magic) {
        if (r.size() < 48 || std::memcmp(r.data(), magic, 4)) return false;
        const u32 at = le16(&r[4]), count = le16(&r[6]);
        if (!count || at + count * 2 > r.size() || (size_t)(count - 1) * 512 > r.size()) return false;
        for (u32 i = 1; i < count; i++) {
            u8* end = &r[(size_t)i * 512 - 2];
            if (le16(end) != le16(&r[at])) return false;
            end[0] = r[at + i * 2];
            end[1] = r[at + i * 2 + 1];
        }
        return true;
    }

    // Bytes of something mapped.
    bool part(const FileMap& m, u64 off, size_t len, u8* out) {
        u64 at = 0;
        for (const FileMap::Run& r : m.runs) {
            const u64 n = (u64)r.count * ssize_;
            if (off < at + n) {
                const size_t take = (size_t)std::min<u64>(len, at + n - off);
                if (r.sector == kNowhere || !bytes(((u64)r.sector - start_) * ssize_ + (off - at), take, out)) return false;
                off += take; out += take; len -= take;
                if (!len) return true;
            }
            at += n;
        }
        return !len;
    }

    bool record(u64 n, std::vector<u8>& out) {
        out.resize(record_);
        return part(mft_, n * record_, record_, out.data()) && fix(out, "FILE") && (le16(&out[0x16]) & 1);
    }

    // The attributes in one record.
    void attributes_of(const std::vector<u8>& r, std::vector<Attribute>& out) {
        for (size_t at = le16(&r[0x14]); at + 24 <= r.size();) {
            const u32 type = le32(&r[at]), length = le32(&r[at + 4]);
            if (type == 0xFFFFFFFF || length < 24 || length > r.size() - at) break;
            const u8* a = &r[at];
            Attribute x;
            x.type = type;
            x.resident = !a[8];
            x.flags = (u16)le16(a + 12);
            const u32 name_length = a[9], name_at = le16(a + 10);
            if (name_at + name_length * 2 <= length)
                for (u32 i = 0; i < name_length; i++) put_utf8(x.name, le16(a + name_at + i * 2));
            if (x.resident) {
                const u32 n = le32(a + 16), off = le16(a + 20);
                if (off <= length && n <= length - off) x.data.assign(a + off, a + off + n);
                x.size = x.data.size();
            } else if (length >= 64) {
                x.first = le64(a + 16);
                const u32 off = le16(a + 32);
                x.size = le64(a + 48);
                x.initialised = le64(a + 56);
                if (off < length) x.data.assign(a + off, a + length);
            }
            out.push_back(std::move(x));
            at += length;
        }
    }

    // Every attribute of a file, those it keeps in further records included.
    bool gather(u64 file, std::vector<Attribute>& out) {
        std::vector<u8> base;
        if (!record(file, base)) return false;
        attributes_of(base, out);
        std::vector<u8> list;
        for (const Attribute& a : out)
            if (a.type == 0x20) {
                if (a.resident) list = a.data;
                else {
                    FileMap m;
                    if (!runs(a, m)) return false;
                    m.size = a.size;
                    if (!load(m, list, 1u << 20)) return false;
                }
            }
        std::set<u64> seen{file};
        for (size_t at = 0; at + 0x1A <= list.size();) {
            const u32 length = le16(&list[at + 4]);
            const u64 ref = le64(&list[at + 0x10]) & 0xFFFFFFFFFFFFull;
            if (length < 0x1A) break;
            if (seen.insert(ref).second) {
                std::vector<u8> more;
                if (!record(ref, more)) return false;
                attributes_of(more, out);
            }
            // The table of files finds its own further records through what has been gathered so far.
            if (file == 0) {
                FileMap m;
                if (pieces(out, 0x80, "", m)) mft_ = m;
            }
            at += length;
        }
        return true;
    }

    // Adds the runs one piece of an attribute lists.
    bool runs(const Attribute& a, FileMap& out) {
        const std::vector<u8>& d = a.data;
        std::int64_t cluster = 0;
        const u64 per = cluster_ / ssize_;
        for (size_t at = 0; at < d.size() && d[at];) {
            const u32 length_bytes = d[at] & 15, offset_bytes = d[at] >> 4;
            at++;
            if (!length_bytes || length_bytes > 8 || offset_bytes > 8 || at + length_bytes + offset_bytes > d.size()) return false;
            u64 length = 0, offset = 0;
            for (u32 i = 0; i < length_bytes; i++) length |= (u64)d[at + i] << (8 * i);
            at += length_bytes;
            for (u32 i = 0; i < offset_bytes; i++) offset |= (u64)d[at + i] << (8 * i);
            if (offset_bytes && offset_bytes < 8 && d[at + offset_bytes - 1] & 0x80) offset |= ~0ull << (8 * offset_bytes);
            at += offset_bytes;
            cluster += (std::int64_t)offset;
            if (offset_bytes && cluster < 0) return false;
            if (length > (1ull << 40) || !add(out, (u64)cluster * per, length * per, !offset_bytes)) return false;
        }
        return true;
    }

    // One attribute as a whole, from its pieces.
    bool pieces(const std::vector<Attribute>& all, u32 type, const std::string& name, FileMap& out) {
        std::vector<const Attribute*> found;
        for (const Attribute& a : all)
            if (a.type == type && a.name == name) found.push_back(&a);
        if (found.empty()) return false;
        std::sort(found.begin(), found.end(), [](const Attribute* a, const Attribute* b) { return a->first < b->first; });
        const Attribute& head = *found[0];
        if (head.resident || head.flags & 0x4001) return false;      // too small to matter, packed or locked
        out = FileMap();
        for (const Attribute* a : found)
            if (a->resident || !runs(*a, out)) return false;
        out.size = head.size;
        // What has not been written yet reads as noughts, whatever the sectors hold.
        u64 written = (head.initialised + ssize_ - 1) / ssize_, total = 0;
        for (size_t i = 0; i < out.runs.size(); i++) {
            if (total + out.runs[i].count > written && out.runs[i].sector != kNowhere) {
                const u32 keep = written > total ? (u32)(written - total) : 0, rest = out.runs[i].count - keep;
                out.runs[i].count = keep;
                out.runs.insert(out.runs.begin() + (std::ptrdiff_t)i + 1, {kNowhere, rest});
                i++;
            }
            total += out.runs[i].count;
        }
        out.runs.erase(std::remove_if(out.runs.begin(), out.runs.end(), [](const FileMap::Run& r) { return !r.count; }), out.runs.end());
        return finish(out);
    }

    bool stream(u64 file, u32 type, const std::string& name, FileMap& out) {
        std::vector<Attribute> all;
        return gather(file, all) && pieces(all, type, name, out);
    }

    u64 cluster_ = 0;
    u32 record_ = 0;
    FileMap mft_;
};

}  // namespace

Disk::Disk(ReadSectors read, u32 sector_size) : read_(std::move(read)), sector_size_(sector_size) {}
Disk::~Disk() = default;

bool Disk::mount() {
    parts_.clear();
    maps_.clear();
    if (sector_size_ < 512 || sector_size_ > 4096 || sector_size_ & (sector_size_ - 1)) return false;
    std::vector<u8> first(sector_size_);
    if (!read_(0, 1, first.data())) return false;
    std::vector<u64> starts{0};                       // the whole device as one volume...
    if (le16(&first[510]) == 0xAA55)                  // ...or the volumes of its table
        for (int i = 0; i < 4; i++) {
            const u8* e = &first[446 + i * 16];
            if (e[4] == 0xEE) {                       // a GPT, described from sector 1
                std::vector<u8> head(sector_size_), table(sector_size_);
                if (!read_(1, 1, head.data()) || std::memcmp(head.data(), "EFI PART", 8)) continue;
                const u64 at = le64(&head[72]);
                const u32 count = std::min(le32(&head[80]), 128u), size = le32(&head[84]);
                if (size < 128 || size > sector_size_ || sector_size_ % size) continue;
                for (u32 k = 0; k < count; k++) {
                    if (k % (sector_size_ / size) == 0 && !read_((u32)(at + k / (sector_size_ / size)), 1, table.data())) break;
                    const u64 start = le64(&table[k % (sector_size_ / size) * size + 32]);
                    if (start) starts.push_back(start);
                }
            } else if (e[4] && le32(e + 8)) starts.push_back(le32(e + 8));
        }
    for (const u64 start : starts) {
        std::vector<u8> boot(sector_size_), super(std::max(sector_size_, 1024u));
        if (start >= kNowhere || !read_((u32)start, 1, boot.data())) continue;
        if (le16(&boot[510]) == 0xAA55) {
            auto ntfs = std::make_unique<Ntfs>(read_, sector_size_, start);
            if (ntfs->open(boot.data())) { parts_.push_back(std::move(ntfs)); continue; }
            auto fat = std::make_unique<Fat32>(read_, sector_size_, start);
            if (fat->open(boot.data())) { parts_.push_back(std::move(fat)); continue; }
        }
        const u32 skip = 1024 / sector_size_, count = sector_size_ >= 1024 ? 1 : 1024 / sector_size_;
        if (!read_((u32)start + skip, count, super.data())) continue;
        auto ext = std::make_unique<Ext>(read_, sector_size_, start);
        if (ext->open(super.data() + (sector_size_ > 1024 ? 1024 : 0))) parts_.push_back(std::move(ext));
    }
    return !parts_.empty();
}

bool Disk::map(const std::string& path, FileMap& out) {
    for (const auto& fs : parts_) {
        Filesystem::Item item;
        if (fs->find(path, item) && !item.folder) return fs->locate(item.id, out);
    }
    return false;
}

std::vector<Volume::Entry> Disk::entries(const std::string& dir) {
    std::vector<Entry> out;
    for (const auto& fs : parts_) {
        Filesystem::Item item;
        std::vector<Filesystem::Item> items;
        if (!fs->find(dir, item) || !item.folder || !fs->list(item.id, items)) continue;
        for (const auto& i : items)
            if (!i.name.empty() && i.name[0] != '.' && i.name[0] != '$') out.push_back({i.name, i.folder});
    }
    return out;
}

// A few files' places are kept: a split image goes back and forth between its parts.
const FileMap* Disk::cached(const std::string& path) {
    for (const auto& m : maps_)
        if (m.first == path) return &m.second;
    FileMap m;
    if (!map(path, m)) return nullptr;
    if (maps_.size() >= 8) maps_.erase(maps_.begin());
    maps_.push_back({path, std::move(m)});
    return &maps_.back().second;
}

bool Disk::size(const std::string& path, std::uint64_t& bytes) {
    for (const auto& fs : parts_) {
        Filesystem::Item item;
        if (fs->find(path, item) && !item.folder) return fs->length(item.id, bytes);
    }
    return false;
}

bool Disk::read(const std::string& path, std::uint64_t off, u32 len, Bytes& out) {
    out.clear();
    const FileMap* m = cached(path);
    if (!m || off > m->size || len > m->size - off) return false;
    out.assign(len, 0);
    u64 at = 0;
    u32 done = 0;
    std::vector<u8> sector(sector_size_);
    for (const FileMap::Run& r : m->runs) {
        const u64 n = (u64)r.count * sector_size_;
        while (done < len && off + done < at + n) {
            const u64 in = off + done - at;
            const u32 within = (u32)(in % sector_size_);
            if (r.sector == kNowhere) { done += (u32)std::min<u64>(len - done, n - in); continue; }
            if (!within && len - done >= sector_size_) {
                const u32 take = (u32)std::min<u64>({(u64)(len - done) / sector_size_, r.count - in / sector_size_, 64});
                if (!read_(r.sector + (u32)(in / sector_size_), take, out.data() + done)) return false;
                done += take * sector_size_;
                continue;
            }
            if (!read_(r.sector + (u32)(in / sector_size_), 1, sector.data())) return false;
            const u32 take = std::min(sector_size_ - within, len - done);
            std::memcpy(out.data() + done, sector.data() + within, take);
            done += take;
        }
        at += n;
        if (done == len) return true;
    }
    return done == len;
}

}  // namespace mnw
