#include "layout.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>

#include "compress.h"

namespace mnw {

// --- archives ---------------------------------------------------------------------------
Archive::Archive(View d) { parse(d); }
Archive::Archive(Bytes b) : own_(std::make_shared<Bytes>(std::move(b))) { parse(View(*own_)); }
void Archive::parse(View d) {
    if (!d.tag(0, "\x55\xAA\x38\x2D")) throw Error("not an archive");
    size_t root = d.r32(4);
    u32 count = d.r32(root + 8);
    size_t strings = root + (size_t)count * 12;
    std::vector<std::pair<u32, std::string>> dirs = {{count, ""}};
    for (u32 i = 1; i < count; i++) {
        size_t o = root + i * 12;
        while (dirs.size() > 1 && i >= dirs.back().first) dirs.pop_back();
        std::string n = lower(d.str(strings + d.r24(o + 1), 255)), full = n == "." ? dirs.back().second : dirs.back().second + n;
        u32 a = d.r32(o + 4), b = d.r32(o + 8);
        if (d.r8(o)) dirs.push_back({b, n == "." ? full : full + "/"});
        else files.push_back({full, a, b, a <= d.n && b <= d.n - a ? View(d.p + a, b) : View()});
    }
}
Archive::Archive(const Archive& first, const Archive& second) : files(first.files), own_(first.own_), also_(second.own_) {
    for (const File& f : second.files)
        if (!first.find(f.name)) files.push_back(f);
}

const View* Archive::find(const std::string& path) const {
    for (const auto& f : files) if (f.name == path && f.data.p) return &f.data;
    return nullptr;
}

// --- transforms -------------------------------------------------------------------------
Mtx Mtx::operator*(const Mtx& b) const {
    Mtx r;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) {
        r.m[i][j] = j == 3 ? m[i][3] : 0;
        for (int k = 0; k < 3; k++) r.m[i][j] += m[i][k] * b.m[k][j];
    }
    return r;
}
Mtx Mtx::translate(float x, float y) { Mtx r; r.m[0][3] = x; r.m[1][3] = y; return r; }
Mtx Mtx::scale(float x, float y) { Mtx r; r.m[0][0] = x; r.m[1][1] = y; return r; }

namespace {
gfx::TevStage stage(int map, std::array<u8, 4> c, std::array<u8, 4> a, u8 ck = 0, u8 ak = 0) {
    gfx::TevStage t{};
    t.coord = t.map = (u8)map;
    std::copy(c.begin(), c.end(), t.c);
    std::copy(a.begin(), a.end(), t.a);
    t.cclamp = t.aclamp = 1;
    t.ck = ck; t.ak = ak;
    return t;
}
std::vector<std::string> name_list(View s) {
    std::vector<std::string> v;
    for (u32 i = 0, n = s.r16(8); i < n; i++) v.push_back(s.str(12 + s.r32(12 + i * 8)));
    return v;
}
u32 bits(u32 v, int p, int n) { return v >> p & ((1u << n) - 1); }
Tex load_tpl(View v) {
    if (v.n < 0x20 || v.r32(0) != 0x0020AF30 || !v.r32(4)) return nullptr;
    size_t at = v.r32(8), im = v.r32(at), pal = v.r32(at + 4);
    int h = v.r16(im), w = v.r16(im + 2), f = (int)v.r32(im + 4);
    View texels = v.from(v.r32(im + 8));
    if (pal) return gfx::tex_native(f, w, h, texels, (int)v.r32(pal + 4), v.sub(v.r32(pal + 8), v.r16(pal) * 2));
    return gfx::tex_native(f, w, h, texels);
}
}  // namespace

Tex load_picture(const Archive& a, const std::string& name) {
    const View* v = a.find("arc/timg/" + lower(name));
    return v ? load_tpl(*v) : nullptr;
}

// --- reading a layout -------------------------------------------------------------------
void Layout::material(View s, size_t o) {
    Mat m;
    m.name = s.str(o, 20);
    for (int k = 0; k < 4; k++) m.col[k] = 255;
    for (int i = 0; i < 12; i++) m.col[4 + i] = s.rs16(o + 20 + i * 2);
    for (int i = 0; i < 16; i++) m.col[16 + i] = s.r8(o + 44 + i);
    std::fill_n(m.pattern, 8, -1.0f);
    std::fill_n(m.tex, 8, -1);
    u32 r = s.r32(o + 0x3C);
    size_t p = o + 0x40;
    gfx::Material& g = m.g;
    g.ntex = std::min<int>(bits(r, 0, 4), 8);
    for (u32 i = 0; i < bits(r, 0, 4); i++, p += 4) if (i < 8) { m.tex[i] = s.r16(p); g.wrap_s[i] = s.r8(p + 2) & 3; g.wrap_t[i] = s.r8(p + 3) & 3; }
    for (u32 i = 0; i < bits(r, 4, 4); i++, p += 20) { std::array<float, 5> a; for (int k = 0; k < 5; k++) a[k] = s.rf(p + k * 4); m.srt.push_back(a); }
    for (u32 i = 0; i < bits(r, 8, 4); i++, p += 4) {
        int src = s.r8(p + 1), mtx = s.r8(p + 2);
        m.gens.push_back({src >= 4 && src < 12 ? src - 4 : 0, mtx >= 30 && mtx < 60 ? (mtx - 30) / 3 : -1});
    }
    if (bits(r, 25, 1)) { m.reg_color = !s.r8(p); m.reg_alpha = !s.r8(p + 1); p += 4; }
    if (bits(r, 27, 1)) { for (int k = 0; k < 4; k++) m.col[k] = s.r8(p + k); p += 4; }
    if (bits(r, 12, 1)) { for (int k = 0; k < 4; k++) g.swap[k] = s.r8(p + k); p += 4; }
    p += bits(r, 13, 2) * 20 + bits(r, 15, 3) * 4;  // indirect texturing is not supported: drawn undistorted
    for (u32 i = 0; i < bits(r, 18, 5); i++, p += 16) {
        u32 b[16];
        for (int k = 0; k < 16; k++) b[k] = s.r8(p + k);
        gfx::TevStage t{};
        t.coord = b[0]; t.chan = b[1]; t.map = b[3] & 1 ? 0xFF : b[2]; t.ras_swap = bits(b[3], 1, 2); t.tex_swap = bits(b[3], 3, 2);
        for (int k = 0; k < 4; k++) { t.c[k] = b[4 + k / 2] >> (k % 2 * 4) & 15; t.a[k] = b[8 + k / 2] >> (k % 2 * 4) & 15; }
        t.cop = b[6] & 15; t.cbias = bits(b[6], 4, 2); t.cscale = bits(b[6], 6, 2); t.cclamp = b[7] & 1; t.cout = bits(b[7], 1, 2); t.ck = bits(b[7], 3, 5);
        t.aop = b[10] & 15; t.abias = bits(b[10], 4, 2); t.ascale = bits(b[10], 6, 2); t.aclamp = b[11] & 1; t.aout = bits(b[11], 1, 2); t.ak = bits(b[11], 3, 5);
        m.stages.push_back(t);
    }
    if (bits(r, 23, 1)) { g.comp0 = s.r8(p) & 7; g.comp1 = (s.r8(p) >> 4) & 7; g.aop = s.r8(p + 1) & 3;      /* the console looks at no other bits, and some layouts have rubbish there */ g.ref0 = s.r8(p + 2); g.ref1 = s.r8(p + 3); p += 4; }
    if (bits(r, 24, 1)) { g.blend = s.r8(p); g.src = s.r8(p + 1); g.dst = s.r8(p + 2); g.lop = s.r8(p + 3); }
    if (m.stages.empty()) {                       // the format's standard set-up: blend between two registers by the texture, times vertex colour
        if (!g.ntex) m.stages.push_back(stage(0xFF, {15, 4, 10, 15}, {7, 2, 5, 7}));
        else {
            m.stages.push_back(stage(0, {8, 15, 15, 15}, {4, 7, 7, 7}));
            for (int i = 1; i < g.ntex; i++) {    // further textures are mixed in by the fourth constant
                u8 k = (u8)(16 + 3 + (i - 1) * 4);
                m.stages.push_back(stage(i, {8, 0, 14, 15}, {4, 0, 6, 7}, k, k));
            }
            m.stages.push_back(stage(0xFF, {2, 4, 0, 15}, {1, 2, 0, 7}));
            m.stages.push_back(stage(0xFF, {15, 0, 10, 15}, {7, 0, 5, 7}));
        }
    }
    mats_.push_back(std::move(m));
}


void Layout::pane(View s, const std::string& tag, Pane& q) {
    q.name = s.str(12, 16);
    q.flags = s.r8(8); q.origin = s.r8(9);
    if (tag == "bnd1") q.kind = Pane::kBound;
    q.vis = q.flags & 1;
    for (int i = 0; i < 10; i++) q.srt[i] = s.rf(0x24 + i * 4);
    std::fill_n(q.vc, 16, 255.0f);
    q.vc[16] = s.r8(10);
    const size_t e = 0x4C;
    auto colors = [&](size_t o) { for (int i = 0; i < 16; i++) q.vc[i] = s.r8(o + i); };
    auto uvs = [&](size_t o, u32 n) { for (u32 i = 0; i < n && i < 8; i++, o += 32) { std::array<float, 8> a; for (int k = 0; k < 8; k++) a[k] = s.rf(o + k * 4); q.uv.push_back(a); } };
    if (tag == "pic1") { q.kind = Pane::kPicture; colors(e); q.mat = s.r16(e + 16); uvs(e + 20, s.r8(e + 18)); }
    else if (tag == "txt1") {
        q.kind = Pane::kText;
        u32 len = s.r16(e + 2), at = s.r32(e + 12);
        for (u32 i = 0; at && i + 1 < len; i += 2) { u16 c = s.r16(at + i); if (!c) break; q.text.push_back(c); }
        q.mat = s.r16(e + 4); q.font = s.r16(e + 6); q.align = s.r8(e + 8); q.line_align = s.r8(e + 9);
        q.ctop = s.r32(e + 16); q.cbottom = s.r32(e + 20);
        for (int i = 0; i < 16; i++) q.vc[i] = (u8)((i < 8 ? q.ctop : q.cbottom) >> (24 - 8 * (i % 4)));
        q.fw = s.rf(e + 24); q.fh = s.rf(e + 28); q.char_space = s.rf(e + 32); q.line_space = s.rf(e + 36);
    } else if (tag == "wnd1") {
        q.kind = Pane::kWindow;
        for (int i = 0; i < 4; i++) q.infl[i] = s.rf(e + i * 4);
        u32 n = s.r8(e + 16), c = s.r32(e + 20), f = s.r32(e + 24);
        colors(c); q.mat = s.r16(c + 16); uvs(c + 20, s.r8(c + 18));
        for (u32 i = 0; i < n; i++) { u32 o = s.r32(f + i * 4); q.frames.push_back({s.r16(o), s.r8(o + 2)}); }
    }
}


void Layout::parse(View d) {
    size_t p = d.r16(12);
    std::vector<int> open;
    int last = -1;
    for (u32 i = 0, n = d.r16(14); i < n; i++) {
        std::string tag = d.str(p, 4);
        View s = d.sub(p, d.r32(p + 4));
        if (s.n < 8) throw Error("bad layout section");
        p += s.n;
        if (tag == "lyt1") { width = s.rf(12); height = s.rf(16); }
        else if (tag == "txl1") tex_names_ = name_list(s);
        else if (tag == "fnl1") font_names_ = name_list(s);
        else if (tag == "mat1") for (u32 k = 0, c = s.r16(8); k < c; k++) material(s, s.r32(12 + k * 4));
        else if (tag == "pan1" || tag == "pic1" || tag == "txt1" || tag == "wnd1" || tag == "bnd1") {
            Pane q;
            pane(s, tag, q);
            if (q.mat >= (int)mats_.size()) throw Error("layout refers to a missing material");
            last = (int)panes.size();
            q.parent = open.empty() ? -1 : open.back();
            (open.empty() ? roots_ : panes[open.back()].kids).push_back(last);
            panes.push_back(std::move(q));
        } else if (tag == "pas1") { if (last < 0) throw Error("bad layout tree"); open.push_back(last); }
        else if (tag == "pae1") { if (open.empty()) throw Error("bad layout tree"); last = open.back(); open.pop_back(); }
        else if (tag == "grp1") { std::vector<std::string> v; for (u32 k = 0; k < s.r16(24); k++) v.push_back(s.str(28 + k * 16, 16)); groups_.push_back({s.str(8, 16), v}); }
    }
}

int Layout::texture(const std::string& name) {        // index in this layout's list, loading it if it is new
    for (size_t i = 0; i < tex_names_.size(); i++) if (tex_names_[i] == name) { if (tex_.size() <= i) tex_.resize(i + 1); if (tex_[i]) return (int)i; }
    size_t i = std::find(tex_names_.begin(), tex_names_.end(), name) - tex_names_.begin();
    if (i == tex_names_.size()) tex_names_.push_back(name);
    if (tex_.size() <= i) tex_.resize(i + 1);
    if (const View* v = arc_->find("arc/timg/" + lower(name))) tex_[i] = load_tpl(*v);
    return (int)i;
}

Layout::Layout(Arc arc, const std::string& name, const FontSource& fonts) : arc_(std::move(arc)), name_(lower(name)) {
    const View* lyt = arc_->find("arc/blyt/" + name_ + ".brlyt");
    if (!lyt || !lyt->tag(0, "RLYT")) throw Error("no layout " + name);
    parse(*lyt);
    for (const std::string& n : std::vector<std::string>(tex_names_)) texture(n);
    for (const std::string& n : font_names_) fonts_.push_back(fonts ? fonts(n) : nullptr);
}

Pane* Layout::pane(const std::string& n) { for (Pane& q : panes) if (q.name == n) return &q; return nullptr; }
Pane& Layout::at(const std::string& n) { if (Pane* q = pane(n)) return *q; throw Error("no pane " + n + " in " + name_); }
const std::vector<std::string>* Layout::group(const std::string& n) const { for (const auto& g : groups_) if (g.first == n) return &g.second; return nullptr; }

std::vector<std::string> Layout::anim_files() const {
    std::vector<std::string> v;
    const std::string pre = "arc/anim/" + name_;
    for (const auto& f : arc_->files) if (!f.name.compare(0, pre.size(), pre) && ends_with(f.name, ".brlan") && f.data.tag(0, "RLAN")) v.push_back(f.name.substr(9, f.name.size() - 15));
    return v;
}
const Anim* Layout::anim(const std::string& file, const std::string& grp) {
    if (grp.empty()) return anim_only(file, {});
    const std::vector<std::string>* g = group(grp);
    return g ? anim_only(file, *g) : nullptr;
}
const Anim* Layout::anim_only(const std::string& file, const std::vector<std::string>& only) { return bind(file, only, {}); }
const Anim* Layout::anim_as(const std::string& file, const std::vector<std::pair<std::string, std::string>>& as) { return bind(file, {}, as); }
const Anim* Layout::bind(const std::string& file, const std::vector<std::string>& only, const std::vector<std::pair<std::string, std::string>>& as) {
    std::string key = lower(file);
    for (const std::string& p : only) key += "|" + p;
    for (const auto& r : as) key += "|" + r.first + ">" + r.second;
    auto have = anims_.find(key);
    if (have != anims_.end()) return have->second.get();
    const View* v = arc_->find("arc/anim/" + lower(file) + ".brlan");
    if (!v || !v->tag(0, "RLAN")) return nullptr;
    auto allowed = [&](const Pane& q) { return only.empty() || std::find(only.begin(), only.end(), q.name) != only.end(); };
    std::unique_ptr<Anim> a(new Anim);
    View d = *v;
    size_t p = d.r16(12);
    for (u32 i = 0, n = d.r16(14); i < n; i++) {
        std::string tag = d.str(p, 4);
        View s = d.sub(p, d.r32(p + 4));
        if (s.n < 8) throw Error("bad animation section");
        p += s.n;
        if (tag != "pai1") continue;
        a->frames = s.r16(8); a->loop = s.r8(10) != 0;
        for (u32 f = 0, k = s.r16(12); f < k; f++) a->tex_.push_back(texture(s.str(20 + s.r32(20 + f * 4))));
        size_t co = s.r32(16);
        for (u32 k = 0, m = s.r16(14); k < m; k++) {
            size_t o = s.r32(co + k * 4);
            std::string target = s.str(o, 20);
            if (!as.empty()) {
                const auto r = std::find_if(as.begin(), as.end(), [&](const std::pair<std::string, std::string>& n) { return n.first == target; });
                if (r == as.end()) continue;
                target = r->second;
            }
            Pane* pn = nullptr;
            Mat* mt = nullptr;
            if (s.r8(o + 21) == 1) {                  // a material counts as part of a group if a pane in the group uses it
                for (size_t x = 0; x < mats_.size(); x++) if (mats_[x].name == target) for (const Pane& q : panes) {
                    bool uses = q.mat == (int)x;
                    for (const auto& f : q.frames) uses = uses || f.first == (int)x;
                    if (uses && allowed(q)) mt = &mats_[x];
                }
            } else for (Pane& x : panes) if (x.name == target && allowed(x)) pn = &x;
            if (!pn && !mt) continue;
            for (u32 t = 0; t < s.r8(o + 20); t++) {
                size_t io = o + s.r32(o + 24 + t * 4);
                std::string kind = s.str(io + 2, 2);
                for (u32 q = 0; q < s.r8(io + 4); q++) {
                    size_t to = io + s.r32(io + 8 + q * 4), ko = to + s.r32(to + 8);
                    u32 id = s.r8(to), prop = s.r8(to + 1), keys = s.r16(to + 4);
                    Anim::Track tr{nullptr, s.r8(to + 2), {}, false};
                    if (pn && kind == "PA" && prop < 10) tr.dst = &pn->srt[prop];
                    else if (pn && kind == "VI") tr.dst = &pn->vis;
                    else if (pn && kind == "VC" && prop < 17) {
                        tr.dst = &pn->vc[prop];
                        if (prop < 16 && pn->kind == Pane::kText) pn->colours_move = true;
                    }
                    else if (mt && kind == "MC" && prop < 32) tr.dst = &mt->col[prop];
                    else if (mt && kind == "TS" && id < mt->srt.size() && prop < 5) tr.dst = &mt->srt[id][prop];
                    else if (mt && kind == "TP" && id < 8) { tr.dst = &mt->pattern[id]; tr.tex = true; }
                    if (!tr.dst || !keys) continue;
                    for (u32 z = 0; z < keys; z++) {
                        if (tr.curve == 1) { tr.k.push_back(s.rf(ko + z * 8)); tr.k.push_back(s.r16(ko + z * 8 + 4)); tr.k.push_back(0); }
                        else for (int y = 0; y < 3; y++) tr.k.push_back(s.rf(ko + z * 12 + y * 4));
                    }
                    a->tracks_.push_back(std::move(tr));
                }
            }
        }
    }
    return (anims_[key] = std::move(a)).get();
}

void Anim::apply(float f) const {
    for (const Track& t : tracks_) {
        const float* k = t.k.data();
        int n = (int)t.k.size() / 3;
        float v;
        if (f <= k[0]) v = k[1];
        else if (f >= k[(n - 1) * 3]) v = k[(n - 1) * 3 + 1];
        else {
            int lo = 0, hi = n - 1;                   // last key at or before f
            while (hi - lo > 1) { int m = (lo + hi) / 2; (k[m * 3] <= f ? lo : hi) = m; }
            const float *a = k + lo * 3, *b = a + 3;
            float d = b[0] - a[0];
            if (t.curve == 1) v = a[1];
            else if (d <= 0) v = b[1];
            else {
                float s = (f - a[0]) / d, s2 = s * s, s3 = s2 * s;
                v = a[1] * (2 * s3 - 3 * s2 + 1) + b[1] * (3 * s2 - 2 * s3) + d * (a[2] * (s3 - 2 * s2 + s) + b[2] * (s3 - s2));
            }
        }
        if (t.tex) { int i = (int)v; v = i >= 0 && i < (int)tex_.size() ? (float)tex_[i] : -1; }
        *t.dst = v;
    }
}

// --- changing a layout ------------------------------------------------------------------
void Layout::set_text(const std::string& name, const std::string& s) {
    Pane& q = at(name);
    q.text.clear();
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        u32 v = n == 3 ? c & 7 : n == 2 ? c & 15 : n == 1 ? c & 31 : c;
        for (i++; n && i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80; n--, i++) v = v << 6 | (s[i] & 63);
        q.text.push_back(v > 0xFFFF ? '?' : (u16)v);
    }
}
std::vector<std::vector<SysFont::Glyph>> Layout::shape(const Pane& q, float& widest) {
    std::vector<std::vector<SysFont::Glyph>> lines(1);
    widest = 0;
    if (q.font < 0 || q.font >= (int)fonts_.size() || !fonts_[q.font]) return lines;
    SysFont& f = *fonts_[q.font];
    float sx = q.fw / f.width;
    for (u16 c : q.text) { if (c == '\n') { lines.emplace_back(); continue; } SysFont::Glyph g; if (c >= 32 && f.glyph(c, g, true)) lines.back().push_back(g); }
    for (const auto& l : lines) { float a = 0; for (const auto& g : l) a += g.advance * sx + q.char_space; if (!l.empty()) widest = std::max(widest, a - q.char_space); }
    return lines;
}
float Layout::text_width(const std::string& name) { float w; shape(at(name), w); return w; }
Mat* Layout::material(const std::string& name) { Pane& q = at(name); return q.mat >= 0 ? &mats_[q.mat] : nullptr; }
void Layout::set_texture(const std::string& name, int slot, const std::string& tpl) {
    if (Mat* m = material(name)) { m->tex[slot] = texture(tpl); m->pattern[slot] = -1; m->g.ntex = std::max(m->g.ntex, slot + 1); }
}
void Layout::set_texture(const std::string& name, int slot, Tex t) {
    Mat* m = material(name);
    if (!m) return;
    std::string key = "*" + name + char('0' + slot);  // a private slot for a texture made at run time
    size_t i = std::find(tex_names_.begin(), tex_names_.end(), key) - tex_names_.begin();
    if (i == tex_names_.size()) { tex_names_.push_back(key); tex_.resize(i + 1); }
    tex_[i] = std::move(t);
    m->tex[slot] = (int)i; m->pattern[slot] = -1;
}

// --- drawing ----------------------------------------------------------------------------
Mtx Layout::local(const Pane& q, const Projection& p) const {
    const float* t = q.srt;
    float sx = t[Pane::SX] * (q.flags & 4 ? p.adjust() : 1), sy = t[Pane::SY];
    Mtx m;                                            // T * Rz * Ry * Rx * S
    if (t[Pane::RX] == 0 && t[Pane::RY] == 0) {
        float r = t[Pane::RZ] * kPi / 180, e = r ? std::cos(r) : 1, f = r ? std::sin(r) : 0;
        m.m[0][0] = e * sx; m.m[0][1] = -f * sy; m.m[1][0] = f * sx; m.m[1][1] = e * sy;
    } else {
        float rx = t[Pane::RX] * kPi / 180, ry = t[Pane::RY] * kPi / 180, rz = t[Pane::RZ] * kPi / 180;
        float a = std::cos(rx), b = std::sin(rx), c = std::cos(ry), d = std::sin(ry), e = std::cos(rz), f = std::sin(rz);
        m.m[0][0] = c * e * sx; m.m[0][1] = (b * d * e - a * f) * sy; m.m[0][2] = a * d * e + b * f;
        m.m[1][0] = c * f * sx; m.m[1][1] = (b * d * f + a * e) * sy; m.m[1][2] = a * d * f - b * e;
        m.m[2][0] = -d * sx; m.m[2][1] = b * c * sy; m.m[2][2] = a * c;
    }
    m.m[0][3] = t[Pane::X]; m.m[1][3] = t[Pane::Y]; m.m[2][3] = t[Pane::Z];
    return m;
}
Mtx Layout::world(const std::string& name, const Projection& p, const Mtx& base) {
    Mtx m;
    for (const Pane* q = &at(name); q; q = q->parent >= 0 ? &panes[q->parent] : nullptr) m = local(*q, p) * m;
    return base * m;
}
bool Layout::hit(const std::string& name, float sx, float sy, const Projection& p, const Mtx& base) {
    const Pane& q = at(name);
    Mtx m = world(name, p, base);
    float x = (sx - p.cx) / p.kx - m.m[0][3], y = (p.cy - sy) / p.ky - m.m[1][3];
    float det = m.m[0][0] * m.m[1][1] - m.m[0][1] * m.m[1][0];
    if (std::fabs(det) < 1e-9f) return false;
    float u = (x * m.m[1][1] - y * m.m[0][1]) / det, v = (y * m.m[0][0] - x * m.m[1][0]) / det;
    float x0 = -q.srt[Pane::W] * (q.origin % 3) * 0.5f, y0 = q.srt[Pane::H] * (q.origin / 3) * 0.5f;
    return u >= x0 && u <= x0 + q.srt[Pane::W] && v <= y0 && v >= y0 - q.srt[Pane::H];
}
void Layout::draw(const Projection& p, const Mtx& base, float alpha) { for (int r : roots_) draw(r, base, alpha, p); }
void Layout::draw_only(const std::string& name, const Projection& p, const Mtx& base, float alpha) {
    const Pane& q = at(name);
    const Mtx parent = q.parent >= 0 ? world(panes[q.parent].name, p, base) : base;
    draw((int)(&q - panes.data()), parent, alpha, p);
}
void Layout::raise(const std::string& name) {
    const Pane& q = at(name);
    const int i = (int)(&q - panes.data());
    std::vector<int>& among = q.parent >= 0 ? panes[q.parent].kids : roots_;
    const auto f = std::find(among.begin(), among.end(), i);
    if (f != among.end()) std::rotate(f, f + 1, among.end());
}

void Layout::draw(int i, const Mtx& parent, float inherited, const Projection& p) {
    Pane& q = panes[i];
    if (q.vis < 0.5f || q.gone) return;
    Mtx m = parent * local(q, p);
    float own = inherited * clamp01(q.vc[16] / 255), w = q.srt[Pane::W], h = q.srt[Pane::H];
    float x0 = -w * (q.origin % 3) * 0.5f, y0 = h * (q.origin / 3) * 0.5f;
    if (q.hook) q.hook(m, own);
    else if (own > 0.002f) {
        if (q.kind == Pane::kPicture) {
            const float x[4] = {x0, x0 + w, x0 + w, x0}, y[4] = {y0, y0, y0 - h, y0 - h};
            quad(mats_[q.mat], m, own, x, y, q.vc, q.uv, p);
        } else if (q.kind == Pane::kText) text(q, m, own, x0, y0, p);
        else if (q.kind == Pane::kWindow) window(q, m, own, x0, y0, p);
    }
    float down = q.flags & 2 ? own : inherited;
    for (int k : q.kids) draw(k, m, down, p);
}

void Layout::quad(Mat& m, const Mtx& w, float alpha, const float x[4], const float y[4], const float vc[16], const std::vector<std::array<float, 8>>& uv, const Projection& p) {
    gfx::Material g = m.g;
    for (int i = 0; i < g.ntex; i++) {
        int t = m.pattern[i] >= 0 ? (int)m.pattern[i] : m.tex[i];
        g.tex[i] = t >= 0 && t < (int)tex_.size() ? tex_[t].get() : nullptr;
        if (!g.tex[i]) return;
    }
    auto lim = [](float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; };
    for (int i = 0; i < 12; i++) g.reg[i / 4][i % 4] = (s16)std::lround(lim(m.col[4 + i], -1024, 1023));
    for (int i = 0; i < 16; i++) g.konst[i / 4][i % 4] = (u8)std::lround(lim(m.col[16 + i], 0, 255));
    g.stage = m.stages.data();
    g.nstage = std::min<int>((int)m.stages.size(), 16);
    g.ncoord = std::min<int>(std::max<size_t>(m.gens.size(), g.ntex ? 1 : 0), gfx::kMaxCoords);

    static const int kOrder[4] = {0, 1, 3, 2};        // file order TL TR BL BR -> around the quad
    gfx::LV v[4];
    for (int i = 0; i < 4; i++) {
        v[i].x = p.cx + (w.m[0][0] * x[i] + w.m[0][1] * y[i] + w.m[0][3]) * p.kx;
        v[i].y = p.cy - (w.m[1][0] * x[i] + w.m[1][1] * y[i] + w.m[1][3]) * p.ky;
        u32 c = 0;
        for (int k = 0; k < 4; k++) {
            float a = (k < 3 ? m.reg_color : m.reg_alpha) ? m.col[k] : vc[kOrder[i] * 4 + k];
            if (k == 3) a *= alpha;
            c = c << 8 | (u32)std::lround(lim(a, 0, 255));
        }
        v[i].c = c;
        for (int k = 0; k < g.ncoord; k++) {
            Mat::Gen gen = k < (int)m.gens.size() ? m.gens[k] : Mat::Gen{0, -1};
            float a = 0, b = 0;
            if (gen.src < (int)uv.size()) { a = uv[gen.src][kOrder[i] * 2]; b = uv[gen.src][kOrder[i] * 2 + 1]; }
            if (gen.srt >= 0 && gen.srt < (int)m.srt.size()) {
                const auto& t = m.srt[gen.srt];       // rotation and scale work around the middle of the texture
                float r = t[2] * kPi / 180, s = std::sin(r), q = std::cos(r), u0 = (a - 0.5f) * t[3], v0 = (b - 0.5f) * t[4];
                a = q * u0 - s * v0 + t[0] + 0.5f; b = s * u0 + q * v0 + t[1] + 0.5f;
            }
            v[i].uv[k][0] = a; v[i].uv[k][1] = b;
        }
    }
    gfx::layout_quad(g, v);
}

void Layout::text(Pane& q, const Mtx& w, float alpha, float x0, float y0, const Projection& p) {
    if (q.text.empty()) return;
    float widest;
    auto lines = shape(q, widest);
    if (q.font < 0 || q.font >= (int)fonts_.size() || !fonts_[q.font]) return;
    SysFont& f = *fonts_[q.font];
    float sx = q.fw / f.width, sy = q.fh / f.height, pitch = f.line_feed * sy + q.line_space,
          // A single line is centred with its spacing counted in; several lines are not. Both as measured in the console.
          total = pitch * (lines.size() - 1) + f.height * sy + (lines.size() == 1 ? q.line_space : 0);
    auto len = [&](const std::vector<SysFont::Glyph>& l) { float a = 0; for (const auto& g : l) a += g.advance * sx + q.char_space; return l.empty() ? 0 : a - q.char_space; };
    int ax = q.align % 3, ay = q.align / 3, la = q.line_align ? q.line_align - 1 : ax;
    float left = x0 + (q.srt[Pane::W] - widest) * ax * 0.5f, y = y0 - (q.srt[Pane::H] - total) * ay * 0.5f;
    // The glyph picture blends from register 0 to register 1; the pane's own colours tint the result.
    static gfx::TevStage st[2] = {stage(0, {2, 4, 8, 15}, {1, 2, 4, 7}), stage(0xFF, {15, 0, 10, 15}, {7, 0, 5, 7})};
    gfx::Material g;
    g.ntex = g.ncoord = 1; g.nstage = 2; g.stage = st;
    for (int k = 0; k < 4; k++) { g.reg[0][k] = k < 3 ? 0 : 0; g.reg[1][k] = 255; }
    if (q.mat >= 0) for (int k = 0; k < 8; k++) g.reg[k / 4][k % 4] = (s16)std::lround(mats_[q.mat].col[4 + k]);
    bool plain = f.intensity();                       // with the default colours such a font only gives the coverage
    for (int k = 0; k < 8; k++) plain = plain && g.reg[k / 4][k % 4] == (k < 4 ? 0 : 255);
    if (plain) for (int k = 0; k < 3; k++) g.reg[0][k] = 255;
    u32 top = q.ctop, bottom = q.cbottom;
    if (q.colours_move) {                             // the top left corner's colour, and the bottom left's
        auto of = [&](int k) { u32 c = 0; for (int i = 0; i < 4; i++) c = c << 8 | (u8)std::max(0.0f, std::min(255.0f, q.vc[k + i])); return c; };
        top = of(0);
        bottom = of(8);
    }
    u32 ct = fade(top, alpha), cb = fade(bottom, alpha);
    for (const auto& l : lines) {
        float x = left + (widest - len(l)) * la * 0.5f, top = y - (f.ascent - f.baseline) * sy;
        for (const auto& c : l) {
            float x1 = x + c.left * sx, x2 = x1 + c.width * sx, y2 = top - f.cell_h * sy;
            const float px[4] = {x1, x2, x2, x1}, py[4] = {top, top, y2, y2}, u[4] = {c.u0, c.u1, c.u1, c.u0}, t[4] = {c.v0, c.v0, c.v1, c.v1};
            gfx::LV v[4];
            for (int i = 0; i < 4; i++) {
                v[i].x = p.cx + (w.m[0][0] * px[i] + w.m[0][1] * py[i] + w.m[0][3]) * p.kx;
                v[i].y = p.cy - (w.m[1][0] * px[i] + w.m[1][1] * py[i] + w.m[1][3]) * p.ky;
                v[i].c = i < 2 ? ct : cb; v[i].uv[0][0] = u[i]; v[i].uv[0][1] = t[i];
            }
            g.tex[0] = c.tex.get();
            if (c.width) gfx::layout_quad(g, v);
            x += c.advance * sx + q.char_space;
        }
        y -= pitch;
    }
}

// Window: a stretchable box. Frame order in the file: LT, RT, LB, RB, L, R, T, B. A single
// frame picture is the top left corner and is mirrored for the others.
void Layout::window(Pane& q, const Mtx& w, float alpha, float x0, float y0, const Projection& p) {
    size_t n = q.frames.size();
    float fl = 0, fr = 0, ft = 0, fb = 0, W = q.srt[Pane::W], H = q.srt[Pane::H];
    auto size = [&](size_t i, float& a, float& b) { a = b = 0; if (i < n) { int t = mats_.at(q.frames[i].first).tex[0]; if (t >= 0 && t < (int)tex_.size() && tex_[t]) { a = tex_[t]->w; b = tex_[t]->h; } } };
    size(0, fl, ft); fr = fl; fb = ft;
    if (n >= 4) size(3, fr, fb);
    const float xs[4] = {x0 + fl - q.infl[0], x0 + W - fr + q.infl[1], x0 + W - fr + q.infl[1], x0 + fl - q.infl[0]};
    const float ys[4] = {y0 - ft + q.infl[2], y0 - ft + q.infl[2], y0 - H + fb - q.infl[3], y0 - H + fb - q.infl[3]};
    if (xs[1] > xs[0] && ys[0] > ys[2]) quad(mats_[q.mat], w, alpha, xs, ys, q.vc, q.uv, p);
    if (!n) return;
    static const float kUv[6][4][2] = {               // texture corners LT, RT, LB, RB for each way of mirroring
        {{0, 0}, {1, 0}, {0, 1}, {1, 1}}, {{1, 0}, {0, 0}, {1, 1}, {0, 1}}, {{0, 1}, {1, 1}, {0, 0}, {1, 0}},
        {{0, 1}, {0, 0}, {1, 1}, {1, 0}}, {{1, 1}, {0, 1}, {1, 0}, {0, 0}}, {{1, 0}, {1, 1}, {0, 0}, {0, 1}}};
    float white[16];
    std::fill_n(white, 16, 255.0f);
    // The picture is anchored in the given corner and runs on (clamped) across the piece.
    auto piece = [&](size_t i, float x, float y, float pw, float ph, int corner, int flip) {
        const auto& f = q.frames[std::min(i, n - 1)];
        if (pw <= 0 || ph <= 0) return;
        Mat& m = mats_.at(f.first);
        int t = m.tex[0], fp = (n == 1 ? flip : f.second) % 6;
        if (t < 0 || t >= (int)tex_.size() || !tex_[t]) return;
        bool turn = fp == 3 || fp == 5;
        float u = pw / (turn ? tex_[t]->h : tex_[t]->w), v = ph / (turn ? tex_[t]->w : tex_[t]->h);
        const float *o = kUv[fp][corner], *hx = kUv[fp][corner ^ 1], *vx = kUv[fp][corner ^ 2];
        std::vector<std::array<float, 8>> uv(1);
        for (int k = 0; k < 4; k++) {
            float a = (k & 1) != (corner & 1) ? u : 0, b = (k & 2) != (corner & 2) ? v : 0;
            for (int z = 0; z < 2; z++) uv[0][k * 2 + z] = o[z] + a * (hx[z] - o[z]) + b * (vx[z] - o[z]);
        }
        const float px[4] = {x, x + pw, x + pw, x}, py[4] = {y, y, y - ph, y - ph};
        quad(m, w, alpha, px, py, white, uv, p);
    };
    if (n == 1 || n == 4) {
        piece(0, x0, y0, W - fr, ft, 0, 0); piece(1, x0 + W - fr, y0, fr, H - fb, 1, 1);
        piece(3, x0 + fl, y0 - H + fb, W - fl, fb, 3, 4); piece(2, x0, y0 - ft, fl, H - ft, 2, 2);
    } else if (n >= 8) {
        piece(0, x0, y0, fl, ft, 0, 0); piece(6, x0 + fl, y0, W - fl - fr, ft, 0, 0); piece(1, x0 + W - fr, y0, fr, ft, 1, 0);
        piece(5, x0 + W - fr, y0 - ft, fr, H - ft - fb, 1, 0); piece(3, x0 + W - fr, y0 - H + fb, fr, fb, 3, 0);
        piece(7, x0 + fl, y0 - H + fb, W - fl - fr, fb, 2, 0); piece(2, x0, y0 - H + fb, fl, fb, 2, 0); piece(4, x0, y0 - ft, fl, H - ft - fb, 0, 0);
    }
}

// --- channel pictures -------------------------------------------------------------------
namespace { const char* const kLangGroup[] = {"JPN", "ENG", "GER", "FRA", "SPA", "ITA", "NED", "CHN", "TWN", "KOR"}; }

Picture::Picture(Arc arc, const std::string& name, int language, const FontSource& fonts) : layout(arc, name, fonts) {
    // A made channel's animated save icon (channel_art.h).
    if (const View* order = arc->find("arc/anim/frames.bin")) {
        for (int i = 0; i < 8; i++)
            if (const View* v = arc->find("arc/timg/f" + std::to_string(i) + ".tpl")) frames_.push_back(load_tpl(*v));
        order_.assign(order->p, order->p + order->n);
    }
    // "x"; or "x_Start" followed by "x_Loop"; or parts "x_Rso0", "x_Rso1"..., each driving the group
    // of the same name. Parts run side by side, but one that shares panes with an earlier part is an
    // alternate state (such as the owner's own photo) and is left out.
    std::vector<std::pair<int, std::string>> found;
    for (const std::string& f : layout.anim_files()) {
        std::string tail = f.substr(name.size());
        if (tail.empty() || tail[0] == '_') found.push_back({tail.compare(0, 4, "_rso") ? -1 : std::atoi(tail.c_str() + 4), f});
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    std::set<std::string> driven;
    for (const auto& f : found) scripted = scripted || f.first >= 0;
    for (const auto& f : found) {
        std::string tail = f.second.substr(name.size());
        const std::vector<std::string>* only = nullptr;
        if (f.first >= 0) for (const auto& g : layout.groups()) if (lower(g.first) == tail.substr(1)) only = &g.second;
        if (only) {
            bool taken = false;
            for (const std::string& q : *only) taken = taken || driven.count(q);
            if (taken) continue;
            driven.insert(only->begin(), only->end());
        }
        const Anim* a = only ? layout.anim_only(f.second, *only) : layout.anim(f.second);
        if (!a) continue;
        if (tail == "_start") start_ = a;
        else if (tail == "_loop") loop_ = a;
        else clips.push_back({a, 0, a->frames});
        if (f.first >= 0) parts_.push_back(a);
    }
    if (!start_ || !loop_) { if (start_) clips.push_back({start_, 0, start_->frames}); if (loop_) clips.push_back({loop_, 0, loop_->frames}); start_ = loop_ = nullptr; }

    // Text and pictures in other languages are switched off by group. As the Wii Menu does it, so is
    // every other group but the ones the channel's program drives ("Rso0"...), whatever it is called.
    const char* mine = language >= 0 && language < 10 ? kLangGroup[language] : "ENG";
    if (!layout.group(mine)) mine = "ENG";
    if (!layout.group(mine)) for (const char* g : kLangGroup) if (layout.group(g)) { mine = g; break; }
    std::set<std::string> keep;
    if (const auto* g = layout.group(mine)) keep.insert(g->begin(), g->end());
    for (const char* l : kLangGroup) if (const auto* g = layout.group(l)) for (Pane& q : layout.panes)
        if (!keep.count(q.name) && std::find(g->begin(), g->end(), q.name) != g->end()) q.gone = true;
    for (const auto& g : layout.groups()) {
        const bool parts = g.first.size() == 4 && !g.first.compare(0, 3, "Rso");
        if (parts || g.first == "RootGroup" || std::find(std::begin(kLangGroup), std::end(kLangGroup), g.first) != std::end(kLangGroup)) continue;
        for (Pane& q : layout.panes) if (!keep.count(q.name) && std::find(g.second.begin(), g.second.end(), q.name) != g.second.end()) q.show(false);
    }
    for (Pane& q : layout.panes) if (keep.count(q.name)) q.show(true);
}

void Picture::run_first_part() {
    if (parts_.empty()) return;
    clips.erase(std::remove_if(clips.begin(), clips.end(), [&](const Clip& c) { return std::find(parts_.begin(), parts_.end(), c.a) != parts_.end(); }), clips.end());
    clips.push_back({parts_[0], 0, parts_[0]->frames});
}

void Picture::shuffle() { if (!scripted) for (Clip& c : clips) if (c.a->loop && c.len > 0) c.at = (float)(std::rand() % c.len); }

void Picture::draw(const Projection& p, const Mtx& at, float alpha) {
    auto play = [](const Anim* a, float t, int len) { a->apply(len <= 0 || t <= 0 ? 0 : a->loop ? std::fmod(t, (float)len) : std::min(t, (float)(len - 1))); };
    for (const Clip& c : clips) play(c.a, time_ + c.at, c.len);
    if (start_) { if (time_ < start_->frames) play(start_, time_, start_->frames); else play(loop_, time_ - start_->frames, loop_->frames); }
    if (under) {
        if (under_loop && under_loop->frames > 0) under_loop->apply(std::fmod(std::max(time_, 0.0f), (float)under_loop->frames));
        under->draw(p, at, alpha);
    }
    if (!order_.empty() && layout.pane("SaveIcon")) {
        const size_t which = order_[(size_t)std::max(time_, 0.0f) % order_.size()];
        if (which < frames_.size() && frames_[which]) layout.set_texture("SaveIcon", 0, frames_[which]);
    }
    layout.draw(p, at, alpha);
}

}  // namespace mnw
