// Drawing interface with two implementations: gfx_gx.cpp (console) and gfx_soft.cpp (desktop
// tests). Positions are pixels of the picture the console renders: 640 x 456, in 4:3 and 16:9.
#pragma once
#include <memory>

#include "util.h"

namespace mnw {

constexpr float kPi = 3.14159265f;
constexpr u32 rgba(int r, int g, int b, int a = 255) { return (u32)r << 24 | (u32)g << 16 | (u32)b << 8 | (u32)a; }
inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
inline u32 fade(u32 c, float a) { return (c & 0xFFFFFF00) | (u32)((c & 255) * clamp01(a) + 0.5f); }          // multiplies the opacity

struct Texture {
    int w = 0, h = 0, fmt = 0;
    int top = 0;                                      // console: rows above the picture that are no part of it (see page_pixels)
    void* data = nullptr;                             // console: 32-byte aligned native texels
    u32 size = 0;
    void* tlut = nullptr;
    int tlut_fmt = 0, tlut_n = 0;
    std::vector<u32> px;                              // desktop: RGBA
    Texture() = default;
    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
    ~Texture();
};
using Tex = std::shared_ptr<Texture>;

namespace gfx {

constexpr int kW = 640, kH = 456;

void frame_begin();                                   // off-screen pictures may be drawn from here on
void scene_begin(u32 clear);                          // then the visible one
void frame_end();

void fill(float x, float y, float w, float h, u32 color);
void image(const Texture& t, float x, float y, float w, float h, u32 tint = 0xFFFFFFFF, const float* uv = nullptr);     // uv: u0 v0 u1 v1
void scissor(int x, int y, int w, int h);
void scissor_off();

// Until clip_end, drawing shows only inside a shape, as the menu's tiles are cut: `outside` is a picture
// whose opacity says what is not of it, for the top left quarter of the rectangle (x, y, w, h); it is
// turned over for the other three. Its sides are powers of two. One shape at a time.
void clip_begin(const Texture& outside, float x, float y, float w, float h);
void clip_end();

void target_begin(int w, int h, u32 clear);           // draw into the corner of the frame buffer...
void target_end(Texture& to);                         // ...and keep the result as a texture
Tex tex_target(int w, int h);
Tex tex_page(int w, int h);                           // a picture in the GPU's 16-bit colour, as the console draws its web pages...
void page_pixels(Texture& to, const u8* rgba, int x0, int y0, int x1, int y1);    // ...from 8-bit RGBA of its size (multiples of 4): that part of it
Tex tex_native(int fmt, int w, int h, View data, int tlut_fmt = -1, View tlut = View());   // texels as stored in a TPL

// --- layout materials -------------------------------------------------------------------
// Field values are the GPU's own numbers, exactly as stored in the layout file.
struct TevStage {
    u8 coord, chan, map, ras_swap, tex_swap;
    u8 c[4], cop, cbias, cscale, cclamp, cout, ck;
    u8 a[4], aop, abias, ascale, aclamp, aout, ak;
};
struct Material {
    int ntex = 0, ncoord = 0, nstage = 0;
    const Texture* tex[8] = {};
    u8 wrap_s[8] = {}, wrap_t[8] = {};
    s16 reg[3][4] = {};
    u8 konst[4][4] = {};
    u8 swap[4] = {0xE4, 0xC0, 0xD5, 0xEA};
    const TevStage* stage = nullptr;
    u8 comp0 = 7, comp1 = 7, aop = 0, ref0 = 0, ref1 = 0;
    u8 blend = 1, src = 4, dst = 5, lop = 0;
};
constexpr int kMaxCoords = 4;
struct LV { float x, y; u32 c; float uv[kMaxCoords][2]; };
void layout_quad(const Material& m, const LV v[4]);   // corners in order around the quad

}  // namespace gfx
}  // namespace mnw
