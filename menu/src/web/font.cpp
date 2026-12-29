#include "font.h"

#include <algorithm>
#include <cmath>

namespace mnw {

Font::Font(std::shared_ptr<const Bytes> file, int index) : file_(std::move(file)), d_(View(*file_)) {
    if (d_.tag(0, "ttcf")) {
        if (index < 0 || (u32)index >= d_.r32(8)) throw Error("no such font in the collection");
        base_ = d_.r32(12 + 4 * (size_t)index);
    }
    const View head = table("head"), hhea = table("hhea"), maxp = table("maxp"), cmap = table("cmap");
    units = head.r16(18);
    long_loca_ = head.rs16(50);
    ascent = hhea.rs16(4); descent = hhea.rs16(6); line_gap = hhea.rs16(8);
    metrics_ = hhea.r16(34);
    glyphs_ = maxp.r16(4);
    glyf_ = table("glyf"); loca_ = table("loca"); hmtx_ = table("hmtx");
    // The Unicode map: all of it (format 12) if there is one, else the basic plane (format 4).
    for (int want : {12, 4})
        for (int i = 0; i < cmap.r16(2) && !cmap_.p; i++) {
            const View t = cmap.from(cmap.r32(4 + i * 8 + 4));
            if (t.r16(0) == want && (cmap.r16(4 + i * 8) == 3 || cmap.r16(4 + i * 8) == 0)) cmap_ = t;
        }
    if (!cmap_.p || units <= 0 || metrics_ <= 0) throw Error("unusable font");
}

View Font::table(const char* tag) const {
    for (u32 i = 0, n = d_.r16(base_ + 4); i < n; i++) {
        const size_t e = base_ + 12 + 16 * (size_t)i;
        if (d_.tag(e, tag)) return d_.sub(d_.r32(e + 8), d_.r32(e + 12));
    }
    throw Error(std::string("the font has no ") + tag);
}

int Font::glyph(u32 cp) const {
    if (cmap_.r16(0) == 12) {
        u32 lo = 0, hi = cmap_.r32(12);
        while (lo < hi) {
            const u32 mid = (lo + hi) / 2;
            const size_t e = 16 + 12 * (size_t)mid;
            if (cp < cmap_.r32(e)) hi = mid;
            else if (cp > cmap_.r32(e + 4)) lo = mid + 1;
            else return (int)(cmap_.r32(e + 8) + cp - cmap_.r32(e));
        }
        return 0;
    }
    if (cp > 0xFFFF) return 0;
    const u32 segs = cmap_.r16(6) / 2;
    for (u32 i = 0; i < segs; i++) {
        if (cp > cmap_.r16(14 + 2 * i)) continue;
        const size_t start = 16 + 2 * segs + 2 * i, delta = start + 2 * segs, range = delta + 2 * segs;
        if (cp < cmap_.r16(start)) return 0;
        const u32 r = cmap_.r16(range);
        if (!r) return (int)((cp + cmap_.r16(delta)) & 0xFFFF);
        const u32 g = cmap_.r16(range + r + 2 * (cp - cmap_.r16(start)));
        return g ? (int)((g + cmap_.r16(delta)) & 0xFFFF) : 0;
    }
    return 0;
}

int Font::advance(int g) const { return hmtx_.r16(4 * (size_t)std::min(g, metrics_ - 1)); }

// The contours of a glyph, as polygons in font units, through the transformation m.
void Font::outline(int g, const float m[6], std::vector<std::vector<Point>>& out, int depth) const {
    if (g < 0 || g >= glyphs_ || depth > 5) return;
    const size_t at = long_loca_ ? loca_.r32(4 * (size_t)g) : 2u * loca_.r16(2 * (size_t)g);
    const size_t end = long_loca_ ? loca_.r32(4 * (size_t)g + 4) : 2u * loca_.r16(2 * (size_t)g + 2);
    if (end <= at) return;                            // nothing to draw: a space
    const View d = glyf_.sub(at, end - at);
    const int contours = d.rs16(0);
    auto map = [&](float x, float y) { return Point{m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]}; };

    if (contours < 0) {                               // made of other glyphs
        size_t p = 10;
        for (;;) {
            const u16 flags = d.r16(p), part = d.r16(p + 2);
            p += 4;
            float dx = 0, dy = 0, a = 1, b = 0, c = 0, e = 1;
            if (flags & 1) { if (flags & 2) { dx = d.rs16(p); dy = d.rs16(p + 2); } p += 4; }
            else { if (flags & 2) { dx = d.rs8(p); dy = d.rs8(p + 1); } p += 2; }
            auto f2 = [&](size_t o) { return d.rs16(o) / 16384.0f; };
            if (flags & 8) { a = e = f2(p); p += 2; }
            else if (flags & 0x40) { a = f2(p); e = f2(p + 2); p += 4; }
            else if (flags & 0x80) { a = f2(p); b = f2(p + 2); c = f2(p + 4); e = f2(p + 6); p += 8; }
            const float inner[6] = {m[0] * a + m[2] * b, m[1] * a + m[3] * b, m[0] * c + m[2] * e, m[1] * c + m[3] * e, m[0] * dx + m[2] * dy + m[4], m[1] * dx + m[3] * dy + m[5]};
            outline(part, inner, out, depth + 1);
            if (!(flags & 0x20)) return;
        }
    }

    std::vector<int> ends(contours);
    for (int i = 0; i < contours; i++) ends[i] = d.r16(10 + 2 * (size_t)i);
    const int n = contours ? ends.back() + 1 : 0;
    size_t p = 10 + 2 * (size_t)contours;
    p += 2 + (size_t)d.r16(p);                        // the hinting instructions
    std::vector<u8> flags(n);
    for (int i = 0; i < n;) {
        const u8 f = d.r8(p++);
        flags[i++] = f;
        if (f & 8) for (int r = d.r8(p++); r > 0 && i < n; r--) flags[i++] = f;
    }
    std::vector<int> xs(n), ys(n);
    for (int i = 0, v = 0; i < n; i++) {
        if (flags[i] & 2) v += flags[i] & 16 ? d.r8(p++) : -(int)d.r8(p++);
        else if (!(flags[i] & 16)) { v += d.rs16(p); p += 2; }
        xs[i] = v;
    }
    for (int i = 0, v = 0; i < n; i++) {
        if (flags[i] & 4) v += flags[i] & 32 ? d.r8(p++) : -(int)d.r8(p++);
        else if (!(flags[i] & 32)) { v += d.rs16(p); p += 2; }
        ys[i] = v;
    }
    for (int c = 0, first = 0; c < contours; first = ends[c] + 1, c++) {
        const int count = ends[c] - first + 1;
        if (count < 2) continue;
        // Points on the curve, and control points; two controls in a row have a point of the curve halfway.
        std::vector<Point> pts;
        std::vector<bool> on;
        for (int i = first; i <= ends[c]; i++) { pts.push_back(map((float)xs[i], (float)ys[i])); on.push_back(flags[i] & 1); }
        size_t start = 0;
        while (start < pts.size() && !on[start]) start++;
        Point from;
        if (start == pts.size()) { from = {(pts[0].x + pts.back().x) / 2, (pts[0].y + pts.back().y) / 2}; start = pts.size() - 1; }
        else from = pts[start];
        std::vector<Point> poly{from};
        Point ctl{};
        bool have = false;
        auto curve = [&](Point to) {
            const Point a = poly.back();
            for (int s = 1; s <= 8; s++) {
                const float t = s / 8.0f, u = 1 - t;
                poly.push_back({u * u * a.x + 2 * u * t * ctl.x + t * t * to.x, u * u * a.y + 2 * u * t * ctl.y + t * t * to.y});
            }
        };
        for (int k = 1; k <= count; k++) {
            const size_t i = (start + (size_t)k) % (size_t)count;
            const Point q = pts[i];
            if (on[i]) { if (have) curve(q); else poly.push_back(q); have = false; }
            else { if (have) curve({(ctl.x + q.x) / 2, (ctl.y + q.y) / 2}); ctl = q; have = true; }
        }
        if (have) curve(from);
        out.push_back(std::move(poly));
    }
}

const Font::Bitmap& Font::render(int g, float px) {
    const u32 key = (u32)g << 12 | (u32)std::lround(px * 4);
    auto found = cache_.find(key);
    if (found != cache_.end()) return found->second;
    Bitmap& b = cache_[key];
    const float s = px / units;
    const float m[6] = {s, 0, 0, -s, 0, 0};           // y down from the baseline
    std::vector<std::vector<Point>> polys;
    outline(g, m, polys, 0);
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const auto& p : polys) for (const Point& q : p) { x0 = std::min(x0, q.x); x1 = std::max(x1, q.x); y0 = std::min(y0, q.y); y1 = std::max(y1, q.y); }
    if (x1 <= x0 || y1 <= y0 || x1 - x0 > 512 || y1 - y0 > 512) return b;
    b.left = (int)std::floor(x0);
    b.top = -(int)std::floor(y0);
    b.w = (int)std::ceil(x1) - b.left;
    b.h = (int)std::ceil(y1) + b.top;
    // Every edge adds, to the pixel it crosses and the ones to its right, the area to its right; the
    // running sum along a row is then how much of each pixel lies inside.
    const int stride = b.w + 2;
    std::vector<float> acc((size_t)stride * (b.h + 1), 0.f);
    auto edge = [&](Point p, Point q) {
        p.x -= b.left; q.x -= b.left; p.y += b.top; q.y += b.top;
        if (p.y == q.y) return;
        const float dir = p.y < q.y ? 1.f : -1.f;
        if (dir < 0) std::swap(p, q);
        const float slope = (q.x - p.x) / (q.y - p.y);
        float x = p.x;
        for (int y = (int)p.y; y < std::min(b.h, (int)std::ceil(q.y)); y++) {
            float* row = &acc[(size_t)y * stride];
            const float dy = std::min(y + 1.0f, q.y) - std::max((float)y, p.y), next = x + slope * dy, d = dy * dir;
            const float a = std::max(0.f, std::min(x, next)), z = std::min((float)b.w, std::max(x, next));
            const int ai = (int)std::floor(a), zi = (int)std::ceil(z);
            if (zi <= ai + 1) {
                const float mid = 0.5f * (x + next) - ai;
                row[ai] += d - d * mid;
                row[ai + 1] += d * mid;
            } else {
                const float inv = 1 / (z - a), af = a - ai, zf = z - zi + 1, first = 0.5f * inv * (1 - af) * (1 - af), last = 0.5f * inv * zf * zf;
                row[ai] += d * first;
                if (zi == ai + 2) row[ai + 1] += d * (1 - first - last);
                else {
                    const float second = inv * (1.5f - af);
                    row[ai + 1] += d * (second - first);
                    for (int xi = ai + 2; xi < zi - 1; xi++) row[xi] += d * inv;
                    row[zi - 1] += d * (1 - (second + (zi - ai - 3) * inv) - last);
                }
                row[zi] += d * last;
            }
            x = next;
        }
    };
    for (const auto& p : polys) for (size_t i = 0; i < p.size(); i++) edge(p[i], p[(i + 1) % p.size()]);
    b.a.resize((size_t)b.w * b.h);
    for (int y = 0; y < b.h; y++) {
        float sum = 0;
        for (int x = 0; x < b.w; x++) {
            sum += acc[(size_t)y * stride + x];
            b.a[(size_t)y * b.w + x] = (u8)std::min(255.f, std::fabs(sum) * 255 + 0.5f);
        }
    }
    return b;
}

}  // namespace mnw
