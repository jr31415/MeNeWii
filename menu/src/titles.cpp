#include "titles.h"

#include <algorithm>
#include <cstdlib>

#include "compress.h"
#include "sysconf.h"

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

// Installed, not only remembered for its save data: its own contents are there, but for ones it can do without.
bool installed(Nand& n, const std::string& dir) {
    Bytes tb;
    if (!n.read(dir + "/content/title.tmd", tb)) return false;
    const std::vector<std::string> have = n.list(dir + "/content");
    View t(tb);
    int own = 0;
    for (u32 i = 0; i < t.r16(0x1DE); i++) {
        const size_t o = 0x1E4 + i * 36;
        const u16 type = t.r16(o + 6);
        if (type & 0x8000) continue;                  // shared with other titles
        if (std::find(have.begin(), have.end(), fmt("%08x.app", (unsigned)t.r32(o))) != have.end()) own++;
        else if (!(type & 0x4000)) return false;
    }
    return own > 0;
}

void set_id(Channel& c, u64 id) {
    c.id = id;
    for (int k = 24; k >= 0; k -= 8) { char x = (char)(id >> k); c.code += x > 32 && x < 127 ? x : '?'; }
}

}  // namespace

bool data_only_title(u64 id) {
    const u32 c = (u32)(id >> 24) & 255;
    return c >= ' ' && c <= '~' && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9');
}

std::vector<u64> user_titles(Nand& n) {
    static const u32 kTypes[] = {0x00010000u, 0x00010001u, 0x00010004u, 0x00010006u, 0x00010007u};
    std::vector<u64> out;
    for (u64 id : n.titles())
        for (u32 type : kTypes)
            if ((u32)(id >> 32) == type) out.push_back(id);
    if (!out.empty()) return out;
    for (u32 type : kTypes)
        for (const std::string& name : n.list(fmt("/title/%08x", (unsigned)type))) {
            if (name.size() != 8 || name.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) continue;
            out.push_back((u64)type << 32 | (u32)std::strtoul(name.c_str(), nullptr, 16));
        }
    return out;
}

std::vector<u64> list_user_channels(Nand& n) {
    std::vector<u64> out;
    for (u64 id : user_titles(n)) {
        if (data_only_title(id)) continue;
        try { if (installed(n, fmt("/title/%08x/%08x", (unsigned)(id >> 32), (unsigned)id))) out.push_back(id); }
        catch (const Error&) {}
    }
    return out;
}

bool load_channel(Nand& n, u64 id, int language, Channel& c) {
    set_id(c, id);
    bool ok = false;
    try { ok = read_channel(n, fmt("/title/%08x/%08x", (unsigned)(id >> 32), (unsigned)id), language, c); }
    catch (const Error&) {}
    if (c.name.empty()) c.name = c.code;
    return ok;
}

u32 channel_blocks(Nand& n, u64 id) {
    u32 blocks = 0, inodes = 0, meta = 0, meta_inodes = 0;
    if (!n.usage(fmt("/title/%08x/%08x/content", (unsigned)(id >> 32), (unsigned)id), blocks, inodes)) return 0;
    n.usage(fmt("/meta/%08x/%08x", (unsigned)(id >> 32), (unsigned)id), meta, meta_inodes);     // the copy of its picture
    return (blocks + meta + 7) / 8;                   // blocks of 16 KB, eight to one of the user's
}

bool search_menu_programs(Nand& n, const std::function<bool(const Bytes&)>& found) {
    const std::string dir = "/title/00000001/00000002/content";
    std::vector<std::string> names = n.list(dir);
    // The folder may be closed to looking though its files are not: then the names the menu's
    // description gives, each also as Priiloader renames it.
    Bytes tb;
    if (names.empty() && n.read(dir + "/title.tmd", tb)) {
        const View t(tb);
        try {
            for (int i = 0; i < t.r16(0x1DE); i++) {
                const std::string name = fmt("%08x.app", (unsigned)t.r32(0x1E4 + i * 36));
                names.push_back(name);
                names.push_back("1" + name.substr(1));
            }
        } catch (const Error&) {}
    }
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

u64 temporary_title(Nand& n) {
    const Sysconf settings(n);
    const View v = settings.bytes("IPL.TID");
    return v.n == 8 ? (u64)v.r32(0) << 32 | v.r32(4) : 0;
}

std::vector<Channel> find_channels(Nand& n, int language) {
    const u64 temporary = temporary_title(n);
    std::vector<Channel> v;
    for (const char* hi : {"00010002", "00010001", "00010004"}) {
        std::vector<std::string> ids = n.list(std::string("/title/") + hi);
        std::sort(ids.begin(), ids.end());
        for (const std::string& lo : ids) {
            if (lo.size() != 8 || lo.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) continue;
            Channel c;
            set_id(c, std::strtoull((hi + lo).c_str(), nullptr, 16));
            if (c.id == temporary) continue;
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

const char* const kMenuRecord = "/title/00000001/00000002/data/iplsave.bin";

bool record_places(Bytes& b, const std::vector<u64>& places) {
    if (b.size() != 0x4C0 || !View(b).tag(0, "RIPL")) return false;
    const Bytes old = b;
    const View was(old);
    const size_t count = std::min<size_t>(places.size(), 48);
    auto holds = [&](size_t i, u64 what) {             // the record's line i is for that
        const int type = was.r8(0x10 + i * 16);
        return what == kPlaceDisc ? type == 1 : type == 3 && was.r64(0x18 + i * 16) == what;
    };
    for (size_t i = 0; i < count; i++) {
        const u64 want = places[i];
        u8* line = &b[0x10 + i * 16];
        if (want == kPlaceEmpty) {
            for (size_t k = 0; k < count; k++) if (places[k] != kPlaceEmpty && holds(i, places[k])) std::fill_n(line, 16, 0);     // it has moved on
            continue;
        }
        size_t from = i;
        for (size_t k = 0; !holds(from, want) && k < 48; k++) if (holds(k, want)) from = k;
        if (holds(from, want)) std::copy_n(&old[0x10 + from * 16], 16, line);
        else {                                         // never placed before: as the menu writes a new one
            std::fill_n(line, 16, 0);
            line[0] = want == kPlaceDisc ? 1 : 3;
            line[1] = want == kPlaceDisc ? 1 : 0;
            line[7] = want == kPlaceDisc ? 0x0F : 0x0E;
            if (want != kPlaceDisc) for (int k = 0; k < 8; k++) line[8 + k] = (u8)(want >> (56 - 8 * k));
        }
    }
    md5(b.data(), 0x4B0, &b[0x4B0]);
    return true;
}

std::vector<int> arrange(Nand& n, const std::vector<Channel>& c, int places) {
    std::vector<int> v(places, kNoChannel);
    std::vector<bool> put(c.size(), false);
    bool disc = false;
    Bytes b;                                          // "RIPL", then 16 bytes for each place
    if (n.read(kMenuRecord, b) && View(b).tag(0, "RIPL")) {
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
