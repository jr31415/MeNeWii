#include "picture.h"

#include <zlib.h>

#include <algorithm>
#include <cstdlib>

namespace mnw {

namespace {
constexpr int kMaxSide = 2048;                        // far beyond any page's picture

Image blank(int w, int h) {
    if (w <= 0 || h <= 0 || w > kMaxSide || h > kMaxSide) throw Error("implausible picture size");
    Image im;
    im.w = w; im.h = h;
    im.rgba.assign((size_t)w * h * 4, 0);
    return im;
}

Image gif(View d) {
    auto le16 = [&](size_t o) { return (int)(d.r8(o) | d.r8(o + 1) << 8); };
    const int sw = le16(6), sh = le16(8), flags = d.r8(10);
    size_t at = 13;
    View global;
    if (flags & 0x80) { global = d.sub(at, 3u << ((flags & 7) + 1)); at += global.n; }
    Image im = blank(sw, sh);
    int clear_index = -1;
    for (;;) {
        const u8 kind = d.r8(at++);
        if (kind == 0x21) {                           // an extension: only the transparent colour matters
            const u8 label = d.r8(at++);
            if (label == 0xF9 && d.r8(at) >= 4 && d.r8(at + 1) & 1) clear_index = d.r8(at + 4);
            while (u8 n = d.r8(at++)) at += n;
            continue;
        }
        if (kind != 0x2C) throw Error("GIF without a picture");
        const int left = le16(at), top = le16(at + 2), w = le16(at + 4), h = le16(at + 6), f = d.r8(at + 8);
        at += 9;
        View pal = global;
        if (f & 0x80) { pal = d.sub(at, 3u << ((f & 7) + 1)); at += pal.n; }
        if (w <= 0 || h <= 0 || w > kMaxSide || h > kMaxSide) throw Error("implausible picture size");
        const int bits = d.r8(at++);
        if (bits < 2 || bits > 8) throw Error("bad GIF code size");
        Bytes data;
        while (u8 n = d.r8(at++)) { View b = d.sub(at, n); data.insert(data.end(), b.p, b.p + n); at += n; }

        // LZW: every code stands for an earlier one followed by one more colour.
        struct Code { u16 prev; u8 last, first; u16 len; };
        std::vector<Code> table(4096);
        const int clear = 1 << bits, end = clear + 1;
        for (int i = 0; i < clear; i++) table[i] = {0, (u8)i, (u8)i, 1};
        Bytes out;
        out.reserve((size_t)w * h);
        int size = bits + 1, next = end + 1, old = -1;
        u32 hold = 0;
        int have = 0;
        size_t in = 0;
        Bytes chain;
        while (out.size() < (size_t)w * h) {
            while (have < size) { if (in >= data.size()) goto done; hold |= (u32)data[in++] << have; have += 8; }
            const int code = (int)(hold & ((1u << size) - 1));
            hold >>= size; have -= size;
            if (code == clear) { size = bits + 1; next = end + 1; old = -1; continue; }
            if (code == end) break;
            if (code > next || (code == next && old < 0)) throw Error("broken GIF");
            if (old >= 0 && next < 4096) {
                table[next] = {(u16)old, table[code == next ? old : code].first, table[old].first, (u16)(table[old].len + 1)};
                if (++next == 1 << size && size < 12) size++;
            }
            chain.clear();
            for (int c = code, n = table[code].len; n > 0; n--, c = table[c].prev) chain.push_back(table[c].last);
            out.insert(out.end(), chain.rbegin(), chain.rend());
            old = code;
        }
    done:
        // Interlaced pictures store every eighth line first, then fill in between.
        std::vector<int> lines;
        if (f & 0x40) for (int pass = 0; pass < 4; pass++) for (int y = pass == 0 ? 0 : pass == 1 ? 4 : pass == 2 ? 2 : 1; y < h; y += pass < 2 ? 8 : pass == 2 ? 4 : 2) lines.push_back(y);
        else for (int y = 0; y < h; y++) lines.push_back(y);
        for (size_t i = 0; i < out.size() && i < (size_t)w * h; i++) {
            const int x = left + (int)(i % w), y = top + lines[i / w], c = out[i];
            if (x >= sw || y >= sh || c == clear_index || (size_t)c * 3 + 3 > pal.n) continue;
            u8* p = &im.rgba[((size_t)y * sw + x) * 4];
            p[0] = pal.p[c * 3]; p[1] = pal.p[c * 3 + 1]; p[2] = pal.p[c * 3 + 2]; p[3] = 255;
        }
        return im;
    }
}

Image png_picture(View d) {
    int w = 0, h = 0, depth = 0, type = 0;
    Bytes z, pal, alpha;
    for (size_t p = 8; p + 12 <= d.n; p += (size_t)d.r32(p) + 12) {
        const u32 n = d.r32(p);
        const View b = d.sub(p + 8, n);
        if (d.tag(p + 4, "IHDR")) {
            w = (int)b.r32(0); h = (int)b.r32(4); depth = b.r8(8); type = b.r8(9);
            if (b.r8(12)) throw Error("interlaced PNG");
        } else if (d.tag(p + 4, "PLTE")) pal.assign(b.p, b.p + b.n);
        else if (d.tag(p + 4, "tRNS")) alpha.assign(b.p, b.p + b.n);
        else if (d.tag(p + 4, "IDAT")) z.insert(z.end(), b.p, b.p + b.n);
        else if (d.tag(p + 4, "IEND")) break;
    }
    const int channels = type == 0 || type == 3 ? 1 : type == 2 ? 3 : type == 4 ? 2 : type == 6 ? 4 : 0;
    if (!channels || (depth != 8 && !(type == 3 && (depth == 1 || depth == 2 || depth == 4)))) throw Error("unsupported PNG");
    Image im = blank(w, h);
    const size_t row = ((size_t)w * channels * depth + 7) / 8, step = (size_t)std::max(1, channels * depth / 8);
    Bytes raw((row + 1) * h);
    uLongf n = raw.size();
    if (uncompress(raw.data(), &n, z.data(), z.size()) != Z_OK || n != raw.size()) throw Error("broken PNG");
    Bytes prev(row, 0), cur(row);
    for (int y = 0; y < h; y++) {
        const u8* s = &raw[y * (row + 1)];
        for (size_t x = 0; x < row; x++) {
            const int a = x >= step ? cur[x - step] : 0, u = prev[x], c = x >= step ? prev[x - step] : 0;
            int q = 0;
            switch (s[0]) {
                case 1: q = a; break;
                case 2: q = u; break;
                case 3: q = (a + u) / 2; break;
                case 4: { const int e = a + u - c, pa = std::abs(e - a), pb = std::abs(e - u), pc = std::abs(e - c); q = pa <= pb && pa <= pc ? a : pb <= pc ? u : c; }
            }
            cur[x] = (u8)(s[x + 1] + q);
        }
        for (int x = 0; x < w; x++) {
            u8* p = &im.rgba[((size_t)y * w + x) * 4];
            if (type == 3) {
                const int i = depth == 8 ? cur[x] : cur[x * depth / 8] >> (8 - depth - x * depth % 8) & ((1 << depth) - 1);
                if ((size_t)i * 3 + 3 > pal.size()) continue;
                p[0] = pal[i * 3]; p[1] = pal[i * 3 + 1]; p[2] = pal[i * 3 + 2]; p[3] = (size_t)i < alpha.size() ? alpha[i] : 255;
            } else {
                const u8* v = &cur[(size_t)x * channels];
                p[0] = v[0]; p[1] = v[channels < 3 ? 0 : 1]; p[2] = v[channels < 3 ? 0 : 2];
                p[3] = type == 4 ? v[1] : type == 6 ? v[3] : 255;
            }
        }
        prev = cur;
    }
    return im;
}
}  // namespace

Image decode_picture(View d) {
    if (d.tag(0, "GIF8")) return gif(d);
    if (d.tag(0, "\x89PNG")) return png_picture(d);
    throw Error("unknown kind of picture");
}

}  // namespace mnw
