#include "sysfont.h"

#include "compress.h"

namespace mnw {

SysFont::SysFont(Bytes file) : d_(std::move(file)) {
    View d(d_);
    if (!d.tag(0, "RFNT") && !d.tag(0, "RFNA")) throw Error("not a console font");
    size_t p = d.r16(12);
    for (u32 i = 0, n = d.r16(14); i < n; i++) {
        if (d.tag(p, "FINF")) finf_ = p + 8;
        u32 sz = d.r32(p + 4);
        if (sz < 8) throw Error("bad font section");
        p += sz;
    }
    if (!finf_) throw Error("font has no info section");
    line_feed = d.rs8(finf_ + 1); height = d.r8(finf_ + 20); width = d.r8(finf_ + 21); ascent = d.r8(finf_ + 22);
    glgr_ = d.r32(finf_ + 8); wid_ = d.r32(finf_ + 12); map_ = d.r32(finf_ + 16);
    cell_w = d.r8(glgr_); cell_h = d.r8(glgr_ + 1); baseline = d.rs8(glgr_ + 2);
    int count = d.r16(glgr_ + 8), f = d.r16(glgr_ + 10);
    per_row_ = d.r16(glgr_ + 12); rows_ = d.r16(glgr_ + 14); sw_ = d.r16(glgr_ + 16); sh_ = d.r16(glgr_ + 18);
    packed_ = f & 0x8000; fmt_ = f & 0x7FFF;
    if (!per_row_ || !rows_ || !sw_ || !sh_ || !width || !height) throw Error("bad glyph sheet size");
    u32 at = d.r32(glgr_ + 20), size = d.r32(glgr_ + 4);
    for (int i = 0; i < count; i++) {
        u32 len = packed_ ? d.r32(at) : size;
        if (packed_) at += 4;
        d.need(at, len);
        sheets_.push_back({at, len, nullptr, 0});
        at += len;
    }
}

int SysFont::index_of(u32 cp) const {
    View d(d_);
    if (cp > 0xFFFF) return -1;
    size_t m = map_;
    for (int guard = 0; m && guard < 256; guard++) {
        u32 a = d.r16(m), b = d.r16(m + 2), how = d.r16(m + 4), x = 0xFFFF;
        if (cp >= a && cp <= b) {
            if (how == 0) x = (cp - a + d.r16(m + 12)) & 0xFFFF;
            else if (how == 1) x = d.r16(m + 12 + (cp - a) * 2);
            else {                                    // sorted list of character, glyph pairs
                int lo = 0, hi = d.r16(m + 12) - 1;
                while (lo <= hi) {
                    int k = (lo + hi) / 2;
                    u32 c = d.r16(m + 14 + k * 4);
                    if (c == cp) { x = d.r16(m + 16 + k * 4); break; }
                    if (c < cp) lo = k + 1; else hi = k - 1;
                }
            }
            if (x != 0xFFFF) return (int)x;
        }
        m = d.r32(m + 8);
    }
    return -1;
}

Tex SysFont::sheet(u32 n) {
    Sheet& s = sheets_.at(n);
    s.used = ++tick_;
    if (s.tex) return s.tex;
    View src = View(d_).sub(s.off, s.len);
    Bytes tmp;
    if (packed_) { tmp = (src.r8(0) & 0xF0) == 0x20 ? huffman(src) : lz(src); src = View(tmp); }
    s.tex = gfx::tex_native(fmt_, sw_, sh_, src);
    int live = 0;                                     // keep the most recent sheets only
    Sheet* oldest = nullptr;
    for (Sheet& o : sheets_) if (o.tex) { live++; if (&o != &s && (!oldest || o.used < oldest->used)) oldest = &o; }
    Tex t = s.tex;
    if (live > 32 && oldest) oldest->tex.reset();
    return t;
}

bool SysFont::glyph(u32 cp, Glyph& g, bool fallback) {
    View d(d_);
    int i = index_of(cp);
    if (i < 0) { if (!fallback) return false; i = d.r16(finf_ + 2); }
    g.left = d.rs8(finf_ + 4); g.width = d.r8(finf_ + 5); g.advance = d.rs8(finf_ + 6);
    size_t w = wid_;
    for (int guard = 0; w && guard < 256; guard++) {
        int a = d.r16(w), b = d.r16(w + 2);
        if (i >= a && i <= b) { size_t e = w + 8 + (i - a) * 3; g.left = d.rs8(e); g.width = d.r8(e + 1); g.advance = d.rs8(e + 2); break; }
        w = d.r32(w + 4);
    }
    int per_sheet = per_row_ * rows_;
    if ((size_t)(i / per_sheet) >= sheets_.size()) return false;
    g.tex = sheet(i / per_sheet);
    int k = i % per_sheet, x = 1 + (k % per_row_) * (cell_w + 1), y = 1 + (k / per_row_) * (cell_h + 1);
    g.u0 = (float)x / sw_; g.v0 = (float)y / sh_;
    g.u1 = (float)(x + g.width) / sw_; g.v1 = (float)(y + cell_h) / sh_;
    return true;
}

}  // namespace mnw
