// The console's TrueType fonts (WiiNTLG-Regular.ttc, among the shared contents), which its web pages
// are written in. Outlines are filled exactly: each pixel's share of the shape.
#pragma once
#include <memory>

#include "util.h"

namespace mnw {

class Font {
public:
    Font(std::shared_ptr<const Bytes> file, int index);          // throws Error if the file is not usable
    int ascent = 0, descent = 0, line_gap = 0, units = 1000;      // of the whole font, in units per em; descent is negative
    int glyph(u32 cp) const;                                      // 0: the font lacks it
    int advance(int glyph) const;                                 // in units
    struct Bitmap { int left = 0, top = 0, w = 0, h = 0; std::vector<u8> a; };   // top: rows above the baseline
    const Bitmap& render(int glyph, float px);                    // px: pixels to the em; kept for later

private:
    struct Point { float x, y; };
    void outline(int glyph, const float m[6], std::vector<std::vector<Point>>& out, int depth) const;
    View table(const char* tag) const;
    std::shared_ptr<const Bytes> file_;
    View d_, cmap_, glyf_, loca_, hmtx_;
    size_t base_ = 0;                                             // of this font's table list
    int long_loca_ = 0, metrics_ = 0, glyphs_ = 0;
    std::map<u32, Bitmap> cache_;
};

}  // namespace mnw
