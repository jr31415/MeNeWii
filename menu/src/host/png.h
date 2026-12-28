// Reads the 8-bit PNG files that Dolphin writes. Desktop tests only.
#pragma once
#include <zlib.h>

#include <cstdlib>

#include "image.h"

namespace mnw {

inline bool read_png(const std::string& path, Image& im) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    Bytes b;
    std::fseek(f, 0, SEEK_END); b.resize(std::ftell(f)); std::rewind(f);
    bool ok = std::fread(b.data(), 1, b.size(), f) == b.size();
    std::fclose(f);
    if (!ok) return false;
    View v(b);
    Bytes z;
    int bpp = 0;
    for (size_t p = 8; p + 12 <= v.n; p += v.r32(p) + 12) {
        if (v.tag(p + 4, "IHDR")) { im.w = (int)v.r32(p + 8); im.h = (int)v.r32(p + 12); if (v.r8(p + 16) != 8 || v.r8(p + 20)) return false; bpp = v.r8(p + 17) == 6 ? 4 : v.r8(p + 17) == 2 ? 3 : 0; }
        else if (v.tag(p + 4, "IDAT")) z.insert(z.end(), v.p + p + 8, v.p + p + 8 + v.r32(p));
    }
    if (!bpp) return false;
    size_t row = (size_t)im.w * bpp;
    Bytes raw((row + 1) * im.h);
    uLongf n = raw.size();
    if (uncompress(raw.data(), &n, z.data(), z.size()) != Z_OK || n != raw.size()) return false;
    im.rgba.assign((size_t)im.w * im.h * 4, 255);
    Bytes prev(row, 0), cur(row);
    for (int y = 0; y < im.h; y++) {
        const u8* s = &raw[y * (row + 1)];
        for (size_t x = 0; x < row; x++) {
            int a = x >= (size_t)bpp ? cur[x - bpp] : 0, u = prev[x], c = x >= (size_t)bpp ? prev[x - bpp] : 0, q = 0;
            switch (s[0]) {
                case 1: q = a; break;
                case 2: q = u; break;
                case 3: q = (a + u) / 2; break;
                case 4: { int e = a + u - c, pa = std::abs(e - a), pb = std::abs(e - u), pc = std::abs(e - c); q = pa <= pb && pa <= pc ? a : pb <= pc ? u : c; }
            }
            cur[x] = (u8)(s[x + 1] + q);
        }
        for (int x = 0; x < im.w; x++) for (int k = 0; k < bpp; k++) im.rgba[(y * im.w + x) * 4 + k] = cur[x * bpp + k];
        prev = cur;
    }
    return true;
}
inline void write_png(const std::string& path, const Image& im) {
    Bytes b = png(im);
    if (FILE* f = std::fopen(path.c_str(), "wb")) { std::fwrite(b.data(), 1, b.size(), f); std::fclose(f); }
}

}  // namespace mnw
