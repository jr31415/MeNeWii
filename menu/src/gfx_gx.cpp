// Console implementation of gfx.h. The layout files hold the GPU's own settings, so they are
// handed over as they are and the hardware draws what it draws for the Wii Menu.
#include "gfx_gx.h"

#include <gccore.h>
#include <malloc.h>
#include <ogc/conf.h>

#include <algorithm>

#include "gfx.h"

namespace mnw {

namespace {
std::vector<void*> trash;                             // texels the GPU may still be reading
mutex_t trash_lock = LWP_MUTEX_NULL;                  // textures also come and go on the loading thread
}
Texture::~Texture() {
    LWP_MutexLock(trash_lock);
    if (data) trash.push_back(data);
    if (tlut) trash.push_back(tlut);
    LWP_MutexUnlock(trash_lock);
}

namespace gfx {

namespace {

GXRModeObj mode;
void* xfb[2];
int back = 0;
int tw = 0, th = 0;                                   // off-screen target size, 0 = none
Material last;                                        // what the GPU is set up for
enum { kNothing, kPlain, kPlainTex, kLayout } state = kNothing;
int coords = -1;
const Texture* clip = nullptr;                        // what drawing is confined by, and ...
float clip_at[4];                                     // ... where: x, y, w, h

// One more stage after the `stages` that draw: the opacity is taken away where the clip's picture says.
// Its place in that picture is made from where each corner is on the screen.
void confine(int nc, int stages) {
    if (!clip) return;
    const float sx = 2 / clip_at[2], sy = 2 / clip_at[3];
    ::Mtx at = {{sx, 0, 0, -clip_at[0] * sx}, {0, sy, 0, -clip_at[1] * sy}, {0, 0, 1, 0}};
    GX_LoadTexMtxImm(at, GX_TEXMTX0, GX_MTX2x4);
    // The coordinates before it come with the corners; one of them may have been the clip's a moment ago.
    for (int i = 0; i < nc; i++) GX_SetTexCoordGen(GX_TEXCOORD0 + i, GX_TG_MTX2x4, GX_TG_TEX0 + i, GX_IDENTITY);
    GX_SetTexCoordGen(GX_TEXCOORD0 + nc, GX_TG_MTX2x4, GX_TG_POS, GX_TEXMTX0);
    GX_SetNumTexGens(nc + 1);
    GX_SetTevOrder(stages, GX_TEXCOORD0 + nc, GX_TEXMAP7, GX_COLORNULL);
    GX_SetTevSwapMode(stages, GX_TEV_SWAP0, GX_TEV_SWAP0);
    GX_SetTevColorIn(stages, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
    GX_SetTevAlphaIn(stages, GX_CA_APREV, GX_CA_ZERO, GX_CA_TEXA, GX_CA_ZERO);
    GX_SetTevColorOp(stages, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GX_SetTevAlphaOp(stages, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GX_SetNumTevStages((u8)(stages + 1));
}

void vertices(int nc) {                               // position, colour, texture coordinates
    if (nc == coords) return;
    coords = nc;
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    for (int i = 0; i < nc; i++) GX_SetVtxDesc(GX_VA_TEX0 + i, GX_DIRECT);
    GX_SetNumTexGens(nc);
}
void bind(int slot, const Texture& t, u8 ws, u8 wt) {
    GXTexObj o;
    const u16 h = (u16)(t.h + t.top);
    if (t.tlut) {
        GXTlutObj l;
        GX_InitTlutObj(&l, t.tlut, (u8)t.tlut_fmt, (u16)t.tlut_n);
        GX_LoadTlut(&l, GX_TLUT0 + slot);
        GX_InitTexObjCI(&o, t.data, (u16)t.w, h, (u8)t.fmt, ws, wt, GX_FALSE, GX_TLUT0 + slot);
    } else GX_InitTexObj(&o, t.data, (u16)t.w, h, (u8)t.fmt, ws, wt, GX_FALSE);
    GX_LoadTexObj(&o, GX_TEXMAP0 + slot);
}
void view(int w, int h) {
    Mtx44 m;
    guOrtho(m, 0, (f32)h, 0, (f32)w, -1, 1);
    GX_LoadProjectionMtx(m, GX_ORTHOGRAPHIC);
    GX_SetViewport(0, 0, (f32)w, (f32)h, 0, 1);
    GX_SetScissor(0, 0, w, h);
}
void plain(const Texture* t) {
    auto want = t ? kPlainTex : kPlain;
    if (state != want) {
        state = want;
        vertices(t ? 1 : 0);
        GX_SetNumTevStages(1);
        GX_SetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
        GX_SetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA);
        GX_SetTevOp(GX_TEVSTAGE0, t ? GX_MODULATE : GX_PASSCLR);
        GX_SetTevOrder(GX_TEVSTAGE0, t ? GX_TEXCOORD0 : GX_TEXCOORDNULL, t ? GX_TEXMAP0 : GX_TEXMAP_NULL, GX_COLOR0A0);
        GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
        GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
        confine(t ? 1 : 0, 1);
    }
    if (t) bind(0, *t, GX_CLAMP, GX_CLAMP);
}
void quad(const Texture* t, float x, float y, float w, float h, u32 c, const float* uv) {
    static const float kAll[4] = {0, 0, 1, 1};
    if (!uv) uv = kAll;
    plain(t);
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        bool r = i == 1 || i == 2, b = i >= 2;
        GX_Position2f32(r ? x + w : x, b ? y + h : y);
        GX_Color1u32(c);
        if (t) GX_TexCoord2f32(r ? uv[2] : uv[0], b ? uv[3] : uv[1]);
    }
    GX_End();
}

}  // namespace

// --- start-up ---------------------------------------------------------------------------
static s8 boot_offset;                                // the console's sideways offset as VIDEO_Init took it
static bool shaped_wide;                              // the picture's shape and sideways place, as last set
static int shaped_offset;
constexpr int kMostLines = 576;                       // of any TV mode: the frame buffers are made to hold that

// The Wii Menu's picture has 456 lines, centred on the TV.
static void shape(const GXRModeObj& base) {
    mode = base;
    int lines = mode.viHeight;
    mode.fbWidth = kW; mode.efbHeight = kH;
    mode.xfbHeight = (u16)(kH * lines / 480);
    mode.viHeight = mode.xfbHeight;
    mode.viYOrigin = (u16)(mode.viYOrigin + (lines - mode.viHeight) / 2);
    mode.viWidth = shaped_wide ? 686 : 670;
    mode.viXOrigin = (u16)std::max(0, (VI_MAX_WIDTH_NTSC - mode.viWidth) / 2 + shaped_offset - boot_offset);
}

// How the GPU hands a finished picture to a frame buffer of this mode.
static void copy_setup() {
    GX_SetDispCopySrc(0, 0, kW, kH);
    GX_SetDispCopyYScale(GX_GetYScaleFactor(kH, mode.xfbHeight));
    GX_SetDispCopyDst(mode.fbWidth, mode.xfbHeight);
    GX_SetCopyFilter(mode.aa, mode.sample_pattern, GX_TRUE, mode.vfilter);
    GX_SetFieldMode(mode.field_rendering, mode.viHeight == 2 * mode.xfbHeight ? GX_ENABLE : GX_DISABLE);
}

void gx_init(bool wide) {
    LWP_MutexInit(&trash_lock, false);
    VIDEO_Init();
    CONF_GetDisplayOffsetH(&boot_offset);             // VIDEO_Init took this up; it is added to the origin
    shaped_wide = wide;
    shaped_offset = boot_offset;
    shape(*VIDEO_GetPreferredMode(nullptr));
    u32 size = VIDEO_PadFramebufferWidth(mode.fbWidth) * kMostLines * VI_DISPLAY_PIX_SZ;
    for (void*& f : xfb) {
        f = memalign(32, size);
        DCInvalidateRange(f, size);
        f = MEM_K0_TO_K1(f);
        VIDEO_ClearFrameBuffer(&mode, f, COLOR_BLACK);
    }
    VIDEO_Configure(&mode);
    VIDEO_SetNextFramebuffer(xfb[0]);
    VIDEO_SetBlack(true);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (mode.viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();

    constexpr u32 kFifo = 512 * 1024;
    void* fifo = memalign(32, kFifo);
    std::memset(fifo, 0, kFifo);
    GX_Init(fifo, kFifo);
    GX_SetCopyClear(GXColor{0, 0, 0, 255}, GX_MAX_Z24);
    copy_setup();
    GX_SetDispCopyGamma(GX_GM_1_0);
    GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GX_SetDither(GX_FALSE);
    GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    GX_SetColorUpdate(GX_TRUE);
    GX_SetAlphaUpdate(GX_FALSE);
    GX_SetCullMode(GX_CULL_NONE);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    for (int i = 0; i < kMaxCoords; i++) {
        GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0 + i, GX_TEX_ST, GX_F32, 0);
        GX_SetTexCoordGen(GX_TEXCOORD0 + i, GX_TG_MTX2x4, GX_TG_TEX0 + i, GX_IDENTITY);
    }
    GX_SetNumChans(1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_VTX, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
    ::Mtx id;
    guMtxIdentity(id);
    GX_LoadPosMtxImm(id, GX_PNMTX0);
    GX_SetCurrentMtx(GX_PNMTX0);
}
void gx_black(bool on) { VIDEO_SetBlack(on); VIDEO_Flush(); }

// Another resolution or refresh rate, asked for in the settings while the screen is black. A PAL
// console's progressive picture is a 60 Hz one.
void gx_set_mode(bool progressive, bool rgb60) {
    const u32 format = mode.viTVMode >> 2;
    const bool pal = format == VI_PAL || format == VI_EURGB60;
    const GXRModeObj* base = pal ? (progressive ? &TVEurgb60Hz480Prog : rgb60 ? &TVEurgb60Hz480IntDf : &TVPal576IntDfScale)
                           : format == VI_MPAL ? (progressive ? &TVMpal480Prog : &TVMpal480IntDf)
                                               : (progressive ? &TVNtsc480Prog : &TVNtsc480IntDf);
    VIDEO_SetBlack(true);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    shape(*base);
    for (void* f : xfb) VIDEO_ClearFrameBuffer(&mode, f, COLOR_BLACK);
    VIDEO_Configure(&mode);
    VIDEO_SetNextFramebuffer(xfb[back ^ 1]);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (mode.viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();
    copy_setup();
}

void gx_set_picture(bool wide, int offset) {
    shaped_wide = wide;
    shaped_offset = offset;
    mode.viWidth = wide ? 686 : 670;
    mode.viXOrigin = (u16)std::max(0, (VI_MAX_WIDTH_NTSC - mode.viWidth) / 2 + offset - boot_offset);
    VIDEO_Configure(&mode);
    VIDEO_Flush();
}

// --- frames -----------------------------------------------------------------------------
void frame_begin() {
    GX_InvVtxCache();
    GX_InvalidateTexAll();
    state = kNothing; coords = -1;
    view(kW, kH);
}
void scene_begin(u32 clear) { fill(0, 0, kW, kH, clear | 255); }
void frame_end() {
    GX_CopyDisp(xfb[back], GX_TRUE);
    GX_DrawDone();
    LWP_MutexLock(trash_lock);
    for (void* p : trash) std::free(p);
    trash.clear();
    LWP_MutexUnlock(trash_lock);
    VIDEO_SetNextFramebuffer(xfb[back]);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    back ^= 1;
}
void scissor(int x, int y, int w, int h) {
    int mw = tw ? tw : kW, mh = th ? th : kH;
    int x0 = std::clamp(x, 0, mw), y0 = std::clamp(y, 0, mh), x1 = std::clamp(x + w, x0, mw), y1 = std::clamp(y + h, y0, mh);
    GX_SetScissor(x0, y0, x1 - x0, y1 - y0);
}
void scissor_off() { GX_SetScissor(0, 0, tw ? tw : kW, th ? th : kH); }

void clip_begin(const Texture& outside, float x, float y, float w, float h) {
    clip = &outside;
    clip_at[0] = x; clip_at[1] = y; clip_at[2] = w; clip_at[3] = h;
    bind(7, outside, GX_MIRROR, GX_MIRROR);
    state = kNothing; coords = -1;                    // all is set up again, with the clip's stage
}
void clip_end() {
    if (!clip) return;
    clip = nullptr;
    for (int i = 0; i <= kMaxCoords; i++) GX_SetTexCoordGen(GX_TEXCOORD0 + i, GX_TG_MTX2x4, GX_TG_TEX0 + i, GX_IDENTITY);
    state = kNothing; coords = -1;
}

void image(const Texture& t, float x, float y, float w, float h, u32 tint, const float* uv) {
    float below[4];                                   // with rows above the picture, v counts from under them
    if (t.top) {
        const float k = 1.0f / (float)(t.h + t.top);
        below[0] = uv ? uv[0] : 0; below[1] = (t.top + (uv ? uv[1] : 0) * t.h) * k;
        below[2] = uv ? uv[2] : 1; below[3] = (t.top + (uv ? uv[3] : 1) * t.h) * k;
        uv = below;
    }
    quad(&t, x, y, w, h, tint, uv);
}
void fill(float x, float y, float w, float h, u32 c) { quad(nullptr, x, y, w, h, c, nullptr); }

// --- textures ---------------------------------------------------------------------------
Tex tex_native(int fmt, int w, int h, View data, int tlut_fmt, View tlut) {
    auto keep = [](View v, u32 size) {
        u8* p = (u8*)memalign(32, (size + 31) & ~31u);
        if (!p) throw std::bad_alloc();
        std::memset(p, 0, (size + 31) & ~31u);
        std::memcpy(p, v.p, std::min<size_t>(size, v.n));
        DCFlushRange(p, (size + 31) & ~31u);
        return p;
    };
    auto t = std::make_shared<Texture>();
    t->w = w; t->h = h; t->fmt = fmt;
    t->size = GX_GetTexBufferSize((u16)w, (u16)h, (u32)fmt, GX_FALSE, 0);
    t->data = keep(data, t->size);
    if (tlut_fmt >= 0 && tlut.n) { t->tlut = keep(tlut, (u32)tlut.n); t->tlut_fmt = tlut_fmt; t->tlut_n = (int)(tlut.n / 2); }
    return t;
}
Tex tex_target(int w, int h) {
    auto t = std::make_shared<Texture>();
    t->w = w; t->h = h; t->fmt = GX_TF_RGBA8;
    t->size = GX_GetTexBufferSize((u16)w, (u16)h, GX_TF_RGBA8, GX_FALSE, 0);
    t->data = memalign(32, t->size);
    if (!t->data) throw std::bad_alloc();
    std::memset(t->data, 0, t->size);
    DCFlushRange(t->data, t->size);
    return t;
}
// An emulator tells that a picture has changed by looking at some of its bytes only, and can miss a
// change as small as one digit (Dolphin, as it comes). It always looks at the first eight, so a page's
// texture begins with a row of blocks that is never drawn and holds a number new at every upload.
Tex tex_page(int w, int h) {
    auto t = std::make_shared<Texture>();
    t->w = w; t->h = h; t->top = 4; t->fmt = GX_TF_RGB565;
    t->size = GX_GetTexBufferSize((u16)w, (u16)(h + t->top), GX_TF_RGB565, GX_FALSE, 0);
    t->data = memalign(32, t->size);
    if (!t->data) throw std::bad_alloc();
    std::memset(t->data, 0, t->size);
    DCFlushRange(t->data, t->size);
    return t;
}
// The GPU keeps such pictures in blocks of 4 x 4 pixels, a row of blocks after another. The console
// takes each colour of the upper half one step down before it drops the low bits (248 shows as 247).
void page_pixels(Texture& to, const u8* rgba, int x0, int y0, int x1, int y1) {
    for (int ty = y0 & ~3; ty < y1; ty += 4) {
        u16* const first = (u16*)to.data + (size_t)(to.top + ty) * to.w + (x0 & ~3) * 4;
        u16* out = first;
        for (int tx = x0 & ~3; tx < x1; tx += 4)
            for (int y = ty; y < ty + 4; y++) {
                const u8* p = rgba + ((size_t)y * to.w + tx) * 4;
                for (int x = 0; x < 4; x++, p += 4) *out++ = (u16)((p[0] - (p[0] >> 7)) >> 3 << 11 | (p[1] - (p[1] >> 7)) >> 2 << 5 | (p[2] - (p[2] >> 7)) >> 3);
            }
        DCFlushRange(first, (u32)((u8*)out - (u8*)first));
    }
    static u32 uploads = 0;
    ++uploads;
    std::memcpy(to.data, &uploads, sizeof uploads);
    DCFlushRange(to.data, 32);
}
void target_begin(int w, int h, u32 clear) {
    tw = w; th = h;
    view(w, h);
    fill(0, 0, (float)w, (float)h, clear | 255);
}
void target_end(Texture& to) {
    GX_SetTexCopySrc(0, 0, (u16)tw, (u16)th);
    GX_SetTexCopyDst((u16)to.w, (u16)to.h, (u32)to.fmt, GX_FALSE);
    GX_SetCopyFilter(GX_FALSE, nullptr, GX_FALSE, nullptr);          // the picture as it is: smoothed once, on its way out
    GX_CopyTex(to.data, GX_FALSE);
    GX_PixModeSync();
    GX_SetCopyFilter(mode.aa, mode.sample_pattern, GX_TRUE, mode.vfilter);
    GX_InvalidateTexAll();
    tw = th = 0;
    view(kW, kH);
}

// --- layout materials -------------------------------------------------------------------
void layout_quad(const Material& m, const LV v[4]) {
    int nc = std::min(m.ncoord, kMaxCoords);
    if (state != kLayout || std::memcmp(&last, &m, sizeof m)) {
        state = kLayout;
        std::memcpy(&last, &m, sizeof m);
        vertices(nc);
        for (int i = 0; i < m.ntex; i++) if (m.tex[i]) bind(i, *m.tex[i], m.wrap_s[i], m.wrap_t[i]);
        for (int i = 0; i < 3; i++) GX_SetTevColorS10(GX_TEVREG0 + i, GXColorS10{m.reg[i][0], m.reg[i][1], m.reg[i][2], m.reg[i][3]});
        for (int i = 0; i < 4; i++) {
            GX_SetTevKColor(GX_KCOLOR0 + i, GXColor{m.konst[i][0], m.konst[i][1], m.konst[i][2], m.konst[i][3]});
            GX_SetTevSwapModeTable(GX_TEV_SWAP0 + i, m.swap[i] & 3, m.swap[i] >> 2 & 3, m.swap[i] >> 4 & 3, m.swap[i] >> 6 & 3);
        }
        GX_SetNumTevStages((u8)m.nstage);
        for (int i = 0; i < m.nstage; i++) {
            const TevStage& t = m.stage[i];
            bool tex = t.map < m.ntex && m.tex[t.map] && t.coord < nc;
            GX_SetTevOrder(i, tex ? GX_TEXCOORD0 + t.coord : GX_TEXCOORDNULL, tex ? GX_TEXMAP0 + t.map : GX_TEXMAP_NULL, t.chan == 0xFF ? GX_COLORNULL : GX_COLOR0A0);
            GX_SetTevSwapMode(i, t.ras_swap, t.tex_swap);
            GX_SetTevColorIn(i, t.c[0], t.c[1], t.c[2], t.c[3]);
            GX_SetTevAlphaIn(i, t.a[0], t.a[1], t.a[2], t.a[3]);
            GX_SetTevColorOp(i, t.cop, t.cbias, t.cscale, t.cclamp, t.cout);
            GX_SetTevAlphaOp(i, t.aop, t.abias, t.ascale, t.aclamp, t.aout);
            GX_SetTevKColorSel(i, t.ck);
            GX_SetTevKAlphaSel(i, t.ak);
        }
        GX_SetAlphaCompare(m.comp0, m.ref0, m.aop, m.comp1, m.ref1);
        GX_SetBlendMode(m.blend, m.src, m.dst, m.lop);
        confine(nc, m.nstage);
    }
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        GX_Position2f32(v[i].x, v[i].y);
        GX_Color1u32(v[i].c);
        for (int k = 0; k < nc; k++) GX_TexCoord2f32(v[i].uv[k][0], v[i].uv[k][1]);
    }
    GX_End();
}

}  // namespace gfx
}  // namespace mnw
