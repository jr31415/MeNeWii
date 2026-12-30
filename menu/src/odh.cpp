#include "odh.h"

#include <algorithm>

namespace mnw {

namespace {
// The header: "AJPG", then width (11 bits, from the bottom), height (11), 1, whether two blocks of
// brightness go side by side, whether two go one above the other, and the quality (top byte); the
// picture's bits start at byte 16.
constexpr size_t kStart = 16;

// JPEG's own tables (Annex K), which the menu uses too.
const u8 kQuant[2][64] = {
    {16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62,
     18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92, 49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99},
    {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
     99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99}};
const u8 kNatural[64] = {0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
                         35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
// The fast inverse transform's scale of each coefficient, in 14 bits (libjpeg's jidctfst).
const u16 kScale[64] = {16384, 22725, 21407, 19266, 16384, 12873, 8867, 4520,
                        22725, 31521, 29692, 26722, 22725, 17855, 12299, 6270,
                        21407, 29692, 27969, 25172, 21407, 16819, 11585, 5906,
                        19266, 26722, 25172, 22654, 19266, 15137, 10426, 5315,
                        16384, 22725, 21407, 19266, 16384, 12873, 8867, 4520,
                        12873, 17855, 16819, 15137, 12873, 10114, 6967, 3552,
                        8867, 12299, 11585, 10426, 8867, 6967, 4799, 2446,
                        4520, 6270, 5906, 5315, 4520, 3552, 2446, 1247};
// How many codes there are of each length from 1: the brightness' sizes and the colour's. The codes
// stand for 0, 1, 2 and so on in order.
const u8 kCodes[2][11] = {{0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0}, {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1}};
constexpr int kEnd = 7;                               // in place of the length of a run: nothing but zeros is left

struct Bits {
    View data;
    size_t at = kStart;
    int used = 0;                                     // bits of the byte at `at` already taken
    u32 peek() const {                                // the last codes lie within four bytes of the end
        if (at >= data.n) throw Error("ODH: cut short");
        u32 v = 0;
        for (size_t i = 0; i < 4; i++) v = v << 8 | (at + i < data.n ? data.p[at + i] : 0);
        return v << used;
    }
    void take(int n) { used += n; at += used >> 3; used &= 7; }
    // One code: what it stands for.
    int code(int table) {
        const u32 w = peek();
        u32 first = 0;
        int before = 0;
        for (int length = 1; length <= 11; length++) {
            const u32 c = w >> (32 - length), count = kCodes[table][length - 1];
            if (c - first < count) { take(length); return before + (int)(c - first); }
            before += count;
            first = (first + count) << 1;
        }
        throw Error("ODH: no such code");
    }
    u32 number(int length) {
        if (!length) return 0;
        const u32 v = peek() >> (32 - length);
        take(length);
        return v;
    }
    // A number of a given size, with its sign as JPEG writes it.
    int value(int size) {
        const int v = (int)number(size);
        return size && v < 1 << (size - 1) ? v - (1 << size) + 1 : v;
    }
};

// One block of 64 coefficients, in the order they are written.
void read_block(Bits& in, int table, int& last, int out[64]) {
    std::fill(out, out + 64, 0);
    last += in.value(in.code(table));
    out[0] = last;
    for (int i = 1; i < 64; i++) {
        const int size = in.code(0);                  // the run's length is written with the brightness' codes
        if (size == kEnd) break;
        if (size > kEnd) throw Error("ODH: run too long");
        const u32 run = in.number(size);
        if (size && !(run >> (size - 1))) throw Error("ODH: bad run");
        i += (int)run;
        if (i >= 64) throw Error("ODH: run past the block");
        out[i] = in.value(in.code(table));
    }
}

// libjpeg's fast inverse cosine transform (AAN), over one row or column.
void transform(const int in[8], int out[8]) {
    const int a = in[0] + in[4], b = in[0] - in[4], c = in[2] + in[6], d = ((in[2] - in[6]) * 362 >> 8) - c;
    const int e0 = a + c, e3 = a - c, e1 = b + d, e2 = b - d;
    const int z13 = in[5] + in[3], z10 = in[5] - in[3], z11 = in[1] + in[7], z12 = in[1] - in[7];
    const int o7 = z11 + z13, z5 = (z10 + z12) * 473 >> 8;
    const int o6 = (z5 + (z10 * -669 >> 8)) - o7, o5 = ((z11 - z13) * 362 >> 8) - o6, o4 = ((z12 * 277 >> 8) - z5) + o5;
    out[0] = e0 + o7; out[7] = e0 - o7;
    out[1] = e1 + o6; out[6] = e1 - o6;
    out[2] = e2 + o5; out[5] = e2 - o5;
    out[4] = e3 + o4; out[3] = e3 - o4;
}

u8 clamp(int v) { return (u8)std::max(0, std::min(255, v)); }

void write_block(const int coefficients[64], const int quant[64], u8* at, size_t stride) {
    int block[64], mid[64], line[8], result[8];
    for (int i = 0; i < 64; i++) block[kNatural[i]] = coefficients[i];
    for (int x = 0; x < 8; x++) {
        for (int y = 0; y < 8; y++) line[y] = block[y * 8 + x] * quant[y * 8 + x];
        transform(line, result);
        for (int y = 0; y < 8; y++) mid[y * 8 + x] = result[y];
    }
    for (int y = 0; y < 8; y++) {
        transform(mid + y * 8, result);
        for (int x = 0; x < 8; x++) {
            const int i = (result[x] >> 5) & 0x3FF;   // as libjpeg's table of limits reads it
            at[y * stride + x] = clamp((i < 512 ? i : i - 1024) + 128);
        }
    }
}
}  // namespace

bool decode_odh(View data, OdhImage& out, int most) {
    try {
        if (!data.tag(0, "AJPG")) return false;
        const u32 head = data.r32(4);
        const int width = (int)(head & 0x7FF), height = (int)(head >> 11 & 0x7FF), quality = (int)(head >> 24);
        const int across = (int)(head >> 22 & 1) + 1, down = (int)(head >> 23 & 1) + 1;
        if (!width || !height || width > most || height > most || quality > 100) return false;

        // The quality scales the tables as JPEG's does.
        const int q = std::max(quality, 1), scale = q < 50 ? 5000 / q : 200 - 2 * q;
        int quant[2][64];
        for (int t = 0; t < 2; t++)
            for (int i = 0; i < 64; i++) {
                const int v = std::max(1, std::min(255, (kQuant[t][i] * scale + 50) / 100));
                quant[t][i] = (v * kScale[i] + 2048) >> 12;
            }

        // Three planes: brightness, and the two colours at one block for each group of blocks.
        const int cols = (width - 1) / (8 * across) + 1, rows = (height - 1) / (8 * down) + 1;
        const size_t wide = (size_t)cols * 8, bright = wide * across;
        std::vector<u8> y(bright * rows * 8 * down), cb(wide * rows * 8), cr(wide * rows * 8);
        Bits in{data};
        int last[3] = {0, 0, 0}, block[64];
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < cols; c++) {
                for (int v = 0; v < down; v++)
                    for (int h = 0; h < across; h++) {
                        read_block(in, 0, last[0], block);
                        write_block(block, quant[0], &y[((size_t)r * down + v) * 8 * bright + ((size_t)c * across + h) * 8], bright);
                    }
                for (int k = 1; k < 3; k++) {
                    read_block(in, 1, last[k], block);
                    write_block(block, quant[1], &(k == 1 ? cb : cr)[(size_t)r * 8 * wide + (size_t)c * 8], wide);
                }
            }

        // To colour with libjpeg's arithmetic, then down to the 16 bits of a texel.
        out.width = width;
        out.height = height;
        const int blocks = (width + 3) / 4;
        out.texels.assign((size_t)blocks * ((height + 3) / 4) * 32, 0);
        for (int j = 0; j < height; j++)
            for (int i = 0; i < width; i++) {
                const int Y = y[j * bright + i], u = cb[(j / down) * wide + i / across] - 128, v = cr[(j / down) * wide + i / across] - 128;
                const int red = clamp(Y + ((91881 * v + 32768) >> 16)), green = clamp(Y + ((-22554 * u + 32768 - 46802 * v) >> 16)),
                          blue = clamp(Y + ((116130 * u + 32768) >> 16));
                const u16 texel = (u16)((red >> 3) << 11 | (green >> 2) << 5 | blue >> 3);
                u8* p = &out.texels[((size_t)(j / 4 * blocks + i / 4) * 16 + j % 4 * 4 + i % 4) * 2];
                p[0] = (u8)(texel >> 8);
                p[1] = (u8)texel;
            }
        return true;
    } catch (const Error&) { return false; }
}

}  // namespace mnw
