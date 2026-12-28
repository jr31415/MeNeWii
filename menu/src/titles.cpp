#include "titles.h"

#include <algorithm>
#include <cstdlib>

#include "compress.h"

namespace mnw {

std::string content_path(Nand& n, const std::string& dir, u32 index) {
    Bytes tb;
    if (!n.read(dir + "/content/title.tmd", tb)) return "";
    View t(tb);
    for (u32 i = 0; i < t.r16(0x1DE); i++) {
        size_t o = 0x1E4 + i * 36;
        if (t.r16(o + 4) != index) continue;
        if (!(t.r16(o + 6) & 0x8000)) return dir + fmt("/content/%08x.app", (unsigned)t.r32(o));
        Bytes map;                                    // shared contents are found by their hash
        if (!n.read("/shared1/content.map", map)) return "";
        for (size_t m = 0; m + 28 <= map.size(); m += 28)
            if (!std::memcmp(&map[m + 8], tb.data() + o + 16, 20)) return "/shared1/" + std::string((const char*)&map[m], 8) + ".app";
        return "";
    }
    return "";
}

namespace {

std::string trim(std::string s) {
    for (char& c : s) if (c == '\n' || c == '\r') c = ' ';
    size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// The first part of a channel's file holds the names in ten languages and the archive's table.
bool read_channel(Nand& n, const std::string& dir, int language, Channel& c) {
    c.path = content_path(n, dir, 0);
    Bytes b;
    if (c.path.empty() || !n.read(c.path, b, 0, 0x1000)) return false;
    View d(b);
    size_t o = 0;
    for (size_t at : {0x40, 0x80}) if (d.tag(at, "IMET") && d.n > at + 0x5C4 && d.r32(at + 0x5C0) == 0x55AA382D) o = at;
    if (!o) return false;                             // system title without a picture
    auto line = [&](int l, int k) { return trim(utf16be(d, o + 28 + l * 84 + k * 42, 42)); };
    std::vector<int> pick = {language, 1, 0, 2, 3, 4, 5, 6, 9, 7, 8};
    for (int l : pick) if (l >= 0 && l < 10 && !(c.name = line(l, 0)).empty()) { c.line2 = line(l, 1); break; }
    size_t base = o + 0x5C0;
    Archive a(d.from(base));
    for (const auto& f : a.files) {
        Channel::Part p{(u32)(base + f.off), f.len};
        if (f.name == "meta/icon.bin") c.icon = p;
        else if (f.name == "meta/banner.bin") c.banner = p;
        else if (f.name == "meta/sound.bin") c.sound = p;
    }
    return c.icon.len || c.banner.len || !c.name.empty();
}

}  // namespace

std::vector<Channel> find_channels(Nand& n, int language) {
    std::vector<Channel> v;
    for (const char* hi : {"00010002", "00010001", "00010004"}) {
        std::vector<std::string> ids = n.list(std::string("/title/") + hi);
        std::sort(ids.begin(), ids.end());
        for (const std::string& lo : ids) {
            if (lo.size() != 8 || lo.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) continue;
            Channel c;
            c.id = std::strtoull((hi + lo).c_str(), nullptr, 16);
            for (int k = 24; k >= 0; k -= 8) { char x = (char)(c.id >> k); c.code += x > 32 && x < 127 ? x : '?'; }
            try { if (!read_channel(n, std::string("/title/") + hi + "/" + lo, language, c)) continue; }
            catch (const Error&) { continue; }        // one damaged title must not hide the others
            if (c.name.empty()) c.name = c.code;
            v.push_back(std::move(c));
        }
    }
    // Photo Channel 1.1 stands behind the original one: the console shows a single Photo Channel.
    bool photo = false;
    for (const Channel& c : v) photo = photo || c.code.compare(0, 3, "HAA") == 0;
    if (photo) v.erase(std::remove_if(v.begin(), v.end(), [](const Channel& c) { return c.code.compare(0, 3, "HAY") == 0; }), v.end());
    return v;
}

std::vector<u64> console_order(Nand& n) {
    std::vector<u64> v;
    Bytes b;
    if (!n.read("/title/00000001/00000002/data/iplsave.bin", b)) return v;
    View d(b);
    if (!d.tag(0, "RIPL") || d.n < 0x310) return v;
    for (int i = 0; i < 48; i++) {                    // four pages of twelve
        size_t o = 0x10 + i * 16;
        if (d.r8(o) == 3) v.push_back(d.r64(o + 8));
    }
    return v;
}

void sort_channels(std::vector<Channel>& c, const std::vector<u64>& order) {
    auto rank = [&](const Channel& x) { return std::find(order.begin(), order.end(), x.id) - order.begin(); };
    std::stable_sort(c.begin(), c.end(), [&](const Channel& a, const Channel& b) { return rank(a) < rank(b); });
}

Bytes load_part(Nand& n, const Channel& c, const Channel::Part& p) {
    Bytes b;
    if (!p.len || p.len > (24u << 20) || !n.read(c.path, b, p.off, p.len) || b.size() != p.len) throw Error("cannot read " + c.path);
    if (View(b).tag(0, "IMD5")) b.erase(b.begin(), b.begin() + 0x20);
    Bytes out;
    return decompress(View(b), out).empty() ? b : out;
}

std::shared_ptr<SysFont> load_console_font(Nand& n, const std::string& name) {
    const std::string dir = "/title/00000001/00000002";
    Bytes tb;
    if (!n.read(dir + "/content/title.tmd", tb)) return nullptr;
    View t(tb);
    for (u32 i = 0; i < t.r16(0x1DE); i++) {
        if (!(t.r16(0x1E4 + i * 36 + 6) & 0x8000)) continue;                                   // fonts are shared with other titles
        std::string p = content_path(n, dir, t.r16(0x1E4 + i * 36 + 4));
        Bytes head;
        if (p.empty() || !n.read(p, head, 0, 0x1000) || !View(head).tag(0, "\x55\xAA\x38\x2D")) continue;
        try {
            for (const auto& f : Archive(View(head)).files)
                if (f.name.size() >= name.size() && f.name.compare(f.name.size() - name.size(), name.size(), name) == 0) {
                    Bytes b;
                    if (n.read(p, b, f.off, f.len) && b.size() == f.len) return std::make_shared<SysFont>(std::move(b));
                }
        } catch (const Error&) {}
    }
    return nullptr;
}

}  // namespace mnw
