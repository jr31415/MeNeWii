// The console's own fonts (BRFNT / BRFNA), read from internal memory at run time.
#pragma once
#include "gfx.h"

namespace mnw {

class SysFont {
public:
    explicit SysFont(Bytes file);                     // throws Error if the file is not usable
    struct Glyph { Tex tex; float u0, v0, u1, v1; int left, width, advance; };
    bool glyph(u32 cp, Glyph& g, bool fallback = false);
    int line_feed, height, width, ascent, cell_w, cell_h, baseline;
    bool intensity() const { return fmt_ < 2; }       // glyphs hold coverage only
private:
    int index_of(u32 cp) const;
    Tex sheet(u32 n);
    Bytes d_;
    size_t finf_ = 0, glgr_ = 0, wid_ = 0, map_ = 0;
    int per_row_, rows_, sw_, sh_, fmt_;
    bool packed_;
    struct Sheet { u32 off, len; Tex tex; u32 used; };
    std::vector<Sheet> sheets_;
    u32 tick_ = 0;
};

}  // namespace mnw
