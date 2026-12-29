// Lays a page out and paints it, the way the console's browser shows its own pages: blocks, lines of
// text and pictures, tables and placed elements, on a picture 608 wide that is stretched to the screen.
#pragma once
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

// Draws the document into page (kWidth x height, a frame's or the whole screen's); hits lists the
// elements in painting order.
void render(Document& doc, const Fonts& fonts, Pictures& pictures, Image& page, std::vector<Hit>& hits, int height = kHeight);

}  // namespace web
}  // namespace mnw
