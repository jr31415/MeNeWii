#include "mii.h"

#include <algorithm>
#include <cmath>

#include "image.h"

namespace mnw {

Bytes mii_by_id(View places, View id) {
    if (id.n != 8) return {};
    for (size_t at = 0; at + 74 <= places.n; at += 74) {
        const u8* m = places.p + at;
        if (std::equal(id.p, id.p + 8, m + 0x18) && mii_ok(View(m, 74))) return Bytes(m, m + 74);
    }
    return {};
}

bool mii_ok(View m) {
    if (m.n != 74) return false;
    const u32 head = m.r16(0), month = head >> 10 & 15, day = head >> 5 & 31;
    static const u8 kDays[13] = {0, 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month > 12 || !month != !day || (month && day > kDays[month]) || (head >> 1 & 15) >= 12) return false;
    if (m.r8(0x16) > 128 || m.r8(0x17) > 128 || m.r64(0x18) == 0) return false;
    struct Field { u8 at, from, width, low, high; };      // from: bits below the top of the word
    static constexpr Field kFields[] = {
        {0x20, 0, 3, 0, 7},  {0x20, 3, 3, 0, 5},  {0x20, 6, 4, 0, 11},                                          // face
        {0x22, 0, 7, 0, 71}, {0x22, 7, 3, 0, 7},                                                                // hair
        {0x24, 0, 5, 0, 23}, {0x24, 5, 5, 0, 11}, {0x26, 0, 3, 0, 7}, {0x26, 3, 4, 0, 8}, {0x26, 7, 5, 3, 18}, {0x26, 12, 4, 0, 12},  // brows
        {0x28, 0, 6, 0, 47}, {0x28, 6, 5, 0, 7},  {0x28, 11, 5, 0, 18}, {0x2A, 0, 3, 0, 5}, {0x2A, 3, 4, 0, 7}, {0x2A, 7, 4, 0, 12},  // eyes
        {0x2C, 0, 4, 0, 11}, {0x2C, 4, 4, 0, 8},  {0x2C, 8, 5, 0, 18},                                          // nose
        {0x2E, 0, 5, 0, 23}, {0x2E, 5, 2, 0, 2},  {0x2E, 7, 4, 0, 8},  {0x2E, 11, 5, 0, 18},                    // mouth
        {0x30, 0, 4, 0, 8},  {0x30, 4, 3, 0, 5},  {0x30, 7, 4, 0, 7},  {0x30, 11, 5, 0, 20},                    // glasses
        {0x32, 0, 2, 0, 3},  {0x32, 2, 2, 0, 3},  {0x32, 4, 3, 0, 7},  {0x32, 7, 4, 0, 8}, {0x32, 11, 5, 0, 16},  // beard
        {0x34, 1, 4, 0, 8},  {0x34, 5, 5, 0, 30}, {0x34, 10, 5, 0, 16},                                         // mole
    };
    for (const Field& f : kFields) {
        const u32 v = (u32)m.r16(f.at) >> (16 - f.from - f.width) & ((1u << f.width) - 1);
        if (v < f.low || v > f.high) return false;
    }
    return true;
}

namespace {

// --- the library's tables ---------------------------------------------------------------
struct Rgb { u8 r, g, b; };
constexpr Rgb kSkin[6] = {{240, 216, 196}, {255, 188, 128}, {216, 136, 80}, {255, 176, 144}, {152, 80, 48}, {82, 46, 28}};
constexpr Rgb kHair[8] = {{30, 26, 24}, {56, 32, 21}, {85, 38, 23}, {112, 64, 36}, {114, 114, 120}, {73, 54, 26}, {122, 89, 40}, {193, 159, 100}};
constexpr Rgb kGlasses[6] = {{16, 16, 16}, {96, 56, 16}, {152, 24, 16}, {32, 48, 96}, {144, 88, 0}, {96, 88, 80}};
constexpr Rgb kFavorite[12] = {{184, 64, 48}, {240, 120, 40}, {248, 216, 32}, {128, 200, 40}, {0, 116, 40}, {32, 72, 152},
                               {64, 160, 216}, {232, 96, 120}, {112, 44, 168}, {72, 56, 24}, {224, 224, 224}, {24, 24, 20}};
constexpr Rgb kEyes[6] = {{0, 0, 0}, {124, 128, 128}, {112, 80, 64}, {112, 110, 64}, {88, 104, 184}, {72, 128, 104}};
constexpr Rgb kLips[3] = {{190, 78, 38}, {216, 48, 40}, {207, 68, 71}};
constexpr Rgb kLipsInside[3] = {{113, 42, 4}, {120, 21, 16}, {126, 37, 40}};
constexpr Rgb kMole = {18, 15, 15};
constexpr u8 kEyeTurn[50] = {29, 28, 28, 28, 29, 28, 28, 28, 29, 28, 28, 28, 28, 29, 29, 28, 28, 28, 29, 29, 28, 29, 28, 29, 29,
                             28, 29, 28, 28, 29, 28, 28, 28, 29, 29, 29, 28, 28, 29, 29, 29, 28, 28, 29, 29, 29, 29, 29, 28, 28};
constexpr u8 kBrowTurn[24] = {26, 26, 27, 25, 26, 25, 26, 25, 28, 25, 26, 24, 27, 27, 26, 26, 25, 25, 26, 26, 27, 26, 25, 27};

// The resource's archives, in the order it has them.
enum Part { kBeard, kEye, kEyebrow, kFaceline, kFaceTex, kForehead, kGlass, kGlassTex, kHairShape, kMask,
            kMoleTex, kMouth, kMustache, kNose, kNoseline, kNoselineTex, kCap, kCapTex };

View part(View res, int archive, int index) {
    const u32 head = res.r32(4 + 4 * archive);
    const u16 count = res.r16(head);
    if (index < 0 || index >= count) throw Error("no such part of a face");
    const u32 table = head + 4, data = table + 4 * count + 4;
    const u32 from = res.r32(table + 4 * index);
    return res.sub(data + from, res.r32(table + 4 * index + 4) - from);
}

// --- textures ---------------------------------------------------------------------------
struct Tx { Image im; int wrap_s = 0, wrap_t = 0; };
Tx texture(View f) {
    Tx t;
    t.wrap_s = f.r8(6); t.wrap_t = f.r8(7);
    t.im = gx_decode(f.r8(0), f.r16(2), f.r16(4), f.from(f.r32(0x1C)));
    return t;
}
int wrap(int v, int n, int mode) {
    if (mode == 1) return ((v % n) + n) % n;
    if (mode == 2) { const int m = ((v % (2 * n)) + 2 * n) % (2 * n); return m < n ? m : 2 * n - 1 - m; }
    return std::clamp(v, 0, n - 1);
}
struct C4 { int r, g, b, a; };
C4 sample(const Tx& t, float u, float v) {
    const float x = u * t.im.w - 0.5f, y = v * t.im.h - 0.5f;
    const int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
    const int fx = (int)((x - x0) * 256), fy = (int)((y - y0) * 256);
    const u8* p[4];
    for (int i = 0; i < 4; i++)
        p[i] = &t.im.rgba[((size_t)wrap(y0 + (i >> 1), t.im.h, t.wrap_t) * t.im.w + wrap(x0 + (i & 1), t.im.w, t.wrap_s)) * 4];
    int c[4];
    for (int k = 0; k < 4; k++)
        c[k] = ((p[0][k] * (256 - fx) + p[1][k] * fx) * (256 - fy) + (p[2][k] * (256 - fx) + p[3][k] * fx) * fy) >> 16;
    return {c[0], c[1], c[2], c[3]};
}

// The console's colour sums: a by b in parts of 255, and its six bits to a channel.
int times(int a, int b) { return a * (b + (b >> 7)) >> 8; }
u8 six(int v) { v = std::clamp(v, 0, 255) >> 2; return (u8)(v << 2 | v >> 4); }

struct Picture {
    int w, h;
    std::vector<u8> px;                               // RGBA, each as six bits hold it
    Picture(int width, int height) : w(width), h(height), px((size_t)width * height * 4, 0) {}
};

// --- the features, painted onto the mask ------------------------------------------------
struct Info {
    int sex, color;                                   // the favourite colour
    int face, skin, face_tex;
    int hair, hair_color, flip;
    int brow, brow_turn, brow_color, brow_size, brow_y, brow_x;
    int eye, eye_turn, eye_y, eye_color, eye_size, eye_x;
    int nose, nose_size, nose_y;
    int mouth, mouth_color, mouth_size, mouth_y;
    int glasses, glasses_color, glasses_size, glasses_y;
    int mustache, beard, beard_color, beard_size, beard_y;
    int mole, mole_size, mole_y, mole_x;
};
Info read(View m) {
    auto f = [&](int at, int from, int width) { return (int)((u32)m.r16(at) >> (16 - from - width) & ((1u << width) - 1)); };
    return {f(0, 1, 1), f(0, 11, 4),
            f(0x20, 0, 3), f(0x20, 3, 3), f(0x20, 6, 4),
            f(0x22, 0, 7), f(0x22, 7, 3), f(0x22, 10, 1),
            f(0x24, 0, 5), f(0x24, 5, 5), f(0x26, 0, 3), f(0x26, 3, 4), f(0x26, 7, 5), f(0x26, 12, 4),
            f(0x28, 0, 6), f(0x28, 6, 5), f(0x28, 11, 5), f(0x2A, 0, 3), f(0x2A, 3, 4), f(0x2A, 7, 4),
            f(0x2C, 0, 4), f(0x2C, 4, 4), f(0x2C, 8, 5),
            f(0x2E, 0, 5), f(0x2E, 5, 2), f(0x2E, 7, 4), f(0x2E, 11, 5),
            f(0x30, 0, 4), f(0x30, 4, 3), f(0x30, 7, 4), f(0x30, 11, 5),
            f(0x32, 0, 2), f(0x32, 2, 2), f(0x32, 4, 3), f(0x32, 7, 4), f(0x32, 11, 5),
            f(0x34, 0, 1), f(0x34, 1, 4), f(0x34, 5, 5), f(0x34, 10, 5)};
}

enum Origin { kCentre, kLeft, kRight };
struct Quad { float x, y, w, h, angle; Origin origin; };

// shade: the part's colour (rgb) from its texel.
template <class Shade> void paint(Picture& to, bool alpha_only, const Tx& t, const Quad& q, Shade shade) {
    constexpr float kX = 0.88961464f, kY = 0.9276675f;
    const float a = q.angle * kPi / 180, c = std::cos(a), s = std::sin(a);
    const float x0 = q.origin == kCentre ? -0.5f : q.origin == kRight ? -1.0f : 0.0f;
    const float u0 = q.origin == kLeft ? 0.0f : 1.0f, u1 = 1.0f - u0;      // at the near edge and the far one
    if (q.w <= 0 || q.h <= 0) return;
    for (int py = 0; py < to.h; py++)
        for (int px = 0; px < to.w; px++) {
            const float dx = (px + 0.5f - q.x) / kX, dy = (py + 0.5f - q.y) / kY;
            const float lx = (c * dx + s * dy) / q.w, ly = (-s * dx + c * dy) / q.h;
            if (lx < x0 || lx >= x0 + 1 || ly < -0.5f || ly >= 0.5f) continue;
            const C4 texel = sample(t, u1 + (u0 - u1) * (lx - x0), ly + 0.5f);
            u8* d = &to.px[((size_t)py * to.w + px) * 4];
            const int da = d[3];
            if (alpha_only) {                         // the second time round: how much is covered
                d[3] = six(times(texel.a, 255 - da) + da);
                continue;
            }
            const Rgb k = shade(texel);
            const int src[4] = {k.r, k.g, k.b, texel.a};
            for (int i = 0; i < 4; i++) d[i] = six(times(src[i], 255 - da) + times(d[i], da));
        }
}

Picture paint_mask(View res, const Info& in, int size) {
    Picture to(size, size);
    const float unit = size / 64.0f, tx = 0.88961464f, ty = 1.1600001f * 0.9276675f;
    auto scale = [](int n) { return 1 + 0.4f * n; };
    auto angle = [](int n) { return (360.0f / 32) * (n % 32); };
    const Tx eye = texture(part(res, kEye, in.eye)), brow = texture(part(res, kEyebrow, in.brow)),
             mouth = texture(part(res, kMouth, in.mouth)), mustache = texture(part(res, kMustache, in.mustache)),
             mole = texture(part(res, kMoleTex, in.mole));

    const float ex = tx * in.eye_x, ey = 18.451525f + ty * in.eye_y, ew = 342 / 64.0f * scale(in.eye_size), eh = 288 / 64.0f * scale(in.eye_size);
    const float ea = angle(in.eye_turn + kEyeTurn[in.eye]);
    const float bx = tx * in.brow_x, by = 16.549807f + ty * in.brow_y, bw = 324 / 64.0f * scale(in.brow_size), bh = 288 / 64.0f * scale(in.brow_size);
    const float ba = angle(in.brow_turn + kBrowTurn[in.brow]);
    const float my = 29.25885f + ty * in.mouth_y, mw = 396 / 64.0f * scale(in.mouth_size), mh = 288 / 64.0f * scale(in.mouth_size);
    const float sy = 31.763554f + ty * in.beard_y, sw = 288 / 64.0f * scale(in.beard_size), sh = 576 / 64.0f * scale(in.beard_size);
    const float ox = 17.766165f + 2 * tx * in.mole_x, oy = 17.95986f + ty * in.mole_y, os = scale(in.mole_size);
    auto quad = [&](float x, float y, float w, float h, float a, Origin o) { return Quad{x * unit, y * unit, w * unit, h * unit, a, o}; };

    auto plain = [](Rgb k) { return [k](const C4&) { return k; }; };
    // Three colours, each as strong as one of the texture's channels.
    auto three = [](Rgb red, Rgb green, Rgb blue) {
        return [=](const C4& t) {
            auto sum = [&](int a, int b, int c) { return (u8)std::min(255, times(a, t.r) + times(b, t.g) + times(c, t.b)); };
            return Rgb{sum(red.r, green.r, blue.r), sum(red.g, green.g, blue.g), sum(red.b, green.b, blue.b)};
        };
    };
    const Rgb white = {255, 255, 255};
    const Rgb iris = in.eye == 9 ? Rgb{255, 130, 0} : in.eye == 20 ? Rgb{0, 255, 255} : Rgb{0, 0, 0};

    for (int pass = 0; pass < 2; pass++) {
        const bool a = pass == 1;
        if (a) for (size_t i = 3; i < to.px.size(); i += 4) to.px[i] = 0;
        const Rgb whiskers = kHair[in.beard_color];
        paint(to, a, mustache, quad(32, sy, sw, sh, 0, kRight), plain(whiskers));
        paint(to, a, mustache, quad(32, sy, sw, sh, 0, kLeft), plain(whiskers));
        paint(to, a, mouth, quad(32, my, mw, mh, 0, kCentre), three(kLips[in.mouth_color], kLipsInside[in.mouth_color], white));
        paint(to, a, brow, quad(32 - bx, by, bw, bh, ba, kRight), plain(kHair[in.brow_color]));
        paint(to, a, brow, quad(32 + bx, by, bw, bh, 360 - ba, kLeft), plain(kHair[in.brow_color]));
        // The eye's texture: red for the iris, blue for its colour, green for the white.
        paint(to, a, eye, quad(32 - ex, ey, ew, eh, ea, kRight), three(iris, white, kEyes[in.eye_color]));
        paint(to, a, eye, quad(32 + ex, ey, ew, eh, 360 - ea, kLeft), three(iris, white, kEyes[in.eye_color]));
        paint(to, a, mole, quad(ox, oy, os, os, 0, kCentre), plain(kMole));
    }
    return to;
}

// --- the head ---------------------------------------------------------------------------
struct Vertex { float x, y, z, nx, ny, nz, u, v; };
struct Mesh { std::vector<Vertex> tri; };             // three by three
struct Place { float x, y, z; };

// trans and scale move a part to where the face has it; flip mirrors it.
Mesh shape(View res, int archive, int index, const char* magic, Place trans, float scale, bool flip, Place* places = nullptr) {
    const View f = part(res, archive, index);
    Mesh mesh;
    if (!f.tag(0, magic)) throw Error("a face's part is not what it should be");
    size_t at = 4;
    if (places) for (int i = 0; i < 3; i++, at += 12) places[i] = {f.rf(at), f.rf(at + 4), f.rf(at + 8)};
    const u16 nv = f.r16(at);
    if (!nv) return mesh;
    at += 2;
    const s32 s = (s32)(256.0f * scale), tx = (s32)(256.0f * trans.x), ty = (s32)(256.0f * trans.y), tz = (s32)(256.0f * trans.z);
    std::vector<float> pos, nrm, txc;
    for (int i = 0; i < nv; i++, at += 6) {
        const s32 x = (f.rs16(at) * (flip ? -1 : 1) * s) >> 8;
        pos.push_back((s16)(tx + x) / 256.0f);
        pos.push_back((s16)(ty + ((f.rs16(at + 2) * s) >> 8)) / 256.0f);
        pos.push_back((s16)(tz + ((f.rs16(at + 4) * s) >> 8)) / 256.0f);
    }
    const u16 nn = f.r16(at);
    at += 2;
    for (int i = 0; i < nn; i++, at += 6)
        for (int k = 0; k < 3; k++) nrm.push_back((k == 0 && flip ? -f.rs16(at) : f.rs16(at + 2 * k)) / 16384.0f);
    const bool textured = !(archive == kNose || archive == kForehead || archive == kHairShape || archive == kBeard);
    if (textured) {
        const u16 nt = f.r16(at);
        at += 2;
        for (int i = 0; i < 2 * nt; i++, at += 2) txc.push_back(f.rs16(at) / 8192.0f);
    }
    for (int prims = f.r8(at++); prims > 0; prims--) {
        const int n = f.r8(at++), kind = f.r8(at++);
        std::vector<Vertex> v;
        for (int i = 0; i < n; i++) {
            const size_t p = 3 * (size_t)f.r8(at++), q = 3 * (size_t)f.r8(at++);
            const size_t t = textured ? 2 * (size_t)f.r8(at++) : 0;
            if (p + 3 > pos.size() || q + 3 > nrm.size() || (textured && t + 2 > txc.size())) throw Error("a face's part is broken");
            v.push_back({pos[p], pos[p + 1], pos[p + 2], nrm[q], nrm[q + 1], nrm[q + 2], textured ? txc[t] : 0, textured ? txc[t + 1] : 0});
        }
        auto add = [&](int a, int b, int c) { mesh.tri.insert(mesh.tri.end(), {v[a], v[b], v[c]}); };
        if (kind == 0x90) for (int i = 0; i + 2 < n; i += 3) add(i, i + 1, i + 2);
        else if (kind == 0x98) for (int i = 0; i + 2 < n; i++) add(i, i + 1 + (i & 1), i + 2 - (i & 1));
        else if (kind == 0xA0) for (int i = 1; i + 1 < n; i++) add(0, i, i + 1);
        else if (kind == 0x80) for (int i = 0; i + 3 < n; i += 4) { add(i, i + 1, i + 2); add(i, i + 2, i + 3); }
    }
    return mesh;
}

enum Cull { kBack, kFront, kNone };
enum Write { kAll, kColourOnly, kCoverOnly };         // opaque; then the see-through parts, colour and cover in turn

// The camera looks straight at the head from 600 away, 34.5 up; the light stands up, right and ahead.
template <class Shade> void draw(Picture& to, std::vector<float>& depth, const Mesh& mesh, Cull cull, Write write, Shade shade) {
    const float focal = 500.0f / 43.2f;
    const float lx = 1600, ly = 1500 - 34.5f, lz = 6000 - 600;
    struct P { float x, y, iz, light, u, v; };
    for (size_t i = 0; i + 2 < mesh.tri.size(); i += 3) {
        P p[3];
        for (int k = 0; k < 3; k++) {
            const Vertex& v = mesh.tri[i + k];
            const float ex = v.x, ey = v.y - 34.5f, ez = v.z - 600;
            if (-ez < 500 || -ez > 700) return;
            float dx = lx - ex, dy = ly - ey, dz = lz - ez;
            const float dl = std::sqrt(dx * dx + dy * dy + dz * dz), nl = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
            const float facing = nl > 0 ? std::max(0.0f, (v.nx * dx + v.ny * dy + v.nz * dz) / (dl * nl)) : 0;
            p[k] = {(focal * ex / -ez + 1) * to.w / 2, (1 - focal * ey / -ez) * to.h / 2, 1 / -ez, std::min(255.0f, 160 + 255 * facing), v.u, v.v};
        }
        const float area = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (p[1].y - p[0].y);
        // The console's front faces go round clockwise on the screen.
        if (area == 0 || (cull == kBack && area < 0) || (cull == kFront && area > 0)) continue;
        const int x0 = std::max(0, (int)std::floor(std::min({p[0].x, p[1].x, p[2].x}))), x1 = std::min(to.w - 1, (int)std::ceil(std::max({p[0].x, p[1].x, p[2].x})));
        const int y0 = std::max(0, (int)std::floor(std::min({p[0].y, p[1].y, p[2].y}))), y1 = std::min(to.h - 1, (int)std::ceil(std::max({p[0].y, p[1].y, p[2].y})));
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                float w[3];
                bool inside = true;
                for (int k = 0; k < 3 && inside; k++) {
                    const P &a = p[(k + 1) % 3], &b = p[(k + 2) % 3];
                    float e = (b.x - a.x) * (y + 0.5f - a.y) - (b.y - a.y) * (x + 0.5f - a.x);
                    float ex = b.x - a.x, ey = b.y - a.y;
                    if (area < 0) { e = -e; ex = -ex; ey = -ey; }
                    // A pixel on an edge two triangles share is the top or left one's.
                    if (e < 0 || (e == 0 && !((ey == 0 && ex > 0) || ey < 0))) inside = false;
                    w[k] = e / std::fabs(area);
                }
                if (!inside) continue;
                const float iz = w[0] * p[0].iz + w[1] * p[1].iz + w[2] * p[2].iz;
                const size_t at = (size_t)y * to.w + x;
                if (iz < depth[at]) continue;
                auto mix = [&](float P::*m) { return (w[0] * (p[0].*m) * p[0].iz + w[1] * (p[1].*m) * p[1].iz + w[2] * (p[2].*m) * p[2].iz) / iz; };
                const C4 c = shade(mix(&P::u), mix(&P::v));
                if (c.a <= 0) continue;
                const int light = (int)mix(&P::light);
                const int src[4] = {times(c.r, light), times(c.g, light), times(c.b, light), c.a};
                u8* d = &to.px[at * 4];
                if (write == kCoverOnly) {
                    d[3] = six(src[3] + times(d[3], 255 - src[3]));
                    continue;
                }
                for (int n = 0; n < (write == kAll ? 4 : 3); n++) d[n] = six(times(src[n], src[3]) + times(d[n], 255 - src[3]));
                if (write == kAll) depth[at] = iz;
            }
    }
}

Picture render(View res, const Info& in) {
    const Picture mask = paint_mask(res, in, 128);
    Tx mask_tex;
    mask_tex.im.w = mask.w; mask_tex.im.h = mask.h;
    mask_tex.im.rgba.resize(mask.px.size());
    for (size_t i = 0; i < mask.px.size(); i += 4) {   // the mask is kept as RGB5A3
        const u8* s = &mask.px[i];
        u8* d = &mask_tex.im.rgba[i];
        const bool solid = s[3] >= 0xE0;
        for (int k = 0; k < 3; k++) d[k] = solid ? (u8)((s[k] & 0xF8) | s[k] >> 5) : (u8)((s[k] & 0xF0) | s[k] >> 4);
        d[3] = solid ? 255 : (u8)((s[3] >> 5) * 0x24 + (s[3] >> 5 >> 1));
    }

    Place places[3];                                   // where the face has its nose, beard and hair
    const Place none = {0, 0, 0};
    const Mesh face = shape(res, kFaceline, in.face, "face", none, 1, false, places);
    const Place &nose_at = places[0], &beard_at = places[1], &hair_at = places[2];
    const bool flip = in.flip != 0;
    const Mesh cap = shape(res, kCap, in.hair, "cap_", hair_at, 1, flip);
    const Mesh hair = shape(res, kHairShape, in.hair, "hair", hair_at, 1, flip);
    const Mesh forehead = shape(res, kForehead, in.hair, "frhd", hair_at, 1, flip);
    const Mesh beard = shape(res, kBeard, in.beard, "berd", beard_at, 1, false);
    const float nose_size = 0.4f + 0.175f * in.nose_size;
    const Place nose_to = {nose_at.x, nose_at.y - 1.5f * (in.nose_y - 8), nose_at.z};
    const Mesh nose = shape(res, kNose, in.nose, "nose", nose_to, nose_size, false);
    const Mesh noseline = shape(res, kNoseline, in.nose, "nsln", nose_to, nose_size, false);
    const Mesh front = shape(res, kMask, in.face, "mask", none, 1, false);
    const Mesh glasses = shape(res, kGlass, 0, "glas", {nose_at.x, 5 + nose_at.y - 1.5f * (in.glasses_y - 11), 2 + nose_at.z},
                               0.15f * in.glasses_size + 0.4f, false);

    Picture to(MiiFaces::kSize, MiiFaces::kSize);
    std::vector<float> depth((size_t)to.w * to.h, 0);
    auto flat = [](Rgb k) { return [k](float, float) { return C4{k.r, k.g, k.b, 255}; }; };
    const Rgb skin = kSkin[in.skin];

    draw(to, depth, beard, kBack, kAll, flat(kHair[in.beard_color]));
    draw(to, depth, nose, kBack, kAll, flat(skin));
    draw(to, depth, forehead, flip ? kFront : kBack, kAll, flat(skin));
    draw(to, depth, hair, flip ? kFront : kBack, kAll, flat(kHair[in.hair_color]));
    if (!cap.tri.empty()) {
        const Tx t = texture(part(res, kCapTex, in.hair));
        const Rgb k = kFavorite[in.color];
        draw(to, depth, cap, flip ? kFront : kBack, kAll, [&](float u, float v) {
            const int i = sample(t, u, v).r;           // the favourite colour, lighter where the texture is
            return C4{(k.r + times(k.r, i)) / 2, (k.g + times(k.g, i)) / 2, (k.b + times(k.b, i)) / 2, 255};
        });
    }
    {
        // Wrinkles, make-up and such over the skin. The library swaps two channels: green says how much.
        const Tx t = texture(part(res, kFaceTex, in.face_tex));
        draw(to, depth, face, kBack, kAll, [&](float u, float v) {
            const C4 x = sample(t, u, v);
            auto mix = [&](int under, int over) { return (under * (256 - x.g - (x.g >> 7)) + over * (x.g + (x.g >> 7))) >> 8; };
            return C4{mix(skin.r, x.r), mix(skin.g, x.a), mix(skin.b, x.b), 255};
        });
    }
    // The see-through parts, twice: the colour, then how much they cover.
    const Tx line = noseline.tri.empty() ? Tx() : texture(part(res, kNoselineTex, in.nose));
    const Tx frames = texture(part(res, kGlassTex, in.glasses));
    for (const Write w : {kColourOnly, kCoverOnly}) {
        draw(to, depth, front, kBack, w, [&](float u, float v) { return sample(mask_tex, u, v); });
        if (!noseline.tri.empty()) draw(to, depth, noseline, kBack, w, [&](float u, float v) { return C4{0, 0, 0, sample(line, u, v).a}; });
        draw(to, depth, glasses, kNone, w, [&](float u, float v) {
            const C4 x = sample(frames, u, v);
            const Rgb k = kGlasses[in.glasses_color];
            return C4{times(k.r, x.r), times(k.g, x.g), times(k.b, x.b), x.a};
        });
    }
    return to;
}

// As the picture is kept: RGB5A3, in the GPU's tiles of four by four.
Bytes rgb5a3(const Picture& p) {
    const int bw = (p.w + 3) / 4, bh = (p.h + 3) / 4;
    Bytes out((size_t)bw * bh * 32, 0);
    size_t at = 0;
    for (int by = 0; by < bh; by++)
        for (int bx = 0; bx < bw; bx++)
            for (int y = 4 * by; y < 4 * by + 4; y++)
                for (int x = 4 * bx; x < 4 * bx + 4; x++, at += 2) {
                    if (x >= p.w || y >= p.h) continue;
                    const u8* s = &p.px[((size_t)y * p.w + x) * 4];
                    const u16 v = s[3] >= 0xE0 ? (u16)(0x8000 | (s[0] >> 3) << 10 | (s[1] >> 3) << 5 | s[2] >> 3)
                                               : (u16)((s[3] >> 5) << 12 | (s[0] >> 4) << 8 | (s[1] >> 4) << 4 | s[2] >> 4);
                    out[at] = (u8)(v >> 8);
                    out[at + 1] = (u8)v;
                }
    return out;
}

}  // namespace

Tex MiiFaces::icon(const Bytes& mii) {
    if (mii.empty()) return nullptr;
    auto have = made_.find(mii);
    if (have != made_.end()) return have->second;
    made_[mii] = nullptr;
    wanted_.push_back(mii);
    return nullptr;
}

void MiiFaces::step() {
    if (wanted_.empty()) return;
    made_[wanted_.front()] = make(wanted_.front());
    wanted_.erase(wanted_.begin());
}

Tex MiiFaces::make(const Bytes& mii) {
    Tex t;
    if (mii_ok(View(mii))) {
        try {
            if (!tried_) { tried_ = true; parts_ = s_.files.face_parts(); }
            if (!parts_.empty()) {
                const Bytes texels = rgb5a3(render(View(parts_), read(View(mii))));
                t = gfx::tex_native(5, kSize, kSize, View(texels));
            }
        } catch (const Error&) {}                     // a face that cannot be drawn is not shown
    }
    return t;
}

}  // namespace mnw
