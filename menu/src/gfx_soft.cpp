// Software implementation of gfx.h. Slow and simple: it exists to compare the menu with
// recordings of the real one, and follows the console's GPU closely enough for that.
#include "gfx_soft.h"

#include <algorithm>
#include <cmath>

namespace mnw {

Texture::~Texture() {}

namespace gfx {

bool soft_skip = false;

namespace {

constexpr int W = kW, H = kH;
std::vector<u32> fb(W * H, 0xFF);
int sx0 = 0, sy0 = 0, sx1 = W, sy1 = H;               // scissor
int tw, th;                                           // off-screen target size, 0 = none
const Texture* clip = nullptr;                        // what drawing is confined by, and where
float clip_x, clip_y, clip_w, clip_h;

struct P { float x, y, a[4 + kMaxCoords * 2]; };      // position, colour 0..255, texture coordinates

inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
inline int wrap(int v, int n, int mode) {
    if (mode == 0) return clampi(v, 0, n - 1);
    int m = v % n;
    if (m < 0) m += n;
    if (mode == 2 && ((v - m) / n & 1)) m = n - 1 - m;
    return m;
}
struct C4 { int v[4]; };
C4 sample(const Texture& t, float u, float v, int ws = 0, int wt = 0) {
    float x = u * t.w - 0.5f, y = v * t.h - 0.5f;
    if (!(std::fabs(x) < 1e6f) || !(std::fabs(y) < 1e6f)) return C4{{0, 0, 0, 0}};
    int ix = (int)std::floor(x), iy = (int)std::floor(y);
    int fx = (int)((x - ix) * 256), fy = (int)((y - iy) * 256);
    int xa = wrap(ix, t.w, ws), xb = wrap(ix + 1, t.w, ws), ya = wrap(iy, t.h, wt), yb = wrap(iy + 1, t.h, wt);
    u32 p[4] = {t.px[ya * t.w + xa], t.px[ya * t.w + xb], t.px[yb * t.w + xa], t.px[yb * t.w + xb]};
    int w[4] = {(256 - fx) * (256 - fy), fx * (256 - fy), (256 - fx) * fy, fx * fy};
    C4 o;
    for (int k = 0; k < 4; k++) {
        int s = 24 - k * 8, sum = 32768;
        for (int i = 0; i < 4; i++) sum += (int)(p[i] >> s & 255) * w[i];
        o.v[k] = sum >> 16;
    }
    return o;
}

void blend(u32& d, int r, int g, int b, int a) {
    int dr = d >> 24, dg = d >> 16 & 255, db = d >> 8 & 255, k = 255 - a;
    auto mix = [&](int s, int t) { return std::min(255, (s * a + t * k + 127) / 255); };
    d = rgba(mix(r, dr), mix(g, dg), mix(b, db));
}

// How much of what is drawn on a pixel is inside the clip's shape, of 255.
int inside(int x, int y);

template <class F> void tri(const P& A, const P& B0, const P& C0, int n, F&& shade) {
    auto q = [](float v) { return (long long)std::llrint(v * 3072.0); };      // the console samples pixels at 7/12, not at the centre
    const P *b = &B0, *c = &C0;
    long long ax = q(A.x), ay = q(A.y), bx = q(b->x), by = q(b->y), cx = q(c->x), cy = q(c->y);
    long long area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    if (!area) return;
    if (area < 0) { std::swap(b, c); std::swap(bx, cx); std::swap(by, cy); area = -area; }
    int x0 = std::max<long long>(sx0, std::min({ax, bx, cx}) / 3072 - 1), x1 = std::min<long long>(sx1 - 1, std::max({ax, bx, cx}) / 3072 + 1);
    int y0 = std::max<long long>(sy0, std::min({ay, by, cy}) / 3072 - 1), y1 = std::min<long long>(sy1 - 1, std::max({ay, by, cy}) / 3072 + 1);
    struct Edge { long long dx, dy, x, y; int bias; } e[3] = {{cx - bx, cy - by, bx, by, 0}, {ax - cx, ay - cy, cx, cy, 0}, {bx - ax, by - ay, ax, ay, 0}};
    for (Edge& k : e) k.bias = (k.dy < 0 || (k.dy == 0 && k.dx > 0)) ? 0 : -1;       // top-left rule: shared edges are drawn once
    float inv = 1.0f / (float)area;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            long long px = x * 3072LL + 1792, py = y * 3072LL + 1792, w[3];
            bool in = true;
            for (int i = 0; i < 3 && in; i++) { w[i] = e[i].dx * (py - e[i].y) - e[i].dy * (px - e[i].x); in = w[i] + e[i].bias >= 0; }
            if (!in) continue;
            float f0 = w[0] * inv, f1 = w[1] * inv, f2 = w[2] * inv, at[4 + kMaxCoords * 2];
            for (int i = 0; i < n; i++) at[i] = A.a[i] * f0 + b->a[i] * f1 + c->a[i] * f2;
            u32& d = fb[y * W + x];
            const u32 was = d;
            shade(d, at);
            if (clip && d != was) {
                const int keep = inside(x, y), dr = was >> 24, dg = was >> 16 & 255, db = was >> 8 & 255;
                auto mix = [&](int now, int old) { return (now * keep + old * (255 - keep) + 127) / 255; };
                d = rgba(mix(d >> 24, dr), mix(d >> 16 & 255, dg), mix(d >> 8 & 255, db));
            }
        }
}

int inside(int x, int y) {
    const float u = (x + 7.0f / 12 - clip_x) * 2 / clip_w, v = (y + 7.0f / 12 - clip_y) * 2 / clip_h;
    return 255 - sample(*clip, u, v, 2, 2).v[3];
}

}  // namespace

Image soft_image() {
    Image im;
    im.w = W; im.h = H;
    im.rgba.resize(fb.size() * 4);
    for (size_t i = 0; i < fb.size(); i++) for (int k = 0; k < 4; k++) im.rgba[i * 4 + k] = (u8)(fb[i] >> (24 - k * 8));
    return im;
}

void frame_begin() {}
void frame_end() {}
void scene_begin(u32 clear) { std::fill(fb.begin(), fb.end(), clear | 255); scissor_off(); }
void scissor(int x, int y, int w, int h) {
    int mw = tw ? tw : W, mh = th ? th : H;
    sx0 = clampi(x, 0, mw); sy0 = clampi(y, 0, mh); sx1 = clampi(x + w, sx0, mw); sy1 = clampi(y + h, sy0, mh);
}
void scissor_off() { sx0 = sy0 = 0; sx1 = tw ? tw : W; sy1 = th ? th : H; }

void clip_begin(const Texture& outside, float x, float y, float w, float h) {
    clip = &outside;
    clip_x = x; clip_y = y; clip_w = w; clip_h = h;
}
void clip_end() { clip = nullptr; }

void target_begin(int w, int h, u32 clear) {
    if (w > W || h > H) throw Error("render target larger than the frame buffer");
    tw = w; th = h;
    scissor_off();
    if (soft_skip) return;
    for (int y = 0; y < h; y++) std::fill_n(&fb[y * W], w, clear | 255);
}
void target_end(Texture& to) {
    if (!soft_skip) for (int y = 0; y < th; y++) std::copy_n(&fb[y * W], tw, &to.px[y * to.w]);
    tw = th = 0;
    scissor_off();
}

void image(const Texture* t, float x, float y, float w, float h, u32 tint, const float* uv) {
    if (soft_skip) return;
    static const float kAll[4] = {0, 0, 1, 1};
    if (!uv) uv = kAll;
    P p[4];
    for (int i = 0; i < 4; i++) {
        bool r = i == 1 || i == 2, b = i >= 2;
        p[i] = P{r ? x + w : x, b ? y + h : y, {(float)(tint >> 24), (float)(tint >> 16 & 255), (float)(tint >> 8 & 255), (float)(tint & 255), r ? uv[2] : uv[0], b ? uv[3] : uv[1]}};
    }
    auto shade = [&](u32& d, const float* a) {
        int c[4];
        for (int k = 0; k < 4; k++) c[k] = (int)(a[k] + 0.5f);
        if (t) { C4 s = sample(*t, a[4], a[5]); for (int k = 0; k < 4; k++) c[k] = c[k] * s.v[k] / 255; }
        if (c[3] > 0) blend(d, c[0], c[1], c[2], c[3]);
    };
    tri(p[0], p[1], p[2], 6, shade);
    tri(p[0], p[2], p[3], 6, shade);
}
void image(const Texture& t, float x, float y, float w, float h, u32 tint, const float* uv) { image(&t, x, y, w, h, tint, uv); }
void fill(float x, float y, float w, float h, u32 c) { image(nullptr, x, y, w, h, c, nullptr); }

// --- textures ---------------------------------------------------------------------------
Tex tex_native(int fmt, int w, int h, View data, int tlut_fmt, View tlut) {
    Palette pal;
    if (tlut_fmt >= 0) { pal.data = tlut; pal.format = tlut_fmt; pal.count = (int)(tlut.n / 2); }
    Image im = gx_decode(fmt, w, h, data, pal);
    auto t = std::make_shared<Texture>();
    t->w = w; t->h = h; t->fmt = fmt;
    t->px.resize((size_t)w * h);
    for (size_t i = 0; i < t->px.size(); i++) t->px[i] = rgba(im.rgba[i * 4], im.rgba[i * 4 + 1], im.rgba[i * 4 + 2], im.rgba[i * 4 + 3]);
    return t;
}
Tex tex_target(int w, int h) { auto t = std::make_shared<Texture>(); t->w = w; t->h = h; t->px.assign((size_t)w * h, 0xFF); return t; }
Tex tex_page(int w, int h) { return tex_target(w, h); }
void page_pixels(Texture& to, const u8* from, int x0, int y0, int x1, int y1) {
    // To 16 bits and back, as the console's own GPU reads it.
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            const size_t i = (size_t)y * to.w + x;
            const u8* p = from + i * 4;
            auto less = [](int v) { return v - (v >> 7); };    // as the console narrows them: the upper half one step down first
            const int r = less(p[0]) >> 3, g = less(p[1]) >> 2, b = less(p[2]) >> 3;
            to.px[i] = rgba(r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2);
        }
}

// --- layout materials: a direct model of the console's texture combiner -------------------
void layout_quad(const Material& m, const LV v[4]) {
    if (soft_skip) return;
    static const int kFrac[8] = {255, 223, 191, 159, 128, 96, 64, 32};
    auto cmp = [](int c, int a, int b) { switch (c & 7) { case 0: return false; case 1: return a < b; case 2: return a == b; case 3: return a <= b; case 4: return a > b; case 5: return a != b; case 6: return a >= b; default: return true; } };
    int nc = std::min(m.ncoord, kMaxCoords);
    P p[4];
    for (int i = 0; i < 4; i++) {
        p[i].x = v[i].x; p[i].y = v[i].y;
        for (int k = 0; k < 4; k++) p[i].a[k] = (float)(v[i].c >> (24 - 8 * k) & 255);
        for (int k = 0; k < nc; k++) { p[i].a[4 + k * 2] = v[i].uv[k][0]; p[i].a[5 + k * 2] = v[i].uv[k][1]; }
    }
    auto shade = [&](u32& d, const float* at) {
        int reg[4][4] = {};                           // PREV, C0, C1, C2
        for (int i = 0; i < 3; i++) for (int k = 0; k < 4; k++) reg[i + 1][k] = m.reg[i][k];
        int ras[4];
        for (int k = 0; k < 4; k++) ras[k] = (int)(at[k] + 0.5f);
        for (int s = 0; s < m.nstage; s++) {
            const TevStage& t = m.stage[s];
            int tx[4] = {255, 255, 255, 255}, rs[4];
            if (t.map < m.ntex && m.tex[t.map] && t.coord < nc) {
                C4 c = sample(*m.tex[t.map], at[4 + t.coord * 2], at[5 + t.coord * 2], m.wrap_s[t.map], m.wrap_t[t.map]);
                for (int k = 0; k < 4; k++) tx[k] = c.v[m.swap[t.tex_swap & 3] >> (k * 2) & 3];
            }
            for (int k = 0; k < 4; k++) rs[k] = t.chan == 0xFF ? 0 : ras[m.swap[t.ras_swap & 3] >> (k * 2) & 3];
            int kc[3], ka;
            for (int k = 0; k < 3; k++) kc[k] = t.ck < 8 ? kFrac[t.ck] : t.ck < 12 ? 0 : t.ck < 16 ? m.konst[t.ck - 12][k] : m.konst[(t.ck - 16) & 3][(t.ck - 16) >> 2 & 3];
            ka = t.ak < 8 ? kFrac[t.ak] : t.ak < 16 ? 0 : m.konst[(t.ak - 16) & 3][(t.ak - 16) >> 2 & 3];
            auto cin = [&](int sel, int k) { switch (sel & 15) {
                case 0: case 2: case 4: case 6: return reg[sel >> 1][k];
                case 1: case 3: case 5: case 7: return reg[sel >> 1][3];
                case 8: return tx[k]; case 9: return tx[3]; case 10: return rs[k]; case 11: return rs[3];
                case 12: return 255; case 13: return 128; case 14: return kc[k]; default: return 0; } };
            auto ain = [&](int sel) { switch (sel & 7) { case 0: case 1: case 2: case 3: return reg[sel][3]; case 4: return tx[3]; case 5: return rs[3]; case 6: return ka; default: return 0; } };
            auto eval = [&](int a, int b, int c, int dd, int op, int bias, int scale, bool clamp) {
                a &= 255; b &= 255; c &= 255;
                int r = (a * (255 - c) + b * c + 127) / 255;
                r = (op & 1 ? dd - r : dd + r) + (bias == 1 ? 128 : bias == 2 ? -128 : 0);
                r = scale == 1 ? r * 2 : scale == 2 ? r * 4 : scale == 3 ? r >> 1 : r;
                return clamp ? clampi(r, 0, 255) : clampi(r, -1024, 1023);
            };
            int out[4], A[3], B[3];
            for (int k = 0; k < 3; k++) { A[k] = cin(t.c[0], k) & 255; B[k] = cin(t.c[1], k) & 255; }
            int aa = ain(t.a[0]) & 255, ab = ain(t.a[1]) & 255;
            auto wide_cmp = [&](int op, int k) {      // comparison operators, 8..15
                long a, b;
                switch (op >> 1 & 3) {
                    case 0: a = A[0]; b = B[0]; break;
                    case 1: a = A[1] << 8 | A[0]; b = B[1] << 8 | B[0]; break;
                    case 2: a = A[2] << 16 | A[1] << 8 | A[0]; b = B[2] << 16 | B[1] << 8 | B[0]; break;
                    default: a = k < 3 ? A[k] : aa; b = k < 3 ? B[k] : ab; break;
                }
                return op & 1 ? a == b : a > b;
            };
            for (int k = 0; k < 3; k++)
                out[k] = t.cop < 8 ? eval(A[k], B[k], cin(t.c[2], k), cin(t.c[3], k), t.cop, t.cbias, t.cscale, t.cclamp)
                                   : clampi(cin(t.c[3], k) + (wide_cmp(t.cop, k) ? cin(t.c[2], k) & 255 : 0), t.cclamp ? 0 : -1024, t.cclamp ? 255 : 1023);
            out[3] = t.aop < 8 ? eval(aa, ab, ain(t.a[2]), ain(t.a[3]), t.aop, t.abias, t.ascale, t.aclamp)
                               : clampi(ain(t.a[3]) + (wide_cmp(t.aop, 3) ? ain(t.a[2]) & 255 : 0), t.aclamp ? 0 : -1024, t.aclamp ? 255 : 1023);
            for (int k = 0; k < 3; k++) reg[t.cout & 3][k] = out[k];
            reg[t.aout & 3][3] = out[3];
        }
        int o[4];
        for (int k = 0; k < 4; k++) o[k] = clampi(reg[0][k], 0, 255);
        bool c0 = cmp(m.comp0, o[3], m.ref0), c1 = cmp(m.comp1, o[3], m.ref1);
        if (!(m.aop == 0 ? c0 && c1 : m.aop == 1 ? c0 || c1 : m.aop == 2 ? c0 != c1 : c0 == c1)) return;
        int dc[4] = {(int)(d >> 24), (int)(d >> 16 & 255), (int)(d >> 8 & 255), 255};
        int sf[3], df[3];
        for (int k = 0; k < 3; k++) {
            switch (m.src & 7) { case 0: sf[k] = 0; break; case 1: sf[k] = 255; break; case 2: sf[k] = dc[k]; break; case 3: sf[k] = 255 - dc[k]; break; case 4: sf[k] = o[3]; break; case 5: sf[k] = 255 - o[3]; break; case 6: sf[k] = 255; break; default: sf[k] = 0; }
            switch (m.dst & 7) { case 0: df[k] = 0; break; case 1: df[k] = 255; break; case 2: df[k] = o[k]; break; case 3: df[k] = 255 - o[k]; break; case 4: df[k] = o[3]; break; case 5: df[k] = 255 - o[3]; break; case 6: df[k] = 255; break; default: df[k] = 0; }
            int r = m.blend == 0 ? o[k] : m.blend == 3 ? dc[k] - o[k] : (o[k] * sf[k] + dc[k] * df[k] + 127) / 255;
            o[k] = clampi(r, 0, 255);
        }
        d = rgba(o[0], o[1], o[2]);
    };
    tri(p[0], p[1], p[2], 4 + nc * 2, shade);
    tri(p[0], p[2], p[3], 4 + nc * 2, shade);
}

}  // namespace gfx
}  // namespace mnw
