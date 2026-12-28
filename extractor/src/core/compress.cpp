#include "compress.h"

namespace mnw {
namespace {

const size_t kMaxOut = 48u << 20;   // sanity cap: the console has 88 MB in total

u32 le24(View d, size_t o) { return d.r8(o) | d.r8(o + 1) << 8 | (u32)d.r8(o + 2) << 16; }

struct BitReader {
    View d;
    size_t pos;
    u32 cur = 0;
    int left = 0;
    BitReader(View v, size_t p) : d(v), pos(p) {}
    u32 bit() {
        if (!left) { cur = d.r8(pos++); left = 8; }
        return cur >> --left & 1;
    }
    u32 bits(int n) { u32 v = 0; while (n--) v = v << 1 | bit(); return v; }
};

// Serialised Huffman tree: 1 = internal node (left subtree, then right), 0 = leaf + value.
struct Tree {
    std::vector<int> l, r;
    int root = 0, width;
    int base;
    explicit Tree(BitReader& b, int w) : width(w), base(1 << w) { root = read(b, 0); }
    int read(BitReader& b, int depth) {
        if (depth > 512) throw Error("ASH0: tree too deep");
        if (!b.bit()) return (int)b.bits(width);
        int id = (int)l.size();
        if (id >= base) throw Error("ASH0: tree too large");
        l.push_back(0); r.push_back(0);
        int a = read(b, depth + 1); l[id] = a;
        int c = read(b, depth + 1); r[id] = c;
        return base + id;
    }
    int next(BitReader& b) const {
        int n = root;
        while (n >= base) n = b.bit() ? r[n - base] : l[n - base];
        return n;
    }
};

}  // namespace

Bytes ash0(View d) {
    u32 size = d.r32(4) & 0xFFFFFF, off2 = d.r32(8);
    // Distance codes are 11 bits wide in the System Menu; a few later titles use 15.
    for (int dist_bits : {11, 15}) {
        try {
            BitReader a(d, 12), b(d, off2);
            Tree dist(b, dist_bits), sym(a, 9);
            Bytes out;
            out.reserve(size);
            while (out.size() < size) {
                int s = sym.next(a);
                if (s < 0x100) { out.push_back((u8)s); continue; }
                size_t back = (size_t)dist.next(b) + 1, len = s - 0x100 + 3;
                if (back > out.size() || out.size() + len > size) throw Error("ASH0: bad back-reference");
                for (; len; len--) out.push_back(out[out.size() - back]);
            }
            return out;
        } catch (const Error&) {
            if (dist_bits == 15) throw;
        }
    }
    throw Error("ASH0: unreachable");
}

Bytes yaz0(View d) {
    u32 size = d.r32(4);
    if (size > kMaxOut) throw Error("Yaz0: unreasonable size");
    Bytes out;
    out.reserve(size);
    size_t p = 16;
    while (out.size() < size) {
        u8 code = d.r8(p++);
        for (int i = 7; i >= 0 && out.size() < size; i--) {
            if (code >> i & 1) { out.push_back(d.r8(p++)); continue; }
            u32 v = d.r16(p); p += 2;
            size_t len = v >> 12, back = (v & 0xFFF) + 1;
            len = len ? len + 2 : (size_t)d.r8(p++) + 0x12;
            if (back > out.size()) throw Error("Yaz0: bad back-reference");
            for (; len && out.size() < size; len--) out.push_back(out[out.size() - back]);
        }
    }
    return out;
}

Bytes lz(View d, size_t* consumed) {
    u8 type = d.r8(0);
    if (type != 0x10 && type != 0x11) throw Error("LZ: bad type");
    u32 size = le24(d, 1);
    size_t p = 4;
    if (!size) { size = d.r8(4) | d.r8(5) << 8 | (u32)d.r8(6) << 16 | (u32)d.r8(7) << 24; p = 8; }
    if (size > kMaxOut) throw Error("LZ: unreasonable size");
    Bytes out;
    out.reserve(size);
    while (out.size() < size) {
        u8 code = d.r8(p++);
        for (int i = 7; i >= 0 && out.size() < size; i--) {
            if (!(code >> i & 1)) { out.push_back(d.r8(p++)); continue; }
            u32 b0 = d.r8(p++);
            size_t len;
            if (type == 0x10) len = (b0 >> 4) + 3;
            else if (b0 >> 4 == 0) { u32 b1 = d.r8(p++); len = ((b0 & 15) << 4 | b1 >> 4) + 0x11; b0 = b1; }
            else if (b0 >> 4 == 1) { u32 b1 = d.r8(p++), b2 = d.r8(p++); len = ((b0 & 15) << 12 | b1 << 4 | b2 >> 4) + 0x111; b0 = b2; }
            else len = (b0 >> 4) + 1;
            size_t back = ((b0 & 15) << 8 | d.r8(p++)) + 1;
            if (back > out.size()) throw Error("LZ: bad back-reference");
            for (; len && out.size() < size; len--) out.push_back(out[out.size() - back]);
        }
    }
    if (consumed) *consumed = p;
    return out;
}

Bytes huffman(View d) {
    u8 type = d.r8(0);
    int width = type & 15;
    if ((type & 0xF0) != 0x20 || (width != 4 && width != 8)) throw Error("Huffman: bad type");
    u32 size = le24(d, 1);
    size_t tree = 4;
    if (!size) { size = d.r8(4) | d.r8(5) << 8 | (u32)d.r8(6) << 16 | (u32)d.r8(7) << 24; tree = 8; }
    if (size > kMaxOut) throw Error("Huffman: unreasonable size");
    size_t start = tree + ((size_t)d.r8(tree) + 1) * 2, root = tree + 1;
    // The bitstream is made of 32-bit words. Words are little-endian in the format's DS
    // ancestry; accept big-endian too and keep whichever consumes the input exactly.
    Bytes best;
    size_t best_slack = (size_t)-1;
    for (int be = 0; be < 2; be++) {
        try {
            Bytes out;
            out.reserve(size);
            size_t p = start, node = root;
            int half = -1;
            while (out.size() < size) {
                u32 w = d.r32(p); p += 4;
                if (!be) w = w >> 24 | (w >> 8 & 0xFF00) | (w << 8 & 0xFF0000) | w << 24;
                for (int i = 31; i >= 0 && out.size() < size; i--) {
                    u32 bit = w >> i & 1;
                    u8 n = d.r8(node);
                    size_t child = (node & ~(size_t)1) + ((n & 63) + 1) * 2 + bit;
                    // node addresses are relative to an even tree start
                    if (n & (bit ? 0x40 : 0x80)) {
                        u8 v = d.r8(child);
                        if (width == 8) out.push_back(v);
                        else if (half < 0) half = v & 15;
                        else { out.push_back((u8)(half | v << 4)); half = -1; }
                        node = root;
                    } else node = child;
                }
            }
            size_t slack = d.n > p ? d.n - p : 0;
            if (slack < best_slack) { best_slack = slack; best.swap(out); }
        } catch (const Error&) {}
    }
    if (best_slack == (size_t)-1) throw Error("Huffman: corrupt stream");
    return best;
}

std::string decompress(View d, Bytes& out) {
    if (d.tag(0, "ASH0")) { out = ash0(d); return "ASH0"; }
    if (d.tag(0, "Yaz0")) { out = yaz0(d); return "Yaz0"; }
    if (d.tag(0, "LZ77")) { out = lz(d.from(4)); return "LZ77"; }
    // Headerless LZ: only trust it if the stream decodes and uses up the whole input.
    if (d.n > 16 && (d.p[0] == 0x10 || d.p[0] == 0x11)) {
        try {
            size_t used = 0;
            Bytes t = lz(d, &used);
            if (used <= d.n && d.n - used < 32 && t.size() > d.n / 2) { out.swap(t); return "LZ"; }
        } catch (const Error&) {}
    }
    return "";
}

}  // namespace mnw
