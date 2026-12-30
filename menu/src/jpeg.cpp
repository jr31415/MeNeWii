#include "jpeg.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "odh.h"

namespace mnw {

namespace {
const u8 kNatural[64] = {0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
                         35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

// One Huffman table: for each length, the first code and how many there are; the values in code order.
struct Huffman {
    u16 count[17] = {};
    u8 values[256] = {};
    bool set = false;
};

struct Component {
    int id = 0, h = 1, v = 1, quant = 0;
    int dc = 0, ac = 0, last = 0;                     // the scan's tables, and the last block's mean
    int nx = 8, ny = 8;                               // samples a block is decoded to, across and down
    int sx = 1, sy = 1;                               // pixels of the result each sample covers
    int wide = 0;                                     // samples in a row of the plane
    std::vector<u8> plane;
};

struct Stream {
    View data;
    size_t at = 0;
    u32 bits = 0;
    int have = 0, past = 0;                           // bits held; bytes made up after the data ran out
    void fill() {
        while (have <= 24) {
            u32 b = 0;
            if (at < data.n && data.p[at] != 0xFF) b = data.p[at++];
            else if (at + 1 < data.n && data.p[at] == 0xFF && !data.p[at + 1]) b = 0xFF, at += 2;
            else if (++past > 64) throw Error("JPEG: cut short");
            bits |= b << (24 - have);
            have += 8;
        }
    }
    u32 take(int n) {
        if (!n) return 0;
        if (have < n) fill();
        const u32 v = bits >> (32 - n);
        bits <<= n;
        have -= n;
        return v;
    }
    int code(const Huffman& t) {
        u32 code = 0, first = 0;
        int before = 0;
        for (int length = 1; length <= 16; length++) {
            code = code << 1 | take(1);
            if (code - first < t.count[length]) return t.values[before + (int)(code - first)];
            before += t.count[length];
            first = (first + t.count[length]) << 1;
        }
        throw Error("JPEG: no such code");
    }
    // A number of a given size, with its sign as JPEG writes it.
    int value(int size) {
        if (size > 16) throw Error("JPEG: number too long");
        const int v = (int)take(size);
        return size && v < 1 << (size - 1) ? v - (1 << size) + 1 : v;
    }
    // To the other side of a restart marker.
    void restart() {
        bits = 0;
        have = past = 0;
        while (at + 1 < data.n && !(data.p[at] == 0xFF && data.p[at + 1] >= 0xD0 && data.p[at + 1] <= 0xD7)) at++;
        at = std::min(at + 2, data.n);
    }
};

// The inverse transform into nx x ny samples: of a block's 8 x 8 frequencies only the lowest nx x ny
// are used, which gives the picture at a half, a quarter or an eighth of its size directly.
struct Cosines {
    float t[4][8][8];                                 // [log2 of the size][sample][frequency]
    Cosines() {
        for (int s = 0; s < 4; s++)
            for (int x = 0; x < 1 << s; x++)
                for (int u = 0; u < 1 << s; u++)
                    t[s][x][u] = (float)((u ? 0.5 : 0.35355339059327373) * std::cos((2 * x + 1) * u * 3.14159265358979323846 / (2 << s)));
    }
};

int log2_of(int n) { return n == 8 ? 3 : n == 4 ? 2 : n == 2 ? 1 : 0; }

void inverse(const float block[64], int nx, int ny, u8* at, int stride) {
    static const Cosines cosines;
    const auto& across = cosines.t[log2_of(nx)];
    const auto& down = cosines.t[log2_of(ny)];
    float mid[8][8];
    for (int y = 0; y < ny; y++)
        for (int u = 0; u < nx; u++) {
            float sum = 0;
            for (int v = 0; v < ny; v++) sum += down[y][v] * block[v * 8 + u];
            mid[y][u] = sum;
        }
    for (int y = 0; y < ny; y++)
        for (int x = 0; x < nx; x++) {
            float sum = 128.5f;
            for (int u = 0; u < nx; u++) sum += across[x][u] * mid[y][u];
            at[y * stride + x] = (u8)std::max(0, std::min(255, (int)std::floor(sum)));
        }
}

// The camera's note of which way up it was held: tag 0x112 of the first directory of the EXIF block.
int exif_orientation(View s) {
    if (s.n < 14 || std::memcmp(s.p, "Exif\0\0", 6)) return 0;
    const View t = s.sub(6, s.n - 6);
    const bool little = t.p[0] == 'I';
    if (t.p[0] != t.p[1] || (!little && t.p[0] != 'M')) return 0;
    auto r16 = [&](size_t o) { return (u32)(little ? t.r8(o) | t.r8(o + 1) << 8 : t.r8(o) << 8 | t.r8(o + 1)); };
    auto r32 = [&](size_t o) { return little ? r16(o) | r16(o + 2) << 16 : r16(o) << 16 | r16(o + 2); };
    const size_t dir = r32(4);
    if (dir >= t.n) return 0;
    for (u32 i = 0, n = r16(dir); i < n; i++)
        if (r16(dir + 2 + 12 * i) == 0x112) return (int)r16(dir + 2 + 12 * i + 8);
    return 0;
}

// Reads the file's segments. Without `out`, only as far as the size and the camera's note.
bool read(View data, JpegHead& head, int scale, Rgb* out) {
    try {
        if (data.r8(0) != 0xFF || data.r8(1) != 0xD8) return false;
        u16 quant[4][64] = {};
        Huffman dc[4], ac[4];
        Component comp[3];
        int count = 0, hmax = 1, vmax = 1, restart = 0, done = 0, across = 0, down = 0;
        size_t at = 2;
        while (at + 2 <= data.n) {
            if (data.p[at] != 0xFF) { at++; continue; }               // stray bytes between segments
            const u8 marker = data.p[at + 1];
            if (marker == 0xFF) { at++; continue; }
            at += 2;
            if (marker == 0xD9) break;                                // the end
            if (marker == 0 || marker == 1 || (marker >= 0xD0 && marker <= 0xD8)) continue;
            const u32 length = data.r16(at);
            if (length < 2 || at + length > data.n) return false;
            const View s = data.sub(at + 2, length - 2);
            at += length;
            if (marker == 0xC0 || marker == 0xC1) {                   // a frame of the ordinary kind
                head.height = s.r16(1);
                head.width = s.r16(3);
                count = s.r8(5);
                if (s.r8(0) != 8 || !head.width || !head.height || (count != 1 && count != 3)) return false;
                for (int i = 0; i < count; i++) {
                    Component& c = comp[i];
                    c.id = s.r8(6 + 3 * i);
                    c.h = count == 1 ? 1 : s.r8(7 + 3 * i) >> 4;
                    c.v = count == 1 ? 1 : s.r8(7 + 3 * i) & 15;
                    c.quant = s.r8(8 + 3 * i) & 3;
                    if (c.h < 1 || c.h > 4 || c.v < 1 || c.v > 4) return false;
                    hmax = std::max(hmax, c.h);
                    vmax = std::max(vmax, c.v);
                }
                if (!out) return true;
                if (head.width > 6400 || head.height > 4800) return false;
                across = (head.width + 8 * hmax - 1) / (8 * hmax);
                down = (head.height + 8 * vmax - 1) / (8 * vmax);
                const int n = 8 / scale;
                for (int i = 0; i < count; i++) {
                    Component& c = comp[i];
                    if (hmax % c.h || vmax % c.v) return false;
                    // A colour stored smaller than the brightness is decoded larger, where it can be.
                    c.nx = n * (hmax / c.h), c.ny = n * (vmax / c.v);
                    c.sx = 1, c.sy = 1;
                    while (c.nx > 8) c.nx /= 2, c.sx *= 2;
                    while (c.ny > 8) c.ny /= 2, c.sy *= 2;
                    if ((c.nx & (c.nx - 1)) || (c.ny & (c.ny - 1))) return false;
                    c.wide = across * c.h * c.nx;
                    c.plane.assign((size_t)c.wide * down * c.v * c.ny, 128);
                }
            } else if (marker >= 0xC2 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
                return false;                                         // progressive and the rest
            } else if (marker == 0xC4) {
                for (size_t o = 0; o < s.n;) {
                    const u8 which = s.r8(o++);
                    Huffman& t = (which >> 4 ? ac : dc)[which & 3];
                    int total = 0;
                    for (int i = 1; i <= 16; i++) total += t.count[i] = s.r8(o++);
                    if (total > 256) return false;
                    for (int i = 0; i < total; i++) t.values[i] = s.r8(o++);
                    t.set = true;
                }
            } else if (marker == 0xDB) {
                for (size_t o = 0; o < s.n;) {
                    const u8 which = s.r8(o++);
                    for (int i = 0; i < 64; i++)
                        if (which >> 4) quant[which & 3][i] = s.r16(o), o += 2;
                        else quant[which & 3][i] = s.r8(o++);
                }
            } else if (marker == 0xDD) {
                restart = s.r16(0);
            } else if (marker == 0xE1) {
                const int way = exif_orientation(s);
                if (way) head.orientation = way;
            } else if (marker == 0xDA) {
                if (!across) return false;
                const int in = s.r8(0);
                if (in < 1 || in > count) return false;
                Component* scan[3];
                for (int i = 0; i < in; i++) {
                    scan[i] = nullptr;
                    for (int k = 0; k < count; k++) if (comp[k].id == s.r8(1 + 2 * i)) scan[i] = &comp[k];
                    if (!scan[i]) return false;
                    scan[i]->dc = s.r8(2 + 2 * i) >> 4 & 3;
                    scan[i]->ac = s.r8(2 + 2 * i) & 3;
                    scan[i]->last = 0;
                    if (!dc[scan[i]->dc].set || !ac[scan[i]->ac].set) return false;
                }
                // A scan of one component goes over its own blocks; of several, over groups of them.
                const bool alone = in == 1;
                const Component& first = *scan[0];
                const int cols = alone ? ((head.width * first.h + hmax - 1) / hmax + 7) / 8 : across;
                const int rows = alone ? ((head.height * first.v + vmax - 1) / vmax + 7) / 8 : down;
                Stream bits{data, at};
                int left = restart;
                for (int r = 0; r < rows; r++)
                    for (int col = 0; col < cols; col++) {
                        if (restart && !left--) {
                            bits.restart();
                            for (int i = 0; i < in; i++) scan[i]->last = 0;
                            left = restart - 1;
                        }
                        for (int i = 0; i < in; i++) {
                            Component& c = *scan[i];
                            for (int v = 0; v < (alone ? 1 : c.v); v++)
                                for (int h = 0; h < (alone ? 1 : c.h); h++) {
                                    float block[64] = {};
                                    c.last += bits.value(bits.code(dc[c.dc]));
                                    block[0] = (float)(c.last * quant[c.quant][0]);
                                    for (int k = 1; k < 64; k++) {
                                        const int both = bits.code(ac[c.ac]), zeros = both >> 4, size = both & 15;
                                        if (!size && zeros != 15) break;
                                        k += zeros;
                                        if (k > 63) return false;
                                        block[kNatural[k]] = (float)(bits.value(size) * quant[c.quant][k]);
                                    }
                                    const int bx = alone ? col : col * c.h + h, by = alone ? r : r * c.v + v;
                                    inverse(block, c.nx, c.ny, &c.plane[(size_t)by * c.ny * c.wide + (size_t)bx * c.nx], c.wide);
                                }
                        }
                    }
                done += in;
                at = bits.at;
            }
        }
        if (!out || done < count || !count) return false;

        out->width = (head.width + scale - 1) / scale;
        out->height = (head.height + scale - 1) / scale;
        out->pixels.resize((size_t)out->width * out->height * 3);
        u8* p = out->pixels.data();
        for (int j = 0; j < out->height; j++)
            for (int i = 0; i < out->width; i++, p += 3) {
                auto sample = [&](const Component& c) { return (int)c.plane[(size_t)(j / c.sy) * c.wide + i / c.sx]; };
                const int y = sample(comp[0]), u = count == 3 ? sample(comp[1]) - 128 : 0, v = count == 3 ? sample(comp[2]) - 128 : 0;
                p[0] = (u8)std::max(0, std::min(255, y + ((91881 * v + 32768) >> 16)));
                p[1] = (u8)std::max(0, std::min(255, y + ((-22554 * u + 32768 - 46802 * v) >> 16)));
                p[2] = (u8)std::max(0, std::min(255, y + ((116130 * u + 32768) >> 16)));
            }
        return true;
    } catch (const Error&) { return false; }
}

// The size the menu draws the photo at to take it down as a picture: within 512 x 456, and then up to
// whole blocks of 8.
void fitted(int& w, int& h) {
    if (w > 512) {
        h = h * 512 / w, w = 512;
        if (h > 456) w = w * 456 / h, h = 456;
    } else if (h > 456) {
        w = w * 456 / h, h = 456;
        if (w > 512) h = h * 512 / w, w = 512;
    }
    w = (w + 7) & ~7;
    h = (h + 7) & ~7;
}

// Draws one picture to fill another, a quarter turn to the right (1) or to the left (-1) if asked,
// smoothing between pixels as the graphics processor does.
void draw(const Rgb& from, int turn, Rgb& to) {
    for (int j = 0; j < to.height; j++)
        for (int i = 0; i < to.width; i++) {
            const float u = (i + 0.5f) / to.width, v = (j + 0.5f) / to.height;
            const float s = turn > 0 ? v : turn < 0 ? 1 - v : u, t = turn > 0 ? 1 - u : turn < 0 ? u : v;
            const float x = std::max(0.0f, std::min(s * from.width - 0.5f, (float)from.width - 1));
            const float y = std::max(0.0f, std::min(t * from.height - 0.5f, (float)from.height - 1));
            const int x0 = (int)x, y0 = (int)y, x1 = std::min(x0 + 1, from.width - 1), y1 = std::min(y0 + 1, from.height - 1);
            const float fx = x - x0, fy = y - y0;
            for (int c = 0; c < 3; c++) {
                const float a = from.pixels[(size_t)(y0 * from.width + x0) * 3 + c], b = from.pixels[(size_t)(y0 * from.width + x1) * 3 + c];
                const float d = from.pixels[(size_t)(y1 * from.width + x0) * 3 + c], e = from.pixels[(size_t)(y1 * from.width + x1) * 3 + c];
                const float top = a + (b - a) * fx, under = d + (e - d) * fx;
                to.pixels[(size_t)(j * to.width + i) * 3 + c] = (u8)(top + (under - top) * fy + 0.5f);
            }
        }
}
}  // namespace

bool jpeg_head(View data, JpegHead& out) {
    out = JpegHead();
    return read(data, out, 1, nullptr);
}

bool decode_jpeg(View data, int scale, Rgb& out) {
    JpegHead head;
    return (scale == 1 || scale == 2 || scale == 4 || scale == 8) && read(data, head, scale, &out);
}

bool jpeg_to_odh(View data, size_t limit, Bytes& out) {
    JpegHead head;
    if (!jpeg_head(data, head) || head.width > 6400 || head.height > 4800) return false;
    // Read at a half, a quarter or an eighth where the whole would be far more than is kept.
    const int wide = head.width > 3200 ? 8 : head.width > 1600 ? 4 : head.width > 800 ? 2 : 1;
    const int high = head.height > 2400 ? 8 : head.height > 1200 ? 4 : head.height > 600 ? 2 : 1;
    Rgb whole;
    if (!read(data, head, std::max(wide, high), &whole)) return false;
    const int turn = head.orientation == 6 ? 1 : head.orientation == 8 ? -1 : 0;
    Rgb small;
    small.width = turn ? head.height : head.width;
    small.height = turn ? head.width : head.height;
    fitted(small.width, small.height);
    if (small.width <= 0 || small.height <= 0) return false;
    small.pixels.resize((size_t)small.width * small.height * 3);
    draw(whole, turn, small);
    // The menu takes the picture down from a 16-bit copy of the screen, so that is all it holds of it.
    for (size_t i = 0; i < small.pixels.size(); i++) {
        const int drop = i % 3 == 1 ? 2 : 3, level = small.pixels[i] >> drop;
        small.pixels[i] = (u8)(level << drop | level >> (8 - 2 * drop));
    }
    return encode_odh(small.pixels.data(), small.width, small.height, limit, out);
}

}  // namespace mnw
