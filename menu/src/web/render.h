// Lays a page out and paints it, the way the console's browser shows its own pages: blocks, lines of
// text and pictures, tables and placed elements, on a picture 608 wide that is stretched to the screen.
#pragma once
#include <algorithm>

#include "dom.h"
#include "font.h"
#include "picture.h"

namespace mnw {
namespace web {

constexpr int kWidth = 608, kHeight = 456;

struct Fonts {
    Font* gothic = nullptr;                           // "Wii NTLG Gothic": fixed pitch
    Font* pgothic = nullptr;                          // "Wii NTLG PGothic": proportional, and the default
};

// Decoded pictures, kept while the settings are open.
class Pictures {
public:
    explicit Pictures(Load load) : load_(std::move(load)) {}
    const Image* get(const std::string& path);        // null: none, or unreadable
private:
    Load load_;
    std::map<std::string, std::unique_ptr<Image>> have_;
};

struct Hit {                                          // where an element can be pointed at
    Element* e = nullptr;
    float x = 0, y = 0, w = 0, h = 0;
};

struct Cmd {                                          // one thing to paint
    enum Kind { kBox, kFill, kPicture, kGlyph } kind = kBox;     // a box paints nothing: it can be pointed at
    Element* e = nullptr;
    float x = 0, y = 0, w = 0, h = 0;                 // the area
    u32 color = 0;                                    // 0xRRGGBBAA
    const Image* image = nullptr;
    float ox = 0, oy = 0, sw = 0, sh = 0;             // a picture's corner and size as shown
    bool repeat_x = false, repeat_y = false, visible = true;     // of a glyph, repeat_x: thickened
    const Font::Bitmap* glyph = nullptr;
};

struct Area {                                         // whole pixels, x1 and y1 past the end
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool empty() const { return x1 <= x0 || y1 <= y0; }
    void add(const Area& a) {
        if (a.empty()) return;
        if (empty()) *this = a;
        else { x0 = std::min(x0, a.x0); y0 = std::min(y0, a.y0); x1 = std::max(x1, a.x1); y1 = std::max(y1, a.y1); }
    }
};

// Draws the document into page (kWidth x height, a frame's or the whole screen's); hits lists the
// elements in painting order. was holds what page was last painted from (empty: nothing yet): only
// what differs from it is painted again, and that part of the page is returned.
Area render(Document& doc, const Fonts& fonts, Pictures& pictures, Image& page, std::vector<Cmd>& was, std::vector<Hit>& hits, int height = kHeight);

}  // namespace web
}  // namespace mnw
