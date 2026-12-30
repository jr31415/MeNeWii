#include "patch_disc.h"

#include <cstring>
#include <string>

namespace patch {

namespace {

constexpr u32 kFileRecord = 32;                       // bytes before a file record's runs
constexpr u32 kDeepest = 32;

struct Piece { u32 start, len, kind, a, b; };         // of one file, from its own start
struct Node {
    std::string name;
    bool folder = false, changed = false;
    u32 word = 0, size = 0;                           // of a file
    std::vector<int> inside;                          // of a folder, in the table's order
    std::vector<Piece> pieces;                        // of a changed file
};

char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
bool same(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (low(a[i]) != low(b[i])) return false;
    return true;
}

// The table: an entry of 12 bytes each (kind and name, place or parent, length or where the folder
// ends), the first being the root, then the names.
bool parse(const u8* t, u32 size, std::vector<Node>& nodes) {
    if (size < 12) return false;
    const u32 count = get32(t + 8);
    if (!count || count > 0x100000 || count * 12ull > size) return false;
    const u32 names = count * 12;
    nodes.assign(count, Node());
    nodes[0].folder = true;
    std::vector<std::pair<u32, u32>> open{{0, count}};           // folders being filled, and where each ends
    for (u32 i = 1; i < count; i++) {
        while (open.size() > 1 && i >= open.back().second) open.pop_back();
        const u8* e = t + 12 * i;
        const u32 name = names + (get32(e) & 0xFFFFFF);
        if (name >= size) return false;
        const void* end = std::memchr(t + name, 0, size - name);
        if (!end) return false;
        Node& n = nodes[i];
        n.name.assign((const char*)t + name, (const char*)end);
        n.folder = e[0] != 0;
        nodes[open.back().first].inside.push_back((int)i);
        if (n.folder) {
            const u32 last = get32(e + 8);
            if (last <= i || last > open.back().second || open.size() > kDeepest) return false;
            open.push_back({i, last});
        } else {
            n.word = get32(e + 4);
            n.size = get32(e + 8);
        }
    }
    return true;
}

int child(const std::vector<Node>& nodes, int folder, const std::string& name) {
    for (const int i : nodes[folder].inside)
        if (same(nodes[i].name, name)) return i;
    return -1;
}

int anywhere(const std::vector<Node>& nodes, int folder, const std::string& name) {
    for (const int i : nodes[folder].inside) {
        if (!nodes[i].folder) { if (same(nodes[i].name, name)) return i; continue; }
        const int found = anywhere(nodes, i, name);
        if (found >= 0) return found;
    }
    return -1;
}

// A path from the root ("/a/b"), or a bare name wherever it is. -1: there is none, and none was made.
int find(std::vector<Node>& nodes, const std::string& path, bool create) {
    if (path.empty()) return -1;
    if (path[0] != '/') return anywhere(nodes, 0, path);
    int at = 0;
    for (size_t i = 1; i <= path.size();) {
        size_t end = path.find('/', i);
        if (end == std::string::npos) end = path.size();
        const std::string part = path.substr(i, end - i);
        const bool last = end == path.size();
        i = end + 1;
        if (part.empty()) continue;
        int next = child(nodes, at, part);
        if (next < 0) {
            if (!create) return -1;
            Node n;
            n.name = part;
            n.folder = !last;
            n.changed = !n.folder;
            next = (int)nodes.size();
            nodes.push_back(std::move(n));
            nodes[at].inside.push_back(next);
        }
        if (!last && !nodes[next].folder) return -1;
        at = next;
    }
    return at && !nodes[at].folder ? at : -1;
}

// The part of the pieces from `from` to `to`, moved to begin at `at`.
void take(const std::vector<Piece>& pieces, u32 from, u32 to, std::vector<Piece>& into) {
    for (const Piece& p : pieces) {
        const u32 a = p.start > from ? p.start : from, b = p.start + p.len < to ? p.start + p.len : to;
        if (a >= b) continue;
        Piece q = p;
        q.start = a;
        q.len = b - a;
        if (p.kind != kZero) q.b += a - p.start;
        into.push_back(q);
    }
}

// Puts `len` bytes of the card's file (first run `run`, from `skip`, of `have` bytes) at `offset`.
void patch_file(Node& f, u32 flags, u32 offset, u32 len, u32 run, u32 skip, u32 have) {
    if (!f.changed) {
        f.changed = true;
        if (f.size) f.pieces = {{0, f.size, kDisc, f.word, 0}};
    }
    const u32 old = f.size, size = flags & kResize ? offset + len : old;
    std::vector<Piece> out;
    take(f.pieces, 0, offset < size ? offset : size, out);
    if (offset > old && offset <= size) out.push_back({old, offset - old, kZero, 0, 0});
    const u32 end = offset + len < size ? offset + len : size;
    if (offset < end) {
        const u32 there = skip < have ? have - skip : 0, real = end - offset < there ? end - offset : there;
        if (real) out.push_back({offset, real, kSd, run, skip});
        if (offset + real < end) out.push_back({offset + real, end - offset - real, kZero, 0, 0});
    }
    take(f.pieces, offset + len, size, out);          // what lay beyond, if the file keeps its length
    f.pieces.swap(out);
    f.size = size;
}

u32 round_up(u32 n, u32 to) { return (n + to - 1) / to * to; }

}  // namespace

bool build(const u8* table, u32 size, const u8* order, u32 order_size, Built& out) {
    out = Built();
    std::vector<Node> nodes;
    if (!parse(table, size, nodes)) return false;
    if (order_size < 16 || get32(order) != kOrderMagic || get32(order + 4) > order_size) return false;
    const u32 files = get32(order + 8), total = get32(order + 4);
    u32 at = 16;
    for (u32 r = 0; r < files; r++) {
        if (total - at < kFileRecord) return false;
        const u8* e = order + at;
        const u32 bytes = get32(e), flags = get32(e + 4), offset = get32(e + 8), len = get32(e + 12),
                  skip = get32(e + 16), have = get32(e + 20), runs = get32(e + 24), path_len = get32(e + 28);
        if (bytes > total - at || runs > 0x100000 || path_len > 0x1000 || kFileRecord + runs * 8ull + path_len > bytes) return false;
        const std::string path((const char*)e + kFileRecord + runs * 8, path_len);
        at += bytes;
        const int n = find(nodes, path, flags & kCreate);
        if (n < 0 || (std::uint64_t)offset + len > 0x7FFFFFFF) { out.missed++; continue; }
        const u32 first = (u32)out.runs.size();
        for (u32 i = 0; i < runs; i++) out.runs.push_back({get32(e + kFileRecord + i * 8), get32(e + kFileRecord + i * 8 + 4)});
        patch_file(nodes[n], flags, offset, len, first, skip, have);
        out.done++;
    }

    // The table again, folder by folder in the order it had, changed files moved to the virtual space.
    std::vector<u8> entries, names;
    u32 virtual_at = 0;
    bool ok = true;
    std::function<void(int, u32)> put = [&](int i, u32 parent) {
        Node& n = nodes[i];
        const u32 index = (u32)(entries.size() / 12);
        entries.resize(entries.size() + 12);
        u32 name = 0;
        if (i) {
            name = (u32)names.size();
            names.insert(names.end(), n.name.begin(), n.name.end());
            names.push_back(0);
        }
        if (n.folder) {
            for (const int c : n.inside) put(c, index);
            u8* e = entries.data() + index * 12;
            set32(e, 0x01000000 | name);
            set32(e + 4, parent);
            set32(e + 8, (u32)(entries.size() / 12));
            return;
        }
        if (n.changed) {
            if (virtual_at + (std::uint64_t)n.size > 0xF0000000u) { ok = false; return; }
            for (const Piece& p : n.pieces) out.segments.push_back({virtual_at + p.start, p.len, p.kind, p.a, p.b});
            n.word = kVirtualWord + virtual_at / 4;
            virtual_at = round_up(virtual_at + n.size + 1, 0x8000);
        }
        u8* e = entries.data() + index * 12;
        set32(e, name);
        set32(e + 4, n.word);
        set32(e + 8, n.size);
    };
    put(0, 0);
    if (!ok) return false;
    out.table = std::move(entries);
    out.table.insert(out.table.end(), names.begin(), names.end());
    out.table.resize(round_up((u32)out.table.size(), 32));
    out.table_at = virtual_at;
    out.segments.push_back({virtual_at, (u32)out.table.size(), kMem, 0, 0});
    return true;
}

// ---- Where a program asks for its disc.

namespace {

bool prologue(u32 w) { return w >> 16 == 0x9421; }              // stwu r1,-n(r1)
bool is_call(u32 w) { return w >> 26 == 18 && (w & 3) == 1; }   // bl
u32 goes_to(u32 w, u32 from) {
    const std::int32_t d = (std::int32_t)(w << 6) >> 6 & ~3;
    return from + (u32)d;
}
bool loads(u32 w, u32 value) { return w >> 26 == 14 && !(w >> 16 & 31) && (w & 0xFFFF) == value; }   // li rN,value

struct Code {
    const std::vector<u32>& w;
    std::vector<u32> starts;                          // of its functions, as places in w
    u32 base;                                         // the address of w[0]

    u32 address(u32 i) const { return base + i * 4; }
    bool calls(u32 function, u32 target) const {      // function: its number in starts
        for (u32 i = starts[function]; i < starts[function + 1]; i++)
            if (is_call(w[i]) && goes_to(w[i], address(i)) == target) return true;
        return false;
    }
    bool has_li(u32 function, u32 value) const {
        for (u32 i = starts[function]; i < starts[function + 1]; i++) {
            if (loads(w[i], value)) return true;
            if (w[i] == 0x4E800020) break;            // blr
        }
        return false;
    }
    // The library's functions lie together, in pairs by the kind of request: the plain one after the
    // one that calls back. Going back from IOS_IoctlAsync, the second of a kind is the calling-back one.
    u32 before(u32 function, u32 kind) const {
        int seen = 0;
        for (u32 back = 1; back <= 16 && back <= function; back++) {
            const u32 f = function - back;
            if (!has_li(f, kind) || starts[f + 1] - starts[f] >= 120) continue;
            if (++seen == 2) return address(starts[f]);
        }
        return 0;
    }
};

}  // namespace

bool find_sites(const Reader& read, u32 dol_word, std::vector<Site>& sites) {
    std::vector<u8> head(0x100);
    if (!read(dol_word, head.data(), 0x100)) return false;
    for (int s = 0; s < 7; s++) {                     // the code sections
        const u32 off = get32(&head[s * 4]), at = get32(&head[0x48 + s * 4]), len = get32(&head[0x90 + s * 4]);
        if (!len || off < 0x100 || off & 3 || len > 0x800000 || at < 0x80000000) continue;
        std::vector<u32> w(len / 4);
        {
            std::vector<u8> bytes(len);
            if (!read(dol_word + off / 4, bytes.data(), len)) return false;
            for (size_t i = 0; i < w.size(); i++) w[i] = get32(&bytes[i * 4]);
        }
        Code code{w, {}, at};
        for (u32 i = 0; i < w.size(); i++)
            if (prologue(w[i])) code.starts.push_back(i);
        const u32 n = (u32)w.size();
        for (u32 i = 0; i < n; i++) {
            // DVDLowRead: the request's number stored in its block (li rN,0x71 and a store of rN) and
            // then given to IOS_IoctlAsync (li r4,0x71 and the call).
            if (w[i] != 0x38800071) continue;
            u32 call = 0;
            for (u32 j = i + 1; j < n && j < i + 16; j++)
                if (is_call(w[j])) { call = j; break; }
            if (!call) continue;
            bool stored = false;
            for (u32 j = i > 64 ? i - 64 : 0; j < i && !stored; j++) {
                if ((w[j] & 0xFC1FFFFF) != 0x38000071) continue;
                const u32 r = w[j] >> 21 & 31;
                for (u32 k = j + 1; k < j + 6 && k < n; k++) {
                    const u32 y = w[k];
                    if ((y >> 26 == 38 && (y >> 21 & 31) == r) || (y >> 26 == 31 && (y >> 1 & 1023) == 215 && (y >> 21 & 31) == r)) stored = true;
                }
            }
            if (!stored) continue;
            const u32 io = goes_to(w[call], code.address(call));
            u32 f = 0;
            while (f < code.starts.size() && code.address(code.starts[f]) != io) f++;
            if (f + 5 >= code.starts.size()) continue;
            const u32 helper = code.address(code.starts[f + 2]);     // __ios_Ioctlv, then IOS_IoctlvAsync
            if (!code.calls(f + 3, helper) || !code.calls(f + 4, helper)) continue;
            const u32 open = code.before(f, 1), close = code.before(f, 2);
            if (!open || !close) continue;
            sites.push_back({dol_word + off / 4 + call, w[call], io, open, close, code.address(code.starts[f + 3]), 0});
        }
    }
    return true;
}

}  // namespace patch
