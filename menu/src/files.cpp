#include "files.h"

#include <algorithm>

#include "compress.h"
#include "titles.h"

namespace mnw {

namespace {
const char* const kDir = "/title/00000001/00000002";
const char* const kLang[] = {"jpn", "eng", "ger", "fra", "spa", "ita", "ned", "chn", "chn", "kor"};
Bytes unpack(Bytes b) { Bytes out; return decompress(View(b), out).empty() ? b : out; }
}  // namespace

MenuFiles::MenuFiles(Nand& n, int language) : fonts([this](const std::string& f) { return font(f); }), nand_(n) {
    // Which content holds the menu's files differs between versions and regions, so look inside each.
    Bytes tb;
    if (!n.read(std::string(kDir) + "/content/title.tmd", tb)) throw Error("The Wii Menu's files cannot be read.");
    View t(tb);
    for (u32 i = 0; i < t.r16(0x1DE) && table_.empty(); i++) {
        std::string p = content_path(n, kDir, t.r16(0x1E4 + i * 36 + 4));
        Bytes b;
        if (p.empty() || !n.read(p, b, 0, 0x20) || !View(b).tag(0, "\x55\xAA\x38\x2D")) continue;
        u32 size = View(b).r32(4) + View(b).r32(8);
        if (size > (1u << 20) || !n.read(p, b, 0, size)) continue;
        try {
            Archive a{View(b)};
            for (const auto& f : a.files) if (f.name == "layout/common/chansel.ash") path_ = p;
            if (path_ == p) for (const auto& f : a.files) table_[f.name] = {f.off, f.len};
        } catch (const Error&) {}
    }
    if (table_.empty()) throw Error("The Wii Menu's files were not found.");
    set_language(language);
}

void MenuFiles::set_language(int language) {
    const char* const wanted = language >= 0 && language < 10 ? kLang[language] : "eng";
    std::string path;
    for (const char* l : {wanted, "eng", "jpn"}) {
        // The European menu's English, French and Spanish texts have files of their own.
        for (const char* n : {"/ipl_common.bmg", "/ipl_common_noe.bmg"})
            if (path.empty() && has(std::string("message/") + l + n)) { path = std::string("message/") + l + n; lang_ = l; }
    }
    if (path.empty()) throw Error("The Wii Menu's texts were not found.");

    Bytes mb = file(path);
    View m(mb), dat;
    size_t inf = 0, p = 0x20;
    for (u32 i = 0; i < m.r32(12); i++) { if (m.tag(p, "INF1")) inf = p; else if (m.tag(p, "DAT1")) dat = m.sub(p + 8, m.r32(p + 4) - 8); p += m.r32(p + 4); }
    if (!inf || !dat.p) throw Error("The Wii Menu's texts cannot be read.");
    text_.clear();
    for (u32 i = 0, c = m.r16(inf + 8), sz = m.r16(inf + 10); i < c; i++) {
        size_t o = m.r32(inf + 16 + i * sz);
        std::string s;
        for (u32 ch; o + 2 <= dat.n && (ch = dat.r16(o)); ) {
            if (ch == 0x1A) o += std::max<u32>(dat.r8(o + 2), 4);                               // control codes carry their length
            else { put_utf8(s, ch); o += 2; }
        }
        text_.push_back(s);
    }
}

Bytes MenuFiles::face_parts() {
    // The Mii faces' parts are in a content of their own, an archive holding the one file.
    Bytes tb;
    if (!nand_.read(std::string(kDir) + "/content/title.tmd", tb)) return {};
    View t(tb);
    for (u32 i = 0; i < t.r16(0x1DE); i++) {
        std::string p = content_path(nand_, kDir, t.r16(0x1E4 + i * 36 + 4));
        Bytes b;
        if (p.empty() || !nand_.read(p, b, 0, 0x20) || !View(b).tag(0, "\x55\xAA\x38\x2D")) continue;
        const u32 size = View(b).r32(4) + View(b).r32(8);
        if (size > (1u << 20) || !nand_.read(p, b, 0, size)) continue;
        try {
            Archive a{View(b)};
            for (const auto& f : a.files)
                if (ends_with(lower(f.name), "rfl_res.dat")) {
                    Bytes out;
                    if (!nand_.read(p, out, f.off, f.len) || out.size() != f.len) return {};
                    return unpack(std::move(out));
                }
        } catch (const Error&) {}
    }
    return {};
}

bool MenuFiles::has(const std::string& p) const { return table_.count(p) != 0; }
Bytes MenuFiles::file(const std::string& p) {
    auto f = table_.find(p);
    Bytes b;
    if (f == table_.end() || !nand_.read(path_, b, f->second.first, f->second.second) || b.size() != f->second.second) throw Error("The Wii Menu has no " + p);
    return unpack(std::move(b));
}
Arc MenuFiles::arc(const std::string& p) {
    std::weak_ptr<Archive>& w = open_[p];
    Arc a = w.lock();
    if (!a) w = a = std::make_shared<Archive>(file(p));
    return a;
}
Arc MenuFiles::local(const std::string& n) {
    std::string p = std::string("layout/") + lang_ + "/" + lower(n) + ".ash";
    return has(p) ? arc(p) : layout(n);
}
std::string MenuFiles::text(u32 n) const { return n < text_.size() ? text_[n] : ""; }

std::shared_ptr<SysFont> MenuFiles::font(const std::string& name) {
    std::string n = lower(name);
    auto have = fonts_.find(n);
    if (have != fonts_.end()) return have->second;
    std::shared_ptr<SysFont> f;
    for (const auto& e : table_) {                    // the menu's own fonts, then those shared with all channels
        if (f || e.first.compare(0, 5, "font/")) continue;
        Arc a = arc(e.first);
        for (const auto& x : a->files) if (ends_with(x.name, n.c_str()) && x.data.p) f = std::make_shared<SysFont>(Bytes(x.data.p, x.data.p + x.data.n));
    }
    if (!f) f = load_console_font(nand_, n);
    if (!f && n.compare(0, 3, "wbf")) f = font(n.find("utrillo") != std::string::npos || n.find("type2") != std::string::npos ? "wbf2.brfna" : "wbf1.brfna");
    return fonts_[n] = f;
}

}  // namespace mnw
