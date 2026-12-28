#include "image.h"

#include <zlib.h>

namespace mnw {
namespace {

struct Fmt { const char* name; int bw, bh, bpp; };
const Fmt* info(int f) {
    static const std::map<int, Fmt> t = {
        {0, {"I4", 8, 8, 4}},      {1, {"I8", 8, 4, 8}},     {2, {"IA4", 8, 4, 8}},  {3, {"IA8", 4, 4, 16}},
        {4, {"RGB565", 4, 4, 16}}, {5, {"RGB5A3", 4, 4, 16}}, {6, {"RGBA8", 4, 4, 32}},
        {8, {"CI4", 8, 8, 4}},     {9, {"CI8", 8, 4, 8}},    {10, {"CI14X2", 4, 4, 16}}, {14, {"CMPR", 8, 8, 4}}};
    auto i = t.find(f);
    return i == t.end() ? nullptr : &i->second;
}

inline u8 x3(u32 v) { return (u8)(v << 5 | v << 2 | v >> 1); }
inline u8 x4(u32 v) { return (u8)(v * 17); }
inline u8 x5(u32 v) { return (u8)(v << 3 | v >> 2); }
inline u8 x6(u32 v) { return (u8)(v << 2 | v >> 4); }

struct Px { u8 r, g, b, a; };
Px rgb565(u32 v) { return {x5(v >> 11 & 31), x6(v >> 5 & 63), x5(v & 31), 255}; }
Px rgb5a3(u32 v) {
    if (v & 0x8000) return {x5(v >> 10 & 31), x5(v >> 5 & 31), x5(v & 31), 255};
    return {x4(v >> 8 & 15), x4(v >> 4 & 15), x4(v & 15), x3(v >> 12 & 7)};
}
Px ia8(u32 v) { u8 i = (u8)v; return {i, i, i, (u8)(v >> 8)}; }

void chunk(Bytes& o, const char* tag, const u8* d, size_t n) {
    auto be = [&](u32 v) { for (int s = 24; s >= 0; s -= 8) o.push_back((u8)(v >> s)); };
    be((u32)n);
    size_t at = o.size();
    o.insert(o.end(), tag, tag + 4);
    if (n) o.insert(o.end(), d, d + n);
    be((u32)crc32(0, o.data() + at, (uInt)(n + 4)));
}

const char* wrap_name(u32 w) { return w == 0 ? "clamp" : w == 1 ? "repeat" : w == 2 ? "mirror" : "unknown"; }
const char* filt_name(u32 f) {
    static const char* n[] = {"near", "linear", "near_mip_near", "lin_mip_near", "near_mip_lin", "lin_mip_lin"};
    return f < 6 ? n[f] : "unknown";
}

}  // namespace

const char* gx_format_name(int f) { const Fmt* i = info(f); return i ? i->name : "unknown"; }

size_t gx_size(int f, int w, int h) {
    const Fmt* i = info(f);
    if (!i) throw Error(fmt("unknown texture format %d", f));
    return (size_t)((w + i->bw - 1) / i->bw) * ((h + i->bh - 1) / i->bh) * (i->bw * i->bh * i->bpp / 8);
}

Image gx_decode(int f, int w, int h, View d, const Palette& pal) {
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) throw Error(fmt("bad texture size %dx%d", w, h));
    d.need(0, gx_size(f, w, h));
    const Fmt& F = *info(f);
    std::vector<Px> lut;
    if (f >= 8 && f <= 10) {
        if (pal.count <= 0) throw Error("indexed texture has no palette");
        for (int i = 0; i < pal.count; i++) {
            u32 v = pal.data.r16(i * 2);
            lut.push_back(pal.format == 0 ? ia8(v) : pal.format == 1 ? rgb565(v) : rgb5a3(v));
        }
    }
    Image im;
    im.w = w; im.h = h;
    im.rgba.assign((size_t)w * h * 4, 0);
    auto put = [&](int x, int y, Px c) { if (x < w && y < h) std::memcpy(&im.rgba[((size_t)y * w + x) * 4], &c, 4); };
    auto idx = [&](u32 i) { return i < lut.size() ? lut[i] : Px{0, 0, 0, 0}; };
    const u8* s = d.p;
    for (int by = 0; by < h; by += F.bh) for (int bx = 0; bx < w; bx += F.bw) {
        if (f == 14) {                               // CMPR: 2x2 DXT1 sub-blocks
            for (int sb = 0; sb < 4; sb++, s += 8) {
                u32 c0 = s[0] << 8 | s[1], c1 = s[2] << 8 | s[3];
                Px c[4] = {rgb565(c0), rgb565(c1), {}, {}};
                auto mix = [](int a, int b, int wa, int wb, int sh) { return (u8)((a * wa + b * wb) >> sh); };
                if (c0 > c1) {                       // the GPU blends 5/8 + 3/8, not 2/3 + 1/3
                    c[2] = {mix(c[0].r, c[1].r, 5, 3, 3), mix(c[0].g, c[1].g, 5, 3, 3), mix(c[0].b, c[1].b, 5, 3, 3), 255};
                    c[3] = {mix(c[0].r, c[1].r, 3, 5, 3), mix(c[0].g, c[1].g, 3, 5, 3), mix(c[0].b, c[1].b, 3, 5, 3), 255};
                } else {
                    c[2] = {mix(c[0].r, c[1].r, 1, 1, 1), mix(c[0].g, c[1].g, 1, 1, 1), mix(c[0].b, c[1].b, 1, 1, 1), 255};
                    c[3] = c[2]; c[3].a = 0;
                }
                for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++)
                    put(bx + (sb & 1) * 4 + x, by + (sb >> 1) * 4 + y, c[s[4 + y] >> (6 - 2 * x) & 3]);
            }
            continue;
        }
        if (f == 6) {                                // RGBA8: AR plane, then GB plane
            for (int i = 0; i < 16; i++) put(bx + i % 4, by + i / 4, {s[i * 2 + 1], s[32 + i * 2], s[33 + i * 2], s[i * 2]});
            s += 64;
            continue;
        }
        for (int y = 0; y < F.bh; y++) for (int x = 0; x < F.bw; x++) {
            u32 v;
            if (F.bpp == 4) { v = x & 1 ? *s++ & 15 : *s >> 4; }
            else if (F.bpp == 8) v = *s++;
            else { v = s[0] << 8 | s[1]; s += 2; }
            Px c{};
            switch (f) {
                case 0: { u8 i = x4(v); c = {i, i, i, i}; break; }
                case 1: { u8 i = (u8)v; c = {i, i, i, i}; break; }
                case 2: { u8 i = x4(v & 15); c = {i, i, i, x4(v >> 4)}; break; }
                case 3: c = ia8(v); break;
                case 4: c = rgb565(v); break;
                case 5: c = rgb5a3(v); break;
                case 8: case 9: c = idx(v); break;
                case 10: c = idx(v & 0x3FFF); break;
            }
            put(bx + x, by + y, c);
        }
    }
    return im;
}

Bytes png(const Image& im) {
    Bytes raw;
    size_t row = (size_t)im.w * 4;
    raw.reserve((row + 1) * im.h);
    for (int y = 0; y < im.h; y++) {                 // "up" filter: cheap, and good on UI gradients
        raw.push_back(y ? 2 : 0);
        const u8* c = &im.rgba[y * row];
        if (!y) raw.insert(raw.end(), c, c + row);
        else for (size_t i = 0; i < row; i++) raw.push_back((u8)(c[i] - c[(long)i - (long)row]));
    }
    uLongf n = compressBound((uLong)raw.size());
    Bytes z(n);
    if (compress2(z.data(), &n, raw.data(), (uLong)raw.size(), 6) != Z_OK) throw Error("zlib failed");
    Bytes o = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    u8 h[13] = {(u8)(im.w >> 24), (u8)(im.w >> 16), (u8)(im.w >> 8), (u8)im.w,
                (u8)(im.h >> 24), (u8)(im.h >> 16), (u8)(im.h >> 8), (u8)im.h, 8, 6, 0, 0, 0};
    chunk(o, "IHDR", h, 13);
    chunk(o, "IDAT", z.data(), n);
    chunk(o, "IEND", nullptr, 0);
    return o;
}

void convert_tpl(View d, Sink& out, const std::string& path) {
    u32 count = d.r32(4), table = d.r32(8);
    if (count > 4096) throw Error("TPL: unreasonable image count");
    Json j;
    j.obj().kv("source", path).key("images").arr();
    for (u32 i = 0; i < count; i++) {
        u32 h = d.r32(table + i * 8), p = d.r32(table + i * 8 + 4);
        Palette pal;
        if (p) {
            pal.count = d.r16(p);
            pal.format = (int)d.r32(p + 4);
            pal.data = d.from(d.r32(p + 8));
        }
        int ih = d.r16(h), iw = d.r16(h + 2), f = (int)d.r32(h + 4);
        u32 data = d.r32(h + 8);
        int minlod = d.r8(h + 0x21), maxlod = d.r8(h + 0x22);
        j.obj().kv("width", iw).kv("height", ih).kv("format", gx_format_name(f)).kv("format_id", f);
        j.kv("wrap_s", wrap_name(d.r32(h + 12))).kv("wrap_t", wrap_name(d.r32(h + 16)));
        j.kv("min_filter", filt_name(d.r32(h + 20))).kv("mag_filter", filt_name(d.r32(h + 24)));
        j.kv("lod_bias", d.rf(h + 28)).kv("edge_lod", d.r8(h + 0x20) != 0).kv("min_lod", minlod).kv("max_lod", maxlod);
        if (p) j.kv("palette_format", pal.format == 0 ? "IA8" : pal.format == 1 ? "RGB565" : "RGB5A3").kv("palette_entries", pal.count);
        j.key("files").arr(true);
        size_t off = data;
        for (int m = 0; m <= maxlod && m < 11; m++) {
            int mw = iw >> m ? iw >> m : 1, mh = ih >> m ? ih >> m : 1;
            std::string name = path + (count > 1 ? fmt(".%u", (unsigned)i) : "") + (m ? fmt(".mip%d", m) : "") + ".png";
            out.write(name, png(gx_decode(f, mw, mh, d.from(off), pal)));
            j.v(name.substr(name.rfind('/') + 1));
            off += gx_size(f, mw, mh);
        }
        j.end().end();
    }
    j.end().end();
    out.write(path + ".json", j.s);
}

void convert_tex0(View d, Sink& out, const std::string& path) {
    u32 data = d.r32(0x10);
    int w = d.r16(0x1C), h = d.r16(0x1E), f = (int)d.r32(0x20), mips = (int)d.r32(0x24);
    if (f >= 8 && f <= 10) throw Error("TEX0 uses an external PLT0 palette");
    size_t off = data;
    for (int m = 0; m < mips && m < 11; m++) {
        int mw = w >> m ? w >> m : 1, mh = h >> m ? h >> m : 1;
        out.write(path + (m ? fmt(".mip%d", m) : "") + ".png", png(gx_decode(f, mw, mh, d.from(off))));
        off += gx_size(f, mw, mh);
    }
    Json j;
    j.obj().kv("source", path).kv("width", w).kv("height", h).kv("format", gx_format_name(f)).kv("mipmaps", mips).end();
    out.write(path + ".json", j.s);
}

}  // namespace mnw
