#include "render.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace mnw {
namespace web {

const Image* Pictures::get(const std::string& path) {
    auto f = have_.find(path);
    if (f != have_.end()) return f->second.get();
    std::unique_ptr<Image>& slot = have_[path];
    Bytes b;
    if (!path.empty() && load_(path, b)) {
        try { slot.reset(new Image(decode_picture(View(b)))); }
        catch (const Error&) {}
    }
    return slot.get();
}

namespace {

struct Style {
    // passed on to what is inside
    u32 color = 0;                                    // 0xRRGGBB
    // Fixed: what a form field asks for. Gothic: what other text gets, which takes only a name the
    // console knows; the pages' "Wii NTLG Gothic Latin" is none, so their text stays proportional.
    bool gothic = false, fixed = false, bold = false, visible = true;
    float size = 16, line = -1, indent = 0;           // line: its height in pixels, or < 0 for the font's own
    int align = 0;                                    // 0 left, 1 centre, 2 right
    // of the element alone
    bool placed = false, has_left = false, has_top = false, has_w = false, has_h = false;
    float left = 0, top = 0, width = 0, height = 0, margin[4] = {}, padding[4] = {};
    int z = 0, valign = -1;                           // 0 top, 1 middle, 2 bottom
    u32 back = 0;                                     // 0xRRGGBBAA
    std::string image;                                // behind it
    bool repeat_x = true, repeat_y = true;
    float at_x = 0, at_y = 0;                         // of the picture behind: a share of the free space...
    float px_x = 0, px_y = 0;                         // ... plus pixels
};

bool length(const std::string& s, float whole, float& out) {
    char* end = nullptr;
    const float v = std::strtof(s.c_str(), &end);
    if (end == s.c_str()) return false;
    out = *end == '%' ? whole * v / 100 : v;
    return true;
}

bool colour(const std::string& s, u32& out) {
    if (s.size() == 7 && s[0] == '#') { out = (u32)std::strtoul(s.c_str() + 1, nullptr, 16); return true; }
    if (s.size() == 4 && s[0] == '#') { const u32 v = (u32)std::strtoul(s.c_str() + 1, nullptr, 16); out = (v >> 8 & 15) * 0x110000 + (v >> 4 & 15) * 0x1100 + (v & 15) * 0x11; return true; }
    static const std::pair<const char*, u32> kNames[] = {{"white", 0xFFFFFF}, {"black", 0}, {"red", 0xFF0000}, {"blue", 0x0000FF}, {"gray", 0x808080}, {"silver", 0xC0C0C0}};
    for (const auto& n : kNames) if (lower(s) == n.first) { out = n.second; return true; }
    return false;
}

// The pixels a command paints.
Area cover(const Cmd& c, const Image& page) {
    if (c.kind == Cmd::kBox) return {};
    return {std::max(0, (int)std::floor(c.x)), std::max(0, (int)std::floor(c.y)), std::min(page.w, (int)std::ceil(c.x + c.w)), std::min(page.h, (int)std::ceil(c.y + c.h))};
}

bool same(const Cmd& a, const Cmd& b) {
    return a.kind == b.kind && a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h && a.color == b.color && a.image == b.image &&
           a.ox == b.ox && a.oy == b.oy && a.sw == b.sw && a.sh == b.sh && a.repeat_x == b.repeat_x && a.repeat_y == b.repeat_y && a.glyph == b.glyph;
}

// Where the two lists could paint differently: most changes swap one picture for another, so the
// lists agree but for a few places.
Area differs(const std::vector<Cmd>& was, const std::vector<Cmd>& now, const Image& page) {
    const size_t n = was.size(), m = now.size();
    size_t a = 0, b = 0;
    while (a < n && a < m && same(was[a], now[a])) a++;
    while (b < n - a && b < m - a && same(was[n - 1 - b], now[m - 1 - b])) b++;
    Area out;
    if (n == m) {
        for (size_t i = a; i < m - b; i++) if (!same(was[i], now[i])) { out.add(cover(was[i], page)); out.add(cover(now[i], page)); }
    } else {
        for (size_t i = a; i < n - b; i++) out.add(cover(was[i], page));
        for (size_t i = a; i < m - b; i++) out.add(cover(now[i], page));
    }
    return out;
}

inline void over(u8* out, u32 r, u32 g, u32 b, u32 a) {
    if (a == 255) { out[0] = (u8)r; out[1] = (u8)g; out[2] = (u8)b; return; }
    out[0] = (u8)((r * a + out[0] * (255 - a) + 127) / 255);
    out[1] = (u8)((g * a + out[1] * (255 - a) + 127) / 255);
    out[2] = (u8)((b * a + out[2] * (255 - a) + 127) / 255);
}

// Which pixel of a picture's row or column each of the page's shows, or -1 for none. Worked out
// once for each, not for every pixel: the Wii is slow to turn whole numbers into fractions.
void sources(std::vector<int>& out, int from, int to, float origin, float shown, int size, bool repeat) {
    out.resize((size_t)std::max(0, to - from));
    for (int p = from; p < to; p++) {
        float u = p - origin;
        if (shown != size) u = std::floor((u + 0.5f) * size / shown);
        int i = (int)u;
        if (repeat) i = ((i % size) + size) % size;
        out[(size_t)(p - from)] = i >= 0 && i < size ? i : -1;
    }
}

void paint(const Cmd& c, Image& page, const Area& clip) {
    Area a = cover(c, page);
    a.x0 = std::max(a.x0, clip.x0); a.y0 = std::max(a.y0, clip.y0); a.x1 = std::min(a.x1, clip.x1); a.y1 = std::min(a.y1, clip.y1);
    if (a.empty()) return;
    auto row = [&](int y) { return &page.rgba[((size_t)y * page.w + a.x0) * 4]; };
    const int n = a.x1 - a.x0;
    const u32 r = c.color >> 24, g = c.color >> 16 & 255, b = c.color >> 8 & 255;
    if (c.kind == Cmd::kFill) {
        const u32 alpha = c.color & 255;
        if (!alpha) return;
        for (int y = a.y0; y < a.y1; y++) {
            u8* out = row(y);
            for (int x = 0; x < n; x++, out += 4) over(out, r, g, b, alpha);
        }
    } else if (c.kind == Cmd::kGlyph) {
        const Font::Bitmap& m = *c.glyph;
        const int left = (int)c.x, top = (int)c.y;
        for (int y = a.y0; y < a.y1; y++) {
            const int gy = y - top;
            if (gy < 0 || gy >= m.h) continue;
            const u8* in = &m.a[(size_t)gy * m.w];
            u8* out = row(y);
            for (int x = a.x0; x < a.x1; x++, out += 4) {
                const int gx = x - left;
                u32 alpha = gx >= 0 && gx < m.w ? in[gx] : 0;
                if (c.repeat_x && gx >= 1 && gx - 1 < m.w) alpha = std::min<u32>(255, alpha + in[gx - 1]);
                if (alpha) over(out, r, g, b, alpha);
            }
        }
    } else {
        const Image& im = *c.image;
        static std::vector<int> cols, rows;
        sources(cols, a.x0, a.x1, c.ox, c.sw, im.w, c.repeat_x);
        sources(rows, a.y0, a.y1, c.oy, c.sh, im.h, c.repeat_y);
        for (int y = a.y0; y < a.y1; y++) {
            const int iv = rows[(size_t)(y - a.y0)];
            if (iv < 0) continue;
            const u8* in = &im.rgba[(size_t)iv * im.w * 4];
            u8* out = row(y);
            for (int x = 0; x < n; x++, out += 4) {
                const int iu = cols[(size_t)x];
                if (iu < 0) continue;
                const u8* s = in + (size_t)iu * 4;
                const u32 alpha = s[3];
                if (alpha == 255) std::memcpy(out, s, 4);
                else if (alpha) over(out, s[0], s[1], s[2], alpha);
            }
        }
    }
}

struct Layer {
    int z = 0;
    std::vector<Cmd> cmds;
    std::vector<std::unique_ptr<Layer>> over;         // placed elements inside
    Layer* add(int at) { over.emplace_back(new Layer()); over.back()->z = at; return over.back().get(); }
};

struct Atom {                                         // a word, a space, a picture or a break in a line
    enum Kind { kWord, kSpace, kPicture, kBreak } kind;
    Element* e;
    Style st;
    float w, above, below;                            // of the baseline
    std::vector<u32> chars;
    const Image* image;
    float h;
};

class Renderer {
public:
    Renderer(Document& d, const Fonts& f, Pictures& p) : doc_(d), fonts_(f), pictures_(p) {}

    Style style(Element* e, const Style& outer) const {
        Style s = outer;
        const Style base;
        s.placed = s.has_left = s.has_top = s.has_w = s.has_h = false;
        s.left = s.top = s.width = s.height = 0;
        std::copy(base.margin, base.margin + 4, s.margin);
        std::copy(base.padding, base.padding + 4, s.padding);
        s.z = 0; s.valign = -1; s.back = 0; s.image.clear(); s.repeat_x = s.repeat_y = true; s.at_x = s.at_y = s.px_x = s.px_y = 0;

        std::map<std::string, std::string> d;         // what applies, weakest first
        const std::string& t = e->tag;
        if (t == "th") { s.bold = true; s.align = 1; }
        if (t == "td") s.align = 0;
        if (t == "b" || t == "strong") s.bold = true;
        if (t == "center") s.align = 1;
        if (e->field()) d["color"] = "#000000";       // a field does not take the colour of the text around it
        // the attributes of old pages
        if (e->has("width")) d["width"] = e->value("width");
        if (e->has("height")) d["height"] = e->value("height");
        if (e->has("align") && t != "img" && t != "table") d["text-align"] = e->value("align");
        if (e->has("valign")) d["vertical-align"] = e->value("valign");
        if (e->has("color")) d["color"] = e->value("color");
        if (e->has("bgcolor")) d["background-color"] = e->value("bgcolor");
        if (e->has("background")) d["background-image"] = "url(/" + resolve(doc_.path, e->value("background")) + ")";
        std::vector<const Rule*> matched;
        const std::string id = e->id(), cls = " " + e->value("class") + " ";
        for (const Rule& r : doc_.rules) {
            if (!r.pseudo.empty()) continue;           // the pages only take the underline off their links with these
            if (!r.tag.empty() && r.tag != t) continue;
            if (!r.id.empty() && r.id != id) continue;
            if (!r.cls.empty() && cls.find(" " + r.cls + " ") == std::string::npos) continue;
            matched.push_back(&r);
        }
        std::stable_sort(matched.begin(), matched.end(), [](const Rule* a, const Rule* b) { return a->weight < b->weight || (a->weight == b->weight && a->order < b->order); });
        for (const Rule* r : matched) for (const auto& kv : r->decls) d[kv.first] = kv.second;
        for (const auto& kv : e->style) d[kv.first] = kv.second;

        float v = 0;
        for (const auto& kv : d) {
            const std::string& k = kv.first;
            const std::string& x = kv.second;
            const std::string lx = lower(x);
            if (k == "position") s.placed = lx == "absolute";
            else if (k == "left") s.has_left = length(x, kWidth, s.left);
            else if (k == "top") s.has_top = length(x, kHeight, s.top);
            else if (k == "width") s.has_w = length(x, kWidth, s.width);
            else if (k == "height") s.has_h = length(x, kHeight, s.height);
            else if (k == "color") colour(x, s.color);
            else if (k == "background-color" || k == "background") { u32 c; if (colour(x, c)) s.back = c << 8 | 255; }
            else if (k == "background-image") s.image = lx == "none" ? "" : doc_.url(x, doc_.path);
            else if (k == "background-repeat") { s.repeat_x = lx == "repeat" || lx == "repeat-x"; s.repeat_y = lx == "repeat" || lx == "repeat-y"; }
            else if (k == "background-position") {
                std::string a = lx, b = "center";
                const size_t sp = lx.find(' ');
                if (sp != std::string::npos) { a = lx.substr(0, sp); b = lx.substr(sp + 1); }
                if (a == "top" || a == "bottom") std::swap(a, b);
                auto place = [](const std::string& w, float& share, float& px) {
                    px = 0; share = 0;
                    if (w == "center") share = 0.5f;
                    else if (w == "right" || w == "bottom") share = 1;
                    else if (w == "left" || w == "top") share = 0;
                    else if (!w.empty() && w.back() == '%') share = std::strtof(w.c_str(), nullptr) / 100;
                    else px = std::strtof(w.c_str(), nullptr);
                };
                place(a, s.at_x, s.px_x);
                place(b, s.at_y, s.px_y);
            }
            else if (k == "font-size") { if (length(x, outer.size, v)) s.size = v; }
            else if (k == "font-family") {
                const size_t g = lx.find("ntlg gothic"), p = lx.find("ntlg pgothic");
                s.fixed = g != std::string::npos && (p == std::string::npos || g < p);
                s.gothic = s.fixed && lx.compare(g + 11, 6, " latin") != 0;
            }
            else if (k == "font-weight") s.bold = lx == "bold" || lx == "bolder" || std::atoi(lx.c_str()) >= 600;
            else if (k == "text-align") s.align = lx == "center" || lx == "middle" ? 1 : lx == "right" ? 2 : 0;
            else if (k == "text-indent") length(x, kWidth, s.indent);
            else if (k == "vertical-align") s.valign = lx == "top" ? 0 : lx == "bottom" ? 2 : 1;
            else if (k == "visibility") s.visible = lx != "hidden";
            else if (k == "z-index") s.z = std::atoi(x.c_str());
            else if (k.compare(0, 7, "margin-") == 0 || k.compare(0, 8, "padding-") == 0) {
                const std::string side = k.substr(k.find('-') + 1);
                const int i = side == "top" ? 0 : side == "right" ? 1 : side == "bottom" ? 2 : 3;
                length(x, kWidth, k[0] == 'm' ? s.margin[i] : s.padding[i]);
            }
        }
        // "130%" and "24px" are heights of lines.
        const auto lh = d.find("line-height");
        if (lh != d.end() && length(lh->second, s.size, v) && v >= 0) s.line = v;     // a negative one is no height
        return s;
    }

    static bool blockish(const Element* e) {
        for (const char* t : {"div", "table", "p", "form", "center", "h1", "h2", "h3", "ul", "ol", "li", "body", "html"}) if (e->tag == t) return true;
        return false;
    }

    // --- backgrounds ---------------------------------------------------------------------------
    void behind(Element* e, const Style& s, float x, float y, float w, float h, Layer& layer) {
        Cmd box;
        box.e = e; box.x = x; box.y = y; box.w = w; box.h = h; box.visible = s.visible;
        layer.cmds.push_back(box);
        if (!s.visible) return;
        if (s.back) { Cmd c = box; c.kind = Cmd::kFill; c.color = s.back; layer.cmds.push_back(c); }
        if (const Image* im = s.image.empty() ? nullptr : pictures_.get(s.image)) {
            Cmd c = box;
            c.kind = Cmd::kPicture;
            c.image = im;
            c.sw = (float)im->w; c.sh = (float)im->h;
            c.ox = x + std::floor((w - im->w) * s.at_x + s.px_x); c.oy = y + std::floor((h - im->h) * s.at_y + s.px_y);
            c.repeat_x = s.repeat_x; c.repeat_y = s.repeat_y;
            layer.cmds.push_back(c);
        }
    }

    // --- lines ---------------------------------------------------------------------------------
    Font& font(const Style& s) const { return *(s.gothic ? fonts_.gothic : fonts_.pgothic); }
    // Each glyph is moved on by a whole number of pixels, as in the console's browser.
    static float step_of(Font& f, int glyph, float size) { return std::floor(f.advance(glyph) * size / f.units + 0.5f); }
    float advance(const Style& s, u32 cp) const {
        Font& f = font(s);
        return step_of(f, f.glyph(cp), s.size);
    }
    void metrics(const Style& s, float& above, float& below) const {
        Font& f = font(s);
        const float a = f.ascent * s.size / f.units, d = -f.descent * s.size / f.units;
        // A line without a height of its own is as tall as the font's ascent and descent in whole
        // pixels, without the gap the font asks for: at 60 px the pages' own places count on it.
        const float line = s.line >= 0 ? s.line : std::floor(a + 0.5f) + std::floor(d + 0.5f), half = (line - a - d) / 2;
        above = a + half; below = d + half;
    }

    void gather(Element* e, const Style& s, std::vector<Atom>& out) {
        if (e->tag.empty()) {
            // Spaces collapse; words are kept whole.
            const std::vector<u32> chars = utf8_chars(e->text);
            float above, below;
            metrics(s, above, below);
            std::vector<u32> word;
            float w = 0;
            auto flush = [&] {
                if (word.empty()) return;
                out.push_back({Atom::kWord, e->parent, s, w, above, below, word, nullptr, 0});
                word.clear();
                w = 0;
            };
            for (u32 cp : chars) {
                if (cp == ' ' || cp == '\n' || cp == '\r' || cp == '\t') {
                    flush();
                    if (!out.empty() && out.back().kind != Atom::kSpace && out.back().kind != Atom::kBreak) out.push_back({Atom::kSpace, e->parent, s, advance(s, ' '), above, below, {}, nullptr, 0});
                } else {
                    word.push_back(cp);
                    w += advance(s, cp == 0xA0 ? ' ' : cp);
                    if (cp >= 0x3000) flush();        // Japanese and Korean text breaks anywhere
                }
            }
            flush();
            return;
        }
        if (e->tag == "script" || e->tag == "style" || e->tag == "title" || e->tag == "head") return;
        const Style own = style(e, s);
        if (own.placed) return;                       // taken care of by the block around
        if (e->tag == "br") { float a, b; metrics(own, a, b); out.push_back({Atom::kBreak, e, own, 0, a, b, {}, nullptr, 0}); return; }
        if (e->tag == "img" || e->field()) { out.push_back(picture(e, own)); return; }
        for (Element* k : e->kids) gather(k, own, out);
    }

    // A picture or a form field, as big as its style or its file says. A field that does not say is
    // half a letter's height wide for each character it is meant for and two more (the console's browser
    // does this), and as tall as its lines of text and a frame.
    Atom picture(Element* e, const Style& own) {
        const Image* im = e->tag == "img" && e->has("src") ? pictures_.get(resolve(doc_.path, e->value("src"))) : nullptr;
        float w = own.has_w ? own.width : im ? (float)im->w : 0;
        float h = own.has_h ? own.height : im ? (float)im->h : 0;
        if (e->field()) {
            const bool area = e->tag == "textarea";
            auto says = [e](const char* name, int otherwise) { const int n = std::atoi(e->value(name).c_str()); return n > 0 ? n : otherwise; };
            float above, below;
            metrics(own, above, below);
            // A text area is measured without the two characters, and its lines are tighter.
            if (!own.has_w) w = area ? says("cols", 20) * own.size / 2 + 6 : (says("size", 20) + 2) * own.size / 2;
            if (!own.has_h) h = says("rows", area ? 2 : 1) * (area ? area_line(own) : std::floor(above + below)) + 6;
            // The size a style gives a line to type in is of what is inside its two-pixel frame.
            if (!area) { if (own.has_w) w += 4; if (own.has_h) h += 4; }
            // A line to type in stands on its text's baseline, as the text around it does.
            if (!area) {
                const float base = std::floor((h - above - below) / 2 + above);
                return {Atom::kPicture, e, own, w, base, h - base, {}, nullptr, h};
            }
        }
        if (im && own.has_w && !own.has_h) h = w * im->h / std::max(im->w, 1);
        if (im && own.has_h && !own.has_w) w = h * im->w / std::max(im->h, 1);
        // A text area set to the middle takes of the line what it covers there, not all of it above.
        if (e->tag == "textarea" && own.valign == 1) {
            const float up = std::floor(h / 2 + own.size / 4);
            return {Atom::kPicture, e, own, w, up, h - up, {}, im, h};
        }
        return {Atom::kPicture, e, own, w, h, 0, {}, im, h};
    }

    static float area_line(const Style& s) { return std::floor(s.size * 1.3f); }

    // Lays atoms into lines from (x, y) within width w; returns the height used.
    float lines(Element* owner, const Style& s, std::vector<Atom>& a, float x, float y, float w, Layer& layer) {
        while (!a.empty() && a.back().kind == Atom::kSpace) a.pop_back();
        if (a.empty()) return 0;
        float strut_a, strut_b;
        metrics(s, strut_a, strut_b);
        float cy = y;
        size_t i = 0;
        bool first = true;
        while (i < a.size()) {
            while (i < a.size() && a[i].kind == Atom::kSpace) i++;
            size_t j = i, last = i;
            float width = first ? s.indent : 0, used = width;
            while (j < a.size() && a[j].kind != Atom::kBreak) {
                if (a[j].kind != Atom::kSpace && width + a[j].w > w + 0.5f && used > (first ? s.indent : 0)) break;
                width += a[j].w;
                j++;
                if (a[j - 1].kind != Atom::kSpace) { used = width; last = j; }
            }
            float above = strut_a, below = strut_b;
            // A line of smaller words only is no taller than they are, not padded to its block's font.
            bool small = false, full = false;
            for (size_t k = i; k < last; k++)
                if (a[k].kind == Atom::kWord) (a[k].st.size < s.size ? small : full) = true;
            if (small && !full) above = below = 0;
            for (size_t k = i; k < last; k++) {
                above = std::max(above, a[k].above);
                below = std::max(below, a[k].below);
            }
            const float base = cy + above;
            float cx = x + (first ? s.indent : 0) + (s.align == 1 ? std::floor((w - used) / 2) : s.align == 2 ? w - used : 0);
            for (size_t k = i; k < last; k++) {
                Atom& t = a[k];
                if (t.kind == Atom::kPicture) {
                    float top = base - t.above;
                    if (t.st.valign == 0) top = cy;
                    else if (t.st.valign == 1) top = base - t.h / 2 - t.st.size / 4;
                    behind(t.e, t.st, cx, top, t.w, t.h, layer);
                    if (t.image && t.st.visible) {
                        Cmd c;
                        c.kind = Cmd::kPicture; c.e = t.e; c.image = t.image;
                        c.x = c.ox = std::floor(cx); c.y = c.oy = std::floor(top); c.w = c.sw = t.w; c.h = c.sh = t.h;
                        layer.cmds.push_back(c);
                    }
                    if (t.e->field() && t.st.visible) input(t.e, t.st, cx, top, t.w, t.h, layer);
                } else {
                    Cmd box;
                    box.e = t.e; box.x = cx; box.y = base - t.above; box.w = t.w; box.h = t.above + t.below; box.visible = t.st.visible;
                    layer.cmds.push_back(box);
                    if (t.kind == Atom::kWord && t.st.visible) text(t.e, t.st, t.chars, cx, base, layer);
                }
                cx += t.w;
            }
            cy += above + below;
            first = false;
            i = j < a.size() && a[j].kind == Atom::kBreak ? j + 1 : std::max(last, i + 1);
        }
        (void)owner;
        return cy - y;
    }

    void text(Element* e, const Style& s, const std::vector<u32>& chars, float x, float base, Layer& layer) {
        Font& f = font(s);
        float pen = x;
        for (u32 cp : chars) {
            const int g = f.glyph(cp == 0xA0 ? ' ' : cp);
            const Font::Bitmap& b = f.render(g, s.size);
            if (!b.a.empty()) {
                Cmd c;
                c.kind = Cmd::kGlyph; c.e = e; c.glyph = &b; c.color = s.color << 8 | 255;
                c.x = std::floor(pen + 0.5f) + b.left; c.y = std::floor(base + 0.5f) - b.top; c.w = (float)b.w + 1; c.h = (float)b.h;
                c.repeat_x = s.bold;                  // thickened: the console's fonts have no bold of their own
                layer.cmds.push_back(c);
            }
            pen += step_of(f, g, s.size);                     // bold is no wider
        }
    }

    // A field: white unless its style says otherwise, with what is in it, a password's characters as
    // stars. A line stands in the middle of its field; a text area fills from the top.
    void input(Element* e, const Style& own, float x, float y, float w, float h, Layer& layer) {
        Style s = own;
        const bool area = e->tag == "textarea";
        const std::string type = lower(e->value("type"));
        // What is typed in a line is set like the text around it; only a text area is in fixed pitch.
        if (area) s.gothic = own.fixed;
        if (!s.back) {
            Cmd c;
            c.kind = Cmd::kFill; c.e = e; c.x = std::floor(x); c.y = std::floor(y); c.w = w; c.h = h; c.color = 0xFFFFFFFF;
            layer.cmds.push_back(c);
        }
        std::vector<u32> chars = utf8_chars(e->typed());
        if (type == "password") std::fill(chars.begin(), chars.end(), (u32)'*');
        float a, b;
        metrics(s, a, b);
        float base = area ? y + 3 + a : y + (h - a - b) / 2 + a;
        for (size_t i = 0; i < chars.size() && base < y + h;) {
            size_t n = 0;
            float len = 0;
            for (; i + n < chars.size() && chars[i + n] != '\n'; n++) {
                const float next = len + advance(s, chars[i + n]);
                if (n && next > w - 6) break;
                len = next;
            }
            const std::vector<u32> line(chars.begin() + i, chars.begin() + i + n);
            text(e, s, line, s.align == 1 ? x + std::floor((w - len) / 2) : x + 3, base, layer);
            i += n + (i + n < chars.size() && chars[i + n] == '\n' ? 1 : 0);
            if (!area) break;
            base += area_line(s);
        }
    }

    // --- blocks --------------------------------------------------------------------------------
    struct Placed { Element* e; Style st; float x, y; };

    // What is inside e, from (x, y) in a width of w. Returns its height; placed elements are collected.
    float content(Element* e, const Style& s, float x, float y, float w, Layer& layer, std::vector<Placed>& placed) {
        std::vector<Atom> run;
        float cy = y;
        bool after_paragraph = false;
        auto flush = [&] {
            if (!run.empty()) cy += lines(e, s, run, x, cy, w, layer);
            run.clear();
        };
        std::function<void(Element*, const Style&)> walk = [&](Element* k, const Style& outer) {
            if (k->tag.empty()) {
                if (k->text.find_first_not_of(" \t\r\n") != std::string::npos) after_paragraph = false;
                gather(k, outer, run);
                return;
            }
            if (k->tag == "script" || k->tag == "style" || k->tag == "title" || k->tag == "head" || k->tag == "meta" || k->tag == "link") return;
            const Style st = style(k, outer);
            if (st.placed) { placed.push_back({k, st, x, cy}); return; }
            if (blockish(k)) {
                flush();
                // Two paragraphs are a blank line apart. (A first or last one is left as close as it was.)
                const bool paragraph = k->tag == "p";
                if (paragraph && after_paragraph) cy += st.size;
                after_paragraph = paragraph;
                cy += block(k, st, x, cy, w, layer, placed);
                // A form with no paragraph of its own leaves a line's room under it (the network name's page).
                if (k->tag == "form" && std::none_of(k->kids.begin(), k->kids.end(), [](Element* g) { return g->tag == "p"; }))
                    cy += std::floor(st.size * 1.25f);
                return;
            }
            if (k->tag == "img" || k->tag == "br" || k->field()) { gather(k, outer, run); return; }
            // A link, a span: its contents flow with the rest; a block inside breaks the line.
            for (Element* g : k->kids) walk(g, st);
        };
        for (Element* k : e->kids) walk(k, s);
        flush();
        return cy - y;
    }

    float block(Element* e, const Style& s, float x, float y, float w, Layer& layer, std::vector<Placed>& placed) {
        if (e->tag == "table") return table(e, s, x, y, w, layer, placed);
        const float mx = x + s.margin[3], my = y + s.margin[0];
        const float bw = s.has_w ? s.width : std::max(0.f, w - s.margin[1] - s.margin[3]);
        // The background goes under what is inside, whose height may be needed for it.
        Layer inner;
        std::vector<Placed> mine;
        const float used = content(e, s, mx + s.padding[3], my + s.padding[0], bw - s.padding[1] - s.padding[3], inner, mine);
        const float h = s.has_h ? s.height : used + s.padding[0] + s.padding[2];
        behind(e, s, mx, my, bw, h, layer);
        append(layer, inner);
        placed.insert(placed.end(), mine.begin(), mine.end());
        return s.margin[0] + h + s.margin[2];
    }

    static void append(Layer& to, Layer& from) {
        to.cmds.insert(to.cmds.end(), from.cmds.begin(), from.cmds.end());
        for (auto& l : from.over) to.over.push_back(std::move(l));
    }

    // --- tables ----------------------------------------------------------------------------------
    struct Cell { Element* e; Style st; int row, col, rows, cols; };

    float table(Element* e, const Style& s, float x, float y, float w, Layer& layer, std::vector<Placed>& placed) {
        std::vector<std::pair<Element*, Style>> rows;
        std::function<void(Element*, const Style&)> find = [&](Element* k, const Style& outer) {
            for (Element* c : k->kids) {
                if (c->tag == "tr") rows.push_back({c, style(c, outer)});
                else if (c->tag == "tbody" || c->tag == "thead" || c->tag == "tfoot") find(c, style(c, outer));
            }
        };
        find(e, s);
        std::vector<Cell> cells;
        std::vector<std::vector<bool>> taken(rows.size());
        int ncols = 0;
        for (size_t r = 0; r < rows.size(); r++) {
            int col = 0;
            for (Element* c : rows[r].first->kids) {
                if (c->tag != "td" && c->tag != "th") continue;
                while (col < (int)taken[r].size() && taken[r][col]) col++;
                const int cs = std::max(1, std::atoi(c->value("colspan").c_str())), rs = std::max(1, std::atoi(c->value("rowspan").c_str()));
                cells.push_back({c, style(c, rows[r].second), (int)r, col, std::min(rs, (int)(rows.size() - r)), cs});
                for (int i = 0; i < cells.back().rows; i++) {
                    if ((int)taken[r + i].size() < col + cs) taken[r + i].resize(col + cs);
                    for (int j = 0; j < cs; j++) taken[r + i][col + j] = true;
                }
                col += cs;
                ncols = std::max(ncols, col);
            }
        }
        // Widths: as the cells say; the rest shares what the table has left.
        std::vector<float> cw(ncols, -1);
        for (const Cell& c : cells) if (c.cols == 1 && c.st.has_w) cw[c.col] = std::max(cw[c.col], c.st.width);
        float given = 0;
        int open = 0;
        for (float v : cw) { if (v >= 0) given += v; else open++; }
        const float tw = s.has_w ? s.width : open ? w : given;
        for (float& v : cw) if (v < 0) v = std::max(0.f, (tw - given) / open);
        if (!open && given > 0 && given < tw) for (float& v : cw) v *= tw / given;
        auto span_w = [&](const Cell& c) { float v = 0; for (int i = c.col; i < c.col + c.cols && i < ncols; i++) v += cw[i]; return v; };
        // Heights: as the cells say, or as tall as what is in them.
        std::vector<float> rh(rows.size(), 0);
        for (size_t r = 0; r < rows.size(); r++) if (rows[r].second.has_h) rh[r] = rows[r].second.height;
        std::vector<float> need(cells.size(), 0);
        for (size_t i = 0; i < cells.size(); i++) {
            const Cell& c = cells[i];
            Layer scratch;
            std::vector<Placed> none;
            need[i] = content(c.e, c.st, 0, 0, span_w(c) - c.st.padding[1] - c.st.padding[3], scratch, none) + c.st.padding[0] + c.st.padding[2];
            if (c.rows == 1) rh[c.row] = std::max(rh[c.row], std::max(need[i], c.st.has_h ? c.st.height : 0));
        }
        for (size_t i = 0; i < cells.size(); i++) {
            const Cell& c = cells[i];
            if (c.rows == 1) continue;
            float have = 0;
            for (int k = 0; k < c.rows; k++) have += rh[c.row + k];
            const float want = std::max(need[i], c.st.has_h ? c.st.height : 0);
            if (want > have) rh[c.row + c.rows - 1] += want - have;
        }
        float total = 0;
        for (float v : rh) total += v;
        if (s.has_h && s.height > total && total > 0) { for (float& v : rh) v *= s.height / total; total = s.height; }
        float total_w = 0;
        for (float v : cw) total_w += v;
        const std::string align = lower(e->value("align"));
        const float tx = x + s.margin[3] + (align == "center" ? std::floor((w - total_w) / 2) : align == "right" ? w - total_w : 0), ty = y + s.margin[0];
        behind(e, s, tx, ty, std::max(total_w, tw), total, layer);
        std::vector<float> rx(ncols + 1, tx), ry(rows.size() + 1, ty);
        for (int i = 0; i < ncols; i++) rx[i + 1] = rx[i] + cw[i];
        for (size_t i = 0; i < rows.size(); i++) ry[i + 1] = ry[i] + rh[i];
        for (size_t i = 0; i < cells.size(); i++) {
            const Cell& c = cells[i];
            const float left = rx[c.col], top = ry[c.row], cwid = span_w(c), chei = ry[c.row + c.rows] - top;
            behind(c.e, c.st, left, top, cwid, chei, layer);
            const int va = c.st.valign >= 0 ? c.st.valign : rows[c.row].second.valign >= 0 ? rows[c.row].second.valign : 1;
            const float off = va == 0 ? 0 : std::floor((chei - need[i]) * (va == 1 ? 0.5f : 1.f));
            content(c.e, c.st, left + c.st.padding[3], top + off + c.st.padding[0], cwid - c.st.padding[1] - c.st.padding[3], layer, placed);
        }
        return s.margin[0] + total + s.margin[2];
    }

    // --- placed elements -----------------------------------------------------------------------
    // Positions count from the placed element around, or from the page.
    void place(const Placed& p, float bx, float by, Layer& into) {
        Layer* layer = into.add(p.st.z);
        const float x = p.st.has_left ? bx + p.st.left + p.st.margin[3] : p.x, y = p.st.has_top ? by + p.st.top + p.st.margin[0] : p.y;
        float w = p.st.has_w ? p.st.width : -1;
        std::vector<Placed> inside;
        Style s = p.st;
        s.placed = false;
        s.margin[0] = s.margin[1] = s.margin[2] = s.margin[3] = 0;
        if (w < 0) {                                  // as wide as what is in it
            Layer scratch;
            std::vector<Placed> none;
            content(p.e, s, 0, 0, kWidth, scratch, none);
            float right = 0;
            for (const Cmd& c : scratch.cmds) right = std::max(right, c.x + c.w);
            w = right;
        }
        if (p.e->tag == "table") table(p.e, s, x, y, w, *layer, inside);
        else if (p.e->tag == "img" || p.e->field()) {
            const Atom a = picture(p.e, s);
            behind(p.e, s, x, y, a.w, a.h, *layer);
            if (a.image && s.visible) {
                Cmd c;
                c.kind = Cmd::kPicture; c.e = p.e; c.image = a.image;
                c.x = c.ox = std::floor(x); c.y = c.oy = std::floor(y); c.w = c.sw = a.w; c.h = c.sh = a.h;
                layer->cmds.push_back(c);
            }
            if (p.e->field() && s.visible) input(p.e, s, x, y, a.w, a.h, *layer);
        } else {
            Layer inner;
            const float used = content(p.e, s, x + s.padding[3], y + s.padding[0], std::max(0.f, w - s.padding[1] - s.padding[3]), inner, inside);
            behind(p.e, s, x, y, w, s.has_h ? s.height : used + s.padding[0] + s.padding[2], *layer);
            append(*layer, inner);
        }
        for (const Placed& q : inside) place(q, x, y, *layer);
    }

    // --- painting ----------------------------------------------------------------------------------
    // What the layers paint, in order.
    static void flatten(const Layer& l, std::vector<Cmd>& out) {
        out.insert(out.end(), l.cmds.begin(), l.cmds.end());
        std::vector<const Layer*> over;
        for (const auto& o : l.over) over.push_back(o.get());
        std::stable_sort(over.begin(), over.end(), [](const Layer* a, const Layer* b) { return a->z < b->z; });
        for (const Layer* o : over) flatten(*o, out);
    }

    Area run(Image& page, std::vector<Cmd>& was, std::vector<Hit>& hits, int height) {
        Style root;
        Element* body = doc_.body;
        Style outer = root;
        if (body->parent) outer = style(body->parent, root);
        const Style s = style(body, outer);
        Layer top;
        // The body's background covers the whole page.
        behind(body, s, 0, 0, kWidth, (float)height, top);
        std::vector<Placed> placed;
        content(body, s, s.margin[3], s.margin[0], kWidth - s.margin[1] - s.margin[3], top, placed);
        for (const Placed& p : placed) place(p, 0, 0, top);
        std::vector<Cmd> now;
        flatten(top, now);
        hits.clear();
        for (const Cmd& c : now) if (c.kind == Cmd::kBox && c.visible && c.e) hits.push_back({c.e, c.x, c.y, c.w, c.h});

        Area dirty;
        if (page.w != kWidth || page.h != height || was.empty()) {
            page.w = kWidth; page.h = height;
            page.rgba.assign((size_t)kWidth * height * 4, 255);
            dirty = {0, 0, kWidth, height};
        } else dirty = differs(was, now, page);
        if (!dirty.empty()) {
            for (int y = dirty.y0; y < dirty.y1; y++) std::memset(&page.rgba[((size_t)y * page.w + dirty.x0) * 4], 255, (size_t)(dirty.x1 - dirty.x0) * 4);
            for (const Cmd& c : now) paint(c, page, dirty);
        }
        was = std::move(now);
        return dirty;
    }

private:
    Document& doc_;
    const Fonts& fonts_;
    Pictures& pictures_;
};

}  // namespace

Area render(Document& doc, const Fonts& fonts, Pictures& pictures, Image& page, std::vector<Cmd>& was, std::vector<Hit>& hits, int height) {
    return Renderer(doc, fonts, pictures).run(page, was, hits, height);
}

}  // namespace web
}  // namespace mnw
