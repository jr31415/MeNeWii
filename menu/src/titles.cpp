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
    Bytes rated;
    if (n.read(dir + "/content/title.tmd", rated, 0x19E, 16) && rated.size() == 16) std::copy(rated.begin(), rated.end(), c.ratings.begin());
    return parse_banner(View(b), language, c);
}

}  // namespace

bool search_menu_programs(Nand& n, const std::function<bool(const Bytes&)>& found) {
    const std::string dir = "/title/00000001/00000002/content";
    std::vector<std::string> names = n.list(dir);
    // Where Priiloader has been put in, the menu's program is in a file whose name starts with 1.
    std::stable_sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return (a[0] == '1') > (b[0] == '1'); });
    for (const std::string& name : names) {
        Bytes dol;
        if (!n.read(dir + "/" + name, dol, 0, 4) || dol.size() != 4 || View(dol).r32(0) != 0x100) continue;   // a program
        if (n.read(dir + "/" + name, dol) && found(dol)) return true;
    }
    return false;
}

bool banner_names(View d, size_t imet, int language, Channel& c) {
    if (!d.tag(imet, "IMET")) return false;
    auto line = [&](int l, int k) { return trim(utf16be(d, imet + 28 + l * 84 + k * 42, 42)); };
    for (int l : {language, 1, 0, 2, 3, 4, 5, 6, 9, 7, 8})
        if (l >= 0 && l < 10 && !(c.name = line(l, 0)).empty()) { c.line2 = line(l, 1); return true; }
    return false;
}

bool parse_banner(View d, int language, Channel& c) {
    size_t o = 0;
    for (size_t at : {0x40, 0x80}) if (d.tag(at, "IMET") && d.n > at + 0x5C4 && d.r32(at + 0x5C0) == 0x55AA382D) o = at;
    if (!o) return false;                             // system title without a picture
    banner_names(d, o, language, c);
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

// Channels without a saved place are put down in this order: the ones the console came with first, as
// its own menu lays them out (Mii, Photo, Shop, Forecast, News).
static int factory_rank(const Channel& c) {
    static const char* const kFactory[] = {"HAC", "HAA", "HAB", "HAF", "HAG"};
    int i = 0;
    while (i < 5 && c.code.compare(0, 3, kFactory[i]) != 0) i++;
    return i;
}

std::vector<int> arrange(Nand& n, const std::vector<Channel>& c, int places) {
    std::vector<int> v(places, kNoChannel);
    std::vector<bool> put(c.size(), false);
    bool disc = false;
    Bytes b;                                          // "RIPL", then 16 bytes for each place
    if (n.read("/title/00000001/00000002/data/iplsave.bin", b) && View(b).tag(0, "RIPL")) {
        View d(b);
        for (int i = 0; i < places && 0x20 + (size_t)i * 16 <= d.n; i++) {
            const size_t o = 0x10 + i * 16;
            const int type = d.r8(o);                 // 1 the disc drive, 3 a channel
            if (type == 1 && !disc) { v[i] = kDiscDrive; disc = true; }
            else if (type == 3)                       // one that is gone leaves its place empty
                for (size_t k = 0; k < c.size(); k++) if (!put[k] && c[k].id == d.r64(o + 8)) { v[i] = (int)k; put[k] = true; break; }
        }
    }
    auto take = [&](int what) { for (int& p : v) if (p == kNoChannel) { p = what; return; } };
    if (!disc) take(kDiscDrive);
    for (int rank = 0; rank <= 5; rank++)
        for (size_t k = 0; k < c.size(); k++) if (!put[k] && factory_rank(c[k]) == rank) take((int)k);
    return v;
}

Bytes load_part(Nand& n, const Channel& c, const Channel::Part& p) {
    Bytes b;
    if (c.data && p.len && p.off <= c.data->size() && p.len <= c.data->size() - p.off) b.assign(c.data->begin() + p.off, c.data->begin() + p.off + p.len);
    else if (c.data || !p.len || p.len > (24u << 20) || !n.read(c.path, b, p.off, p.len) || b.size() != p.len) throw Error("cannot read " + c.path);
    if (View(b).tag(0, "IMD5")) b.erase(b.begin(), b.begin() + 0x20);
    Bytes out;
    return decompress(View(b), out).empty() ? b : out;
}

Bytes load_shared_file(Nand& n, const std::string& name) {
    const std::string dir = "/title/00000001/00000002";
    Bytes tb;
    if (!n.read(dir + "/content/title.tmd", tb)) return {};
    View t(tb);
    const std::string want = lower(name);
    for (u32 i = 0; i < t.r16(0x1DE); i++) {
        if (!(t.r16(0x1E4 + i * 36 + 6) & 0x8000)) continue;
        std::string p = content_path(n, dir, t.r16(0x1E4 + i * 36 + 4));
        Bytes head;
        if (p.empty() || !n.read(p, head, 0, 0x1000) || !View(head).tag(0, "\x55\xAA\x38\x2D")) continue;
        try {
            for (const auto& f : Archive(View(head)).files)
                if (ends_with(lower(f.name), want.c_str())) {
                    Bytes b;
                    if (n.read(p, b, f.off, f.len) && b.size() == f.len) return b;
                }
        } catch (const Error&) {}
    }
    return {};
}

std::shared_ptr<SysFont> load_console_font(Nand& n, const std::string& name) {
    Bytes b = load_shared_file(n, name);                                                      // fonts are shared with other titles
    return b.empty() ? nullptr : std::make_shared<SysFont>(std::move(b));
}

}  // namespace mnw
