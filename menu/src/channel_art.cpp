#include "channel_art.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "saves.h"
#include "screen.h"

namespace mnw {

namespace {

void put16(Bytes& b, u32 v) { b.push_back((u8)(v >> 8)); b.push_back((u8)v); }
void put32(Bytes& b, u32 v) { put16(b, v >> 16); put16(b, v); }
void putf(Bytes& b, float f) { u32 v; std::memcpy(&v, &f, 4); put32(b, v); }
void set32(Bytes& b, size_t at, u32 v) { for (int i = 0; i < 4; i++) b[at + i] = (u8)(v >> (24 - 8 * i)); }
void name_in(Bytes& b, const std::string& s, size_t room) {
    for (size_t i = 0; i < room; i++) b.push_back(i < s.size() && i + 1 < room ? (u8)s[i] : 0);
}
void pad_to(Bytes& b, size_t of) { while (b.size() % of) b.push_back(0); }

// Pixels, four bytes each, as the RGBA8 format keeps them: in tiles of 4 by 4, the alphas and reds of a
// tile before its greens and blues.
Texels tiled(int w, int h, const Bytes& rgba) {
    Texels t;
    t.width = w;
    t.height = h;
    for (int ty = 0; ty < h; ty += 4)
        for (int tx = 0; tx < w; tx += 4)
            for (int half = 0; half < 2; half++)
                for (int y = 0; y < 4; y++)
                    for (int x = 0; x < 4; x++) {
                        const u8* p = tx + x < w && ty + y < h ? &rgba[((size_t)(ty + y) * w + tx + x) * 4] : nullptr;
                        t.data.push_back(!p ? 0 : half ? p[1] : p[3]);
                        t.data.push_back(!p ? 0 : half ? p[2] : p[0]);
                    }
    return t;
}

// The corners of `corners` (1 top left, 2 top right, 4 bottom left, 8 bottom right) rounded off.
void round_off(Bytes& rgba, int w, int h, float radius, int corners) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const float px = x + 0.5f, py = y + 0.5f;
            const bool left = px < radius, right = px > w - radius, top = py < radius, bottom = py > h - radius;
            const int corner = left && top ? 1 : right && top ? 2 : left && bottom ? 4 : right && bottom ? 8 : 0;
            if (!(corner & corners)) continue;
            const float dx = px - (left ? radius : w - radius), dy = py - (top ? radius : h - radius);
            const float in = radius - std::sqrt(dx * dx + dy * dy) + 0.5f;
            u8& alpha = rgba[((size_t)y * w + x) * 4 + 3];
            alpha = (u8)(alpha * std::max(0.0f, std::min(1.0f, in)));
        }
}

// A white shape for the layout's colours to tint: a rectangle with rounded corners, and `soft` its
// edges fading over that far, for a shadow.
Texels rounded(int w, int h, float radius, float soft = 0) {
    Bytes rgba((size_t)w * h * 4, 255);
    if (soft > 0) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                // How far outside the rectangle drawn in by `soft`, corners and all.
                const float dx = std::max(std::fabs(x + 0.5f - w / 2.0f) - (w / 2.0f - soft - radius), 0.0f);
                const float dy = std::max(std::fabs(y + 0.5f - h / 2.0f) - (h / 2.0f - soft - radius), 0.0f);
                const float out = std::max(0.0f, std::min(1.0f, (std::sqrt(dx * dx + dy * dy) - radius) / soft));
                rgba[((size_t)y * w + x) * 4 + 3] = (u8)(255 * (1 - out) * (1 - out));
            }
    } else round_off(rgba, w, h, radius, 15);
    return tiled(w, h, rgba);
}

// RGB5A3 in its tiles of 4x4, as four bytes a pixel.
Bytes pixels(const u8* tiles, int w, int h) {
    Bytes rgba((size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const u8* p = tiles + ((y / 4) * (w / 4) + x / 4) * 32 + (y % 4 * 4 + x % 4) * 2;
            const u32 v = (u32)(p[0] << 8 | p[1]);
            u8* to = &rgba[((size_t)y * w + x) * 4];
            if (v & 0x8000) {
                for (int k = 0; k < 3; k++) { const u32 c = v >> (10 - 5 * k) & 31; to[k] = (u8)(c << 3 | c >> 2); }
                to[3] = 255;
            } else {
                for (int k = 0; k < 3; k++) to[k] = (u8)((v >> (8 - 4 * k) & 15) * 17);
                to[3] = (u8)((v >> 12 & 7) * 255 / 7);
            }
        }
    return rgba;
}

Bytes texture_file(const Texels& t) {
    Bytes b;
    put32(b, 0x0020AF30); put32(b, 1); put32(b, 12);  // one picture, its table at 12
    put32(b, 0x14); put32(b, 0);                      // its head, no palette
    put16(b, (u32)t.height); put16(b, (u32)t.width); put32(b, t.format); put32(b, 0x40);
    put32(b, t.repeats); put32(b, t.repeats); put32(b, 1); put32(b, 1);                     // smoothed
    b.resize(0x40, 0);
    b.insert(b.end(), t.data.begin(), t.data.end());
    pad_to(b, 32);
    return b;
}

// A layout and its textures as the console packs them: a U8 archive of arc/blyt and arc/timg.
struct File { std::string folder, name; Bytes data; };
Bytes archive(const std::vector<File>& files) {       // those of a folder next to each other
    struct Node { bool folder; std::string name; u32 a, b; const Bytes* data; };
    std::vector<Node> nodes{{true, "", 0, 0, nullptr}, {true, "arc", 0, 0, nullptr}};
    size_t open = 0;                                  // the folder being filled
    for (const File& f : files) {
        if (!open || nodes[open].name != f.folder) {
            if (open) nodes[open].b = (u32)nodes.size();
            open = nodes.size();
            nodes.push_back({true, f.folder, 1, 0, nullptr});
        }
        nodes.push_back({false, f.name, 0, (u32)f.data.size(), &f.data});
    }
    if (open) nodes[open].b = (u32)nodes.size();
    nodes[0].b = nodes[1].b = (u32)nodes.size();
    Bytes names;
    std::vector<u32> at;
    for (const Node& n : nodes) {
        at.push_back((u32)names.size());
        names.insert(names.end(), n.name.begin(), n.name.end());
        names.push_back(0);
    }
    const u32 head = (u32)(nodes.size() * 12 + names.size());
    u32 data = (0x20 + head + 31) & ~31u;
    Bytes b;
    put32(b, 0x55AA382D); put32(b, 0x20); put32(b, head); put32(b, data);
    b.resize(0x20, 0);
    for (size_t i = 0; i < nodes.size(); i++) {
        const Node& n = nodes[i];
        put32(b, (n.folder ? 1u << 24 : 0) | at[i]);
        put32(b, n.folder ? n.a : data);
        put32(b, n.b);
        if (!n.folder) data = (data + (u32)n.data->size() + 31) & ~31u;
    }
    b.insert(b.end(), names.begin(), names.end());
    pad_to(b, 32);
    for (const Node& n : nodes)
        if (!n.folder) { b.insert(b.end(), n.data->begin(), n.data->end()); pad_to(b, 32); }
    return b;
}

// A layout, pane by pane, all of them side by side under the root.
class Board {
public:
    Board() { pane("pan1", "RootPane", 0, 0, 608, 456, 1); end(); }

    // A rectangle of one texture, its four corners tinted; `flip`: upside down and only its lower part.
    void picture(const Texels& t, float x, float y, float w, float h, u32 top, u32 bottom, bool keeps = true, float flip = 0, const std::string& name = "") {
        const int m = material(t);
        pane("pic1", name.empty() ? "P" + std::to_string(count_) : name, x, y, w, h, keeps ? 5 : 1);
        put32(panes_, top); put32(panes_, top); put32(panes_, bottom); put32(panes_, bottom);
        put16(panes_, (u32)m); panes_.push_back(1); panes_.push_back(0);
        float u1 = 1, v0 = flip > 0 ? 1 : 0, v1 = flip > 0 ? 1 - flip : 1;
        if (t.repeats) { u1 = w / t.width; v1 = h / t.height; }
        for (const float v : {0.0f, v0, u1, v0, 0.0f, v1, u1, v1}) putf(panes_, v);
        end();
    }
    void box(float x, float y, float w, float h, u32 top, u32 bottom, bool keeps = true) {
        picture(white_, x, y, w, h, top, bottom, keeps);
    }
    // One line in its place; dress_made makes it smaller if it is too long for it.
    void text(float x, float y, float w, float size, const std::string& words, u32 colour, int column = 1) {
        const std::vector<u32> letters = utf8_chars(words);
        if (letters.empty()) return;
        const float fw = size, fh = size * 1.19f;
        if (text_material_ < 0) text_material_ = new_material(-1);
        pane("txt1", "T" + std::to_string(count_), x, y, w, size * 1.3f, 5);
        const u32 length = (u32)letters.size() * 2 + 2;
        put16(panes_, length); put16(panes_, length);
        put16(panes_, (u32)text_material_); put16(panes_, 0);
        panes_.push_back((u8)(3 + column)); panes_.push_back(0); put16(panes_, 0);
        put32(panes_, 0x74);                          // where the words are, from the pane's start
        put32(panes_, colour); put32(panes_, colour);
        putf(panes_, fw); putf(panes_, fh); putf(panes_, 0); putf(panes_, 0);
        for (const u32 c : letters) put16(panes_, c > 0xFFFF ? '?' : c);
        put16(panes_, 0);
        end();
    }

    Bytes file(const std::string& name, const Art* animated = nullptr) const {
        Bytes lyt;
        lyt.insert(lyt.end(), {'R', 'L', 'Y', 'T', 0xFE, 0xFF, 0x00, 0x0A, 0, 0, 0, 0, 0x00, 0x10, 0, 0});
        u32 sections = 0;
        auto section = [&](const char* tag, const Bytes& body) {
            lyt.insert(lyt.end(), tag, tag + 4);
            put32(lyt, (u32)body.size() + 8);
            lyt.insert(lyt.end(), body.begin(), body.end());
            sections++;
        };
        auto names = [](const std::vector<std::string>& list) {
            Bytes b;
            put16(b, (u32)list.size()); put16(b, 0);
            u32 at = (u32)list.size() * 8;
            for (const std::string& n : list) { put32(b, at); put32(b, 0); at += (u32)n.size() + 1; }
            for (const std::string& n : list) { b.insert(b.end(), n.begin(), n.end()); b.push_back(0); }
            pad_to(b, 4);
            return b;
        };
        Bytes size;
        put32(size, 0x01000000); putf(size, 608); putf(size, 456);
        section("lyt1", size);
        std::vector<std::string> textures;
        for (size_t i = 0; i < used_.size(); i++) textures.push_back("t" + std::to_string(i) + ".tpl");
        section("txl1", names(textures));
        section("fnl1", names({"wbf1.brfna"}));
        Bytes mats;
        put16(mats, (u32)mats_.size()); put16(mats, 0);
        u32 at = 12 + (u32)mats_.size() * 4;
        for (const Bytes& m : mats_) { put32(mats, at); at += (u32)m.size(); }
        for (const Bytes& m : mats_) mats.insert(mats.end(), m.begin(), m.end());
        section("mat1", mats);
        // The root, then everything in it.
        const u32 root = (u32)(panes_[4] << 24 | panes_[5] << 16 | panes_[6] << 8 | panes_[7]);
        lyt.insert(lyt.end(), panes_.begin(), panes_.begin() + root);
        sections++;
        section("pas1", {});
        lyt.insert(lyt.end(), panes_.begin() + root, panes_.end());
        sections += count_ - 1;
        section("pae1", {});
        set32(lyt, 8, (u32)lyt.size());
        lyt[14] = (u8)(sections >> 8); lyt[15] = (u8)sections;

        std::vector<File> files;
        // A save's icon: which frame shows when, and the frames (Picture reads them).
        if (animated && animated->frames.size() > 1) files.push_back({"anim", "frames.bin", animated->order});
        files.push_back({"blyt", name + ".brlyt", lyt});
        for (size_t i = 0; i < used_.size(); i++) files.push_back({"timg", "t" + std::to_string(i) + ".tpl", texture_file(used_[i])});
        if (animated && animated->frames.size() > 1)
            for (size_t i = 0; i < animated->frames.size(); i++) files.push_back({"timg", "f" + std::to_string(i) + ".tpl", texture_file(animated->frames[i])});
        return archive(files);
    }

private:
    void pane(const char* tag, const std::string& name, float x, float y, float w, float h, u8 flags) {
        start_ = panes_.size();
        panes_.insert(panes_.end(), tag, tag + 4);
        put32(panes_, 0);                             // its length, filled in by end()
        panes_.push_back(flags); panes_.push_back(4); panes_.push_back(255); panes_.push_back(0);
        name_in(panes_, name, 16);
        panes_.resize(panes_.size() + 8, 0);
        for (const float v : {x, y, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, w, h}) putf(panes_, v);
    }
    void end() {
        pad_to(panes_, 4);
        set32(panes_, start_ + 4, (u32)(panes_.size() - start_));
        count_++;
    }
    int material(const Texels& t) {
        for (size_t i = 0; i < used_.size(); i++)
            if (used_[i].data == t.data && used_[i].width == t.width) return of_[i];
        used_.push_back(t);
        of_.push_back(new_material((int)used_.size() - 1));
        return of_.back();
    }
    // The texture as it is (from black to white), times the pane's colours.
    int new_material(int texture) {
        Bytes m;
        name_in(m, "M" + std::to_string(mats_.size()), 20);
        for (const int v : {0, 0, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255}) put16(m, (u32)v);
        m.resize(m.size() + 16, 255);
        put32(m, texture < 0 ? 0 : 1);                // how many textures
        if (texture >= 0) { put16(m, (u32)texture); m.push_back(used_[texture].repeats); m.push_back(used_[texture].repeats); }
        mats_.push_back(std::move(m));
        return (int)mats_.size() - 1;
    }

    Bytes panes_;
    std::vector<Bytes> mats_;
    std::vector<Texels> used_;
    std::vector<int> of_;                             // each texture's material
    Texels white_ = rounded(8, 8, 0);
    size_t start_ = 0;
    u32 count_ = 0;
    int text_material_ = -1;
};

constexpr u32 kWhite = 0xFFFFFFFF, kInk = 0x404040FF, kFaint = 0x808080FF;
u32 faded(u32 colour, int alpha) { return (colour & ~0xFFu) | (u32)alpha; }
constexpr const char* kSaveIcon = "SaveIcon";

// The size the picture is shown at: as large as fits, kept in shape.
void fitted(const Texels& t, float most_w, float most_h, float& w, float& h) {
    const float k = std::min(most_w / t.width, most_h / t.height);
    w = std::floor(t.width * k);
    h = std::floor(t.height * k);
}

// White with the faint lines the Wii Menu's pale screens have.
void paper(Board& b) {
    Bytes rgba(4 * 4 * 4, 255);
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 3; k++) rgba[i * 4 + k] = 238;
    Texels lines = tiled(4, 4, rgba);
    lines.repeats = true;
    b.picture(lines, 0, 0, 832, 460, kWhite, kWhite, false);
}

// Over the console's GameCube screen or icon: only what stands for the game, and its name.
Bytes gamecube_art(const Art& art, bool banner) {
    Board b;
    const float y = banner ? 76 : 14;
    if (!art.frames.empty()) {
        const float side = banner ? 128 : 56;
        b.picture(art.frames[0], 0, y, side, side, kWhite, kWhite, true, 0, kSaveIcon);
    } else if (!art.picture.data.empty()) {
        float w, h;
        fitted(art.picture, banner ? 288 : 112, banner ? 96 : 40, w, h);
        b.picture(art.picture, 0, y, w, h, kWhite, kWhite);
    } else b.text(0, y, banner ? 500.0f : 108.0f, banner ? 34.0f : 15.0f, art.title, kWhite);
    if (banner) b.text(0, -90, 500, 28, art.title, kWhite);
    return b.file(banner ? "banner" : "icon", &art);
}

Bytes app_banner(const Art& art) {
    Board b;
    paper(b);
    b.box(0, -128, 832, 200, faded(0xD8D8D8FF, 0), 0xD8D8D8FF, false);
    const float y = 66;
    b.picture(rounded(304, 140, 14, 14), 0, y - 6, 304, 140, faded(0x000000FF, 55), faded(0x000000FF, 55));
    b.picture(rounded(280, 116, 14), 0, y, 280, 116, 0xC4C4C4FF, 0xC4C4C4FF);
    b.picture(rounded(276, 112, 12), 0, y, 276, 112, kWhite, kWhite);
    if (!art.picture.data.empty()) {
        float w, h;
        fitted(art.picture, 256, 96, w, h);
        b.picture(art.picture, 0, y, w, h, kWhite, kWhite);
        // Its reflection, fading away below the card.
        const float part = std::min(1.0f, 32 / h), low = h * part;
        b.picture(art.picture, 0, y - 60 - low / 2, w, low, faded(kWhite, 90), faded(kWhite, 0), true, part);
        b.text(0, -54, 500, 30, art.title, kInk);
        b.text(0, -90, 460, 17, art.maker, kFaint);
    } else {                                          // no picture: the name on the card
        b.text(0, y, 250, 30, art.title, kInk);
        b.text(0, -54, 460, 19, art.maker, kFaint);
    }
    return b.file("banner");
}

Bytes app_icon(const Art& art) {
    Board b;
    paper(b);
    if (art.picture.data.empty()) b.text(0, 0, 108, 18, art.title, kInk);
    else {
        float w, h;
        fitted(art.picture, 128, 64, w, h);
        b.picture(art.picture, 0, 0, w, h, kWhite, kWhite);
    }
    return b.file("icon");
}

}  // namespace

// A folder, seen from the front: its tab, and the sheet in front of what it holds, glossy as the
// menu's buttons are: lighter towards the top, with a shine across the upper part and a shadow under it.
const std::vector<FolderColor> kFolderColors = {
    {0xE4F5FDFF, 0xA6D6F0FF, 0x86CBEAFF, 0x4E9CC6FF},     // blue, the menu's own
    {0xE9E9ECFF, 0xB7B8C2FF, 0x9496A3FF, 0x60636FFF},     // grey
    {0xF5E9E4FF, 0xE0B7A3FF, 0xD69B82FF, 0xA6603FFF},     // brown
    {0xFBE9E9FF, 0xF0ADADFF, 0xE88484FF, 0xBA4747FF},     // red
    {0xFCEFE2FF, 0xF4C98FFF, 0xEDA94FFF, 0xC37A17FF},     // orange
    {0xFBF5DFFF, 0xEFDD8DFF, 0xE4C941FF, 0xB89A12FF},     // yellow
    {0xE9F5E2FF, 0xB6DD98FF, 0x8FC763FF, 0x5C9330FF},     // green
    {0xE0F3EEFF, 0xA0DBCAFF, 0x5CC2A3FF, 0x2E8F72FF},     // teal
    {0xE2EEFCFF, 0x9CC6F1FF, 0x5C9BE6FF, 0x2E6BB3FF},     // sky, a darker blue
    {0xE8E4FBFF, 0xC0AFF0FF, 0x9B7DE6FF, 0x6D4BB3FF},     // purple
    {0xFBE4F3FF, 0xF0AFD8FF, 0xE67DBCFF, 0xB34B8CFF},     // pink
    {0xEDEDE5FF, 0xCFCFB0FF, 0xACAC7EFF, 0x7A7A4FFF},     // olive
    {0xE4FBF9FF, 0xA6EEE7FF, 0x5CD8CCFF, 0x2EA59AFF},     // turquoise
    {0xF9E4FBFF, 0xE2A6EEFF, 0xC95CD8FF, 0x962EA5FF},     // magenta
    {0xFBEEE4FF, 0xEFCBA7FF, 0xE4A563FF, 0xB3752FFF},     // tan
    {0xE4E8FBFF, 0xA7B7EFFF, 0x6384E4FF, 0x2F56B3FF},     // indigo
};

namespace {
void folder_shape(Board& b, float x, float y, float w, float h, const FolderColor& c) {
    const u32 edge = c.edge, edge_low = c.edge_low, body = c.body, body_low = c.body_low;
    const int tab_w = (int)(w * 0.4f), tab_h = (int)(h * 0.2f), round = (int)(h * 0.12f);
    b.picture(rounded((int)w + 8, (int)h + 8, round, 5), x, y - 3, w + 8, h + 8, 0x00000050, 0x00000050);
    // The lid a little lighter than the edge, toward white.
    u32 tab_lid = 0xFF;
    for (int k = 24; k >= 8; k -= 8) tab_lid |= (u32)std::min(255, (int)(edge >> k & 255) + (255 - (int)(edge >> k & 255)) * 2 / 5) << k;
    b.picture(rounded(tab_w, tab_h * 2, round), x - w / 2 + tab_w / 2.0f, y + h / 2, (float)tab_w, tab_h * 2.0f, tab_lid, edge);
    b.picture(rounded((int)w, (int)h, round), x, y, w, h, edge, edge_low);
    b.picture(rounded((int)w - 4, (int)h - 4, round - 2), x, y, w - 4, h - 4, body, body_low);
    const int shine = (int)(h * 0.44f);
    b.picture(rounded((int)w - 8, shine, round - 2), x, y + (h - shine) / 2 - 4, w - 8, (float)shine, 0xFFFFFFF0, 0xFFFFFF38);
}

Bytes folder_icon(int color) {
    Board b;
    paper(b);
    folder_shape(b, 0, -6, 116, 76, kFolderColors[(size_t)color % kFolderColors.size()]);
    return b.file("icon");
}

}  // namespace

void make_folder_art(Channel& c, int color) {
    Bytes data = folder_icon(color);
    c.icon = {0, (u32)data.size()};
    c.data = std::make_shared<const Bytes>(std::move(data));
}

void make_channel_art(const Art& art, Channel& c) {
    Bytes data = art.gamecube ? gamecube_art(art, false) : app_icon(art);
    const Bytes banner = art.gamecube ? gamecube_art(art, true) : app_banner(art);
    c.icon = {0, (u32)data.size()};
    c.banner = {(u32)data.size(), (u32)banner.size()};
    data.insert(data.end(), banner.begin(), banner.end());
    c.data = std::make_shared<const Bytes>(std::move(data));
}

bool save_icon(const Save& save, Art& art) {
    constexpr int kSide = 32, kTimes = 4, kFrame = kSide * kSide * 2;
    const int frames = (int)save.icons.size() / kFrame;
    if (!frames) return false;
    art.frames.clear();
    for (int f = 0; f < frames; f++) {                // each pixel made a square, so that it stays one
        const Bytes small = pixels(save.icons.data() + f * kFrame, kSide, kSide);
        Bytes big((size_t)kSide * kSide * kTimes * kTimes * 4);
        for (int y = 0; y < kSide * kTimes; y++)
            for (int x = 0; x < kSide * kTimes; x++)
                std::memcpy(&big[((size_t)y * kSide * kTimes + x) * 4], &small[((y / kTimes) * kSide + x / kTimes) * 4], 4);
        art.frames.push_back(tiled(kSide * kTimes, kSide * kTimes, big));
    }
    // One round of it, as Data Management would play it.
    IconClock clock;
    clock.start(save.speed, save.flags);
    art.order.clear();
    while (art.order.size() < 256) {
        art.order.push_back((u8)std::min(clock.frame(), frames - 1));
        const int was = clock.dir;
        clock.step();
        if (!was || (clock.to_and_fro ? was < 0 && clock.dir > 0 : !clock.tick)) break;
    }
    return true;
}

Texels disc_banner_picture(const u8* tiles) {
    Bytes rgba = pixels(tiles, 96, 32);
    round_off(rgba, 96, 32, 4, 15);
    return tiled(96, 32, rgba);
}

void dress_made(Shared& s, Picture& p, const Channel& c, bool banner) {
    const bool gamecube = !c.key.compare(0, 3, "gc:");
    if (!gamecube && c.key.compare(0, 4, "app:")) return;
    for (size_t i = 0; i < p.layout.panes.size(); i++) {
        Pane& q = p.layout.panes[i];
        if (q.kind != Pane::kText) continue;
        const float wide = p.layout.text_width(q.name), room = q.srt[Pane::W];
        if (wide > room) { q.fw *= room / wide; q.fh *= room / wide; }
    }
    if (!gamecube) return;
    // The console's own, its cube out of the way.
    try {
        auto under = std::make_shared<Layout>(s.files.layout(banner ? "gcBann" : "diskThum"), banner ? "my_GCtop_a" : "my_GCIcon_a", s.files.fonts);
        if (banner) {
            under->at("GCLogo0").show(false);
            under->at("GCLogo1").srt[Pane::Y] = -34;
        } else {
            under->at("GCIcon0").show(false);
            under->at("N_DiscUpdateIcon").show(false);
        }
        p.under_loop = under->anim(banner ? "my_GCTop_a_BackLoop" : "my_GCIcon_a");
        p.under = std::move(under);
    } catch (const std::exception&) {}                // on black, then
}

bool png_texels(const Bytes& png, Texels& out) {
    static const u8 kSign[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    if (png.size() < 57 || std::memcmp(png.data(), kSign, 8)) return false;
    auto word = [&](size_t at) { return (u32)(png[at] << 24 | png[at + 1] << 16 | png[at + 2] << 8 | png[at + 3]); };
    u32 w = 0, h = 0;
    int depth = 0, kind = 0;
    Bytes packed, colours, clear;
    for (size_t at = 8; at + 12 <= png.size();) {
        const u32 n = word(at);
        if (n > png.size() - at - 12) return false;
        const u8* d = png.data() + at + 8;
        const std::string tag((const char*)png.data() + at + 4, 4);
        if (tag == "IHDR" && n == 13) {
            w = word(at + 8); h = word(at + 12);
            depth = d[8]; kind = d[9];
            if (d[10] || d[11] || d[12]) return false;            // interlaced ones are not read
        } else if (tag == "PLTE") colours.assign(d, d + n);
        else if (tag == "tRNS") clear.assign(d, d + n);
        else if (tag == "IDAT") packed.insert(packed.end(), d, d + n);
        else if (tag == "IEND") break;
        at += 12 + n;
    }
    static const int kParts[7] = {1, 0, 3, 1, 2, 0, 4};
    if (!w || !h || w > 512 || h > 512 || kind > 6 || !kParts[kind] || packed.empty()) return false;
    if (depth != 8 && !((kind == 0 || kind == 3) && (depth == 1 || depth == 2 || depth == 4))) return false;
    const size_t line = ((size_t)w * kParts[kind] * depth + 7) / 8, step = std::max(1, kParts[kind] * depth / 8);
    Bytes raw((line + 1) * h);
    uLongf got = (uLongf)raw.size();
    if (uncompress(raw.data(), &got, packed.data(), (uLong)packed.size()) != Z_OK || got != raw.size()) return false;
    Bytes rgba;
    rgba.reserve((size_t)w * h * 4);
    Bytes before(line, 0), now(line, 0);
    for (u32 y = 0; y < h; y++) {
        const u8* from = raw.data() + y * (line + 1);
        const int filter = from[0];
        if (filter > 4) return false;
        for (size_t i = 0; i < line; i++) {
            const int left = i >= step ? now[i - step] : 0, up = before[i], corner = i >= step ? before[i - step] : 0;
            int add = filter == 1 ? left : filter == 2 ? up : filter == 3 ? (left + up) / 2 : 0;
            if (filter == 4) {
                const int p = left + up - corner, a = std::abs(p - left), b = std::abs(p - up), c = std::abs(p - corner);
                add = a <= b && a <= c ? left : b <= c ? up : corner;
            }
            now[i] = (u8)(from[1 + i] + add);
        }
        for (u32 x = 0; x < w; x++) {
            u8 p[4] = {0, 0, 0, 255};
            if (kind == 3 || (kind == 0 && depth < 8)) {
                const int v = now[x * depth / 8] >> (8 - depth - (x * depth) % 8) & ((1 << depth) - 1);
                if (kind == 3) {
                    if ((size_t)v * 3 + 2 >= colours.size()) return false;
                    std::memcpy(p, &colours[v * 3], 3);
                    if ((size_t)v < clear.size()) p[3] = clear[v];
                } else p[0] = p[1] = p[2] = (u8)(v * 255 / ((1 << depth) - 1));
            } else {
                const u8* s = &now[(size_t)x * kParts[kind]];
                const bool grey = kind == 0 || kind == 4;
                for (int k = 0; k < 3; k++) p[k] = s[grey ? 0 : k];
                if (kind == 4) p[3] = s[1];
                if (kind == 6) p[3] = s[3];
            }
            rgba.insert(rgba.end(), p, p + 4);
        }
        before = now;
    }
    out = tiled((int)w, (int)h, rgba);
    return true;
}

}  // namespace mnw
