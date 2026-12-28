// Format detection, recursive unpacking, and the walk over the System Menu's contents.
#include "convert.h"

#include <zlib.h>

#include <algorithm>

#include "audio.h"
#include "compress.h"
#include "formats.h"
#include "image.h"

namespace mnw {
namespace {

const char* const kLang[] = {"japanese", "english", "german", "french", "spanish", "italian", "dutch", "chinese_simplified", "chinese_traditional", "korean"};

bool is_text(View d) {
    if (!d.n || d.n > (1 << 20)) return false;
    for (size_t i = 0; i < d.n; i++) if (d.p[i] < 9 || (d.p[i] > 13 && d.p[i] < 32)) return false;
    return true;
}
bool is_dol(View d) {                                 // first text section starts at 0x100, entry point in RAM
    return d.n > 0x100 && d.r32(0) == 0x100 && (d.r32(0x48) >> 24) == 0x80 && (d.r32(0xE0) >> 24) == 0x80;
}
size_t imet_at(View d) {                              // channel banners: header, then a U8 archive at +0x5C0
    for (size_t o : {0x40, 0x80}) if (d.tag(o, "IMET") && d.n > o + 0x5C4 && d.r32(o + 0x5C0) == 0x55AA382D) return o;
    return 0;
}

}  // namespace

void Converter::u8_archive(const std::string& path, View d, int depth) {
    size_t root = d.r32(4);
    u32 count = d.r32(root + 8);
    size_t strings = root + (size_t)count * 12;
    std::vector<std::pair<u32, std::string>> dirs = {{count, path}};
    std::set<std::string> taken;                      // FAT ignores case, the archive does not
    for (u32 i = 1; i < count; i++) {
        size_t o = root + i * 12;
        while (dirs.size() > 1 && i >= dirs.back().first) dirs.pop_back();
        std::string name = d.str(strings + d.r24(o + 1));
        std::string full = name == "." ? dirs.back().second : dirs.back().second + "/" + safe_name(name);
        while (name != "." && !taken.insert(lower(full)).second) full += "~";
        u32 a = d.r32(o + 4), b = d.r32(o + 8);
        if (d.r8(o)) dirs.push_back({b, full});
        else {
            try { run(full, b ? d.sub(a, b) : View(d.p, 0), depth + 1); }
            catch (const std::exception& e) { add(full, "?", "error", b, e.what()); }
        }
    }
}

void Converter::bres(const std::string& path, View d, int depth) {
    size_t root = d.r16(12);
    std::function<void(size_t, const std::string&, int)> group = [&](size_t g, const std::string& p, int level) {
        for (u32 i = 1, n = d.r32(g + 4); i <= n; i++) {
            size_t e = g + 8 + i * 16, at = g + d.r32(e + 12);
            std::string full = p + "/" + safe_name(d.str(g + d.r32(e + 8)));
            if (level == 0) group(at, full, 1);
            else run(full + "." + safe_name(lower(d.str(at, 4))), d.sub(at, d.r32(at + 4)), depth + 1);
        }
    };
    group(root + 8, path, 0);
}

void Converter::zip(const std::string& path, View d, int depth) {
    auto l16 = [&](size_t o) { return (u32)(d.r8(o) | d.r8(o + 1) << 8); };
    auto l32 = [&](size_t o) { return l16(o) | l16(o + 2) << 16; };
    size_t e = d.n >= 22 ? d.n - 22 : 0;              // end-of-central-directory record
    while (e && !d.tag(e, "PK\5\6")) e--;
    if (!d.tag(e, "PK\5\6")) throw Error("zip directory not found");
    size_t c = l32(e + 16);
    for (u32 i = 0, n = l16(e + 10); i < n; i++) {
        if (!d.tag(c, "PK\1\2")) throw Error("bad zip directory");
        u32 method = l16(c + 10), packed = l32(c + 20), size = l32(c + 24), nl = l16(c + 28), at = l32(c + 42);
        std::string name = d.str(c + 46, nl), full = path;
        c += 46 + nl + l16(c + 30) + l16(c + 32);
        if (name.empty() || name.back() == '/') continue;
        for (size_t a = 0, b; a <= name.size(); a = b + 1) { b = name.find('/', a); if (b == std::string::npos) b = name.size(); full += "/" + safe_name(name.substr(a, b - a)); }
        View src = d.sub(at + 30 + l16(at + 26) + l16(at + 28), packed);
        if (method == 0) { run(full, src, depth + 1); continue; }
        if (method != 8 || size > (48u << 20)) throw Error("unsupported zip entry " + name);
        Bytes out(size + 1);
        z_stream z{};
        z.next_in = (Bytef*)src.p; z.avail_in = packed; z.next_out = out.data(); z.avail_out = size + 1;
        if (inflateInit2(&z, -15) != Z_OK) throw Error("zlib failed");
        int rc = inflate(&z, Z_FINISH);
        inflateEnd(&z);
        if (rc != Z_STREAM_END || z.total_out != size) throw Error("corrupt zip entry " + name);
        run(full, View(out.data(), size), depth + 1);
    }
}

void Converter::run(const std::string& path, View d, int depth, const std::string& packing) {
    if (depth > 12) throw Error("archives nested too deeply");
    const std::string as = "assets/" + path;
    std::string f = "unknown", note = packing.empty() ? "" : "was " + packing;
    if (depth <= 3) log_(path);

    // ---- containers and wrappers
    if (d.n >= 32 && d.tag(0, "\x55\xAA\x38\x2D")) {
        try { u8_archive(path, d, depth); } catch (const std::exception& e) { out_.write("raw/" + path, d.p, d.n); add(path, "u8", "error", d.n, e.what()); }
        return;
    }
    if (size_t o = imet_at(d)) {
        Json j;
        j.obj().kv("format", "imet").kv("icon_size", d.r32(o + 12)).kv("banner_size", d.r32(o + 16)).kv("sound_size", d.r32(o + 20)).kv("flags", d.r32(o + 24));
        j.key("names").obj();
        for (int i = 0; i < 10; i++) {                // two 21-character lines per language
            size_t at = o + 28 + i * 84;
            j.key(kLang[i]).arr(true).v(utf16be(d, at, 42)).v(utf16be(d, at + 42, 42)).end();
        }
        j.end().end();
        out_.write(as + "/channel.json", j.s);
        out_.write("raw/" + path + "/imet.bin", d.p, o + 0x5C0);
        run(path, d.from(o + 0x5C0), depth + 1);
        return;
    }
    if (d.n > 32 && d.tag(0, "IMD5")) {
        run(path, d.from(32), depth + 1, packing);
        return;
    }
    {
        Bytes tmp;
        std::string kind;
        try { kind = decompress(d, tmp); }
        catch (const std::exception& e) { out_.write("raw/" + path, d.p, d.n); add(path, d.str(0, 4), "error", d.n, e.what()); return; }
        if (!kind.empty()) { run(path, View(tmp), depth + 1, packing.empty() ? kind : packing + "+" + kind); return; }
    }
    if (d.tag(0, "bres") || d.tag(0, "PK\3\4")) {
        bool z = d.p[0] == 'P';
        f = z ? "zip" : "brres";
        // The original goes beside the folder it unpacks into, so it needs another name.
        out_.write("raw/" + path + ".orig", d.p, d.n);
        try { z ? zip(path, d, depth) : bres(path, d, depth); add(path, f, "converted", d.n, note); } catch (const std::exception& e) { add(path, f, "error", d.n, e.what()); }
        return;
    }

    // ---- leaves: always keep the untouched original
    out_.write("raw/" + path, d.p, d.n);
    try {
        std::vector<std::string> warn;
        bool done = true;
        auto wave = [&](Wave w) {
            write_wav(out_, as + ".wav", w);
            Json j;
            j.obj().kv("source", path);
            wave_json(j, w);
            j.end();
            out_.write(as + ".json", j.s);
        };
        if (!d.n) f = "empty";
        else if (d.n >= 12 && d.r32(0) == 0x0020AF30) { f = "tpl"; convert_tpl(d, out_, as); }
        else if (d.tag(0, "RLYT")) { f = "brlyt"; out_.write(as + ".json", brlyt_json(d)); }
        else if (d.tag(0, "RLAN")) { f = "brlan"; out_.write(as + ".json", brlan_json(d)); }
        else if (d.tag(0, "RFNT") || d.tag(0, "RFNA")) { f = d.tag(0, "RFNA") ? "brfna" : "brfnt"; convert_brfnt(d, out_, as); }
        else if (d.tag(0, "MESGbmg1")) { f = "bmg"; out_.write(as + ".json", bmg_json(d)); }
        else if (d.tag(0, "RSAR")) { f = "brsar"; convert_brsar(d, out_, as, warn); }
        else if (d.tag(0, "RSTM")) { f = "brstm"; wave(parse_rstm(d)); }
        else if (d.tag(0, "RWAV")) { f = "brwav"; wave(parse_rwav(d)); }
        else if (d.tag(0, "BNS ")) { f = "bns"; wave(parse_bns(d)); }
        else if (d.tag(0, "TEX0")) { f = "tex0"; convert_tex0(d, out_, as); }
        else if (ends_with(lower(path), ".bwav") && d.n % 2 == 0) {
            // Wii Remote speaker sounds: bare big-endian PCM16 at the speaker's 6 kHz
            f = "bwav";
            Wave w;
            w.rate = 6000;
            w.ch.resize(1);
            for (size_t i = 0; i < d.n; i += 2) w.ch[0].push_back(d.rs16(i));
            wave(w);
        } else if (d.n > 2 && d.r16(0) == 0xFEFF && d.n % 2 == 0) { f = "utf16-text"; out_.write(as, utf16be(d, 2, d.n - 2, false)); }
        else done = false;
        if (done) {
            for (size_t i = 0; i < warn.size(); i++) note += (note.empty() ? "" : "; ") + warn[i];
            add(path, f, warn.empty() ? "converted" : "partial", d.n, note);
            return;
        }
        // Already usable as they are.
        const char* plain = d.tag(0, "\x89PNG") ? "png" : d.tag(0, "\xFF\xD8\xFF") ? "jpeg" : d.tag(0, "GIF8") ? "gif" : d.tag(0, "RIFF") ? "riff" : d.tag(0, "ttcf") || (d.n > 12 && d.r32(0) == 0x00010000 && d.r16(4) && d.r16(4) < 64 && d.r8(12) >= 32) ? "truetype" : is_dol(d) ? "dol" : is_text(d) ? "text" : nullptr;
        if (plain) { out_.write(as, d.p, d.n); add(path, plain, "copied", d.n, note); return; }
        bool ascii = d.n >= 4;
        for (int i = 0; ascii && i < 4; i++) ascii = d.p[i] >= 32 && d.p[i] < 127;
        add(path, ascii ? d.str(0, 4) : "hex:" + d.hex(0, d.n < 8 ? d.n : 8), "raw_only", d.n, note);
    } catch (const std::exception& e) {
        add(path, f, "error", d.n, e.what());
    }
}

std::string menu_version_name(int v) {
    static const std::map<int, const char*> n = {{1, "1.0"}, {2, "1.0"}, {3, "2.0"}, {4, "2.0"}, {5, "2.1"}, {6, "2.2"}, {7, "3.0"}, {8, "3.1"}, {9, "3.2"},
        {10, "3.3"}, {11, "3.3"}, {12, "3.4"}, {13, "4.0"}, {14, "4.1"}, {15, "4.2"}, {16, "4.3"}, {17, "4.3"}, {19, "vWii"}};
    auto i = n.find(v >> 5);
    int r = v & 31;
    std::string s = v == 390 ? "3.5" : v == 64 ? "1.0" : i == n.end() ? "unknown" : i->second;
    return s + (r == 0 ? "J" : r == 1 ? "U" : r == 2 ? "E" : r == 6 ? "K" : "") + fmt(" (v%d)", v);
}

void write_manifest(Sink& out, const Converter& c, const std::string& head, Summary& s) {
    std::map<std::string, std::map<std::string, int>> by;
    for (const Record& r : c.records) {
        by[r.status][r.status == "raw_only" ? (r.path.rfind('.') == std::string::npos ? "" : r.path.substr(r.path.rfind('.'))) + " " + r.format : r.format]++;
        (r.status == "converted" ? s.converted : r.status == "partial" ? s.partial : r.status == "copied" ? s.copied : r.status == "raw_only" ? s.raw_only : s.errors)++;
    }
    Json j;
    j.obj().kv("tool", "MeNeWii asset extractor 1.0");
    if (!head.empty()) j.key("title").raw(head);
    j.key("summary").obj();
    for (auto& a : by) { j.key(a.first).obj(); for (auto& b : a.second) j.kv(b.first.c_str(), b.second); j.end(); }
    j.end().key("files").arr();
    for (const Record& r : c.records) {
        j.obj().kv("path", r.path).kv("format", r.format).kv("size", (u32)r.size).kv("status", r.status);
        if (!r.note.empty()) j.kv("note", r.note);
        j.end();
    }
    j.end().end();
    out.write("manifest.json", j.s);
}

Summary extract_all(Nand& nand, Sink& out, bool channels, Log log) {
    Summary s;
    Converter conv(out, log);
    Bytes cmap;
    nand.read("/shared1/content.map", cmap);

    // Reads one content listed in a title's TMD, following shared contents by hash.
    auto load = [&](const std::string& dir, View tmd, u32 i, Bytes& data, bool& hash_ok) {
        size_t o = 0x1E4 + i * 36;
        bool shared = tmd.r16(o + 6) & 0x8000;
        std::string p = dir + fmt("/content/%08x.app", (unsigned)tmd.r32(o));
        if (shared) {
            p.clear();
            for (size_t m = 0; m + 28 <= cmap.size(); m += 28)
                if (!std::memcmp(&cmap[m + 8], tmd.p + o + 16, 20)) p = "/shared1/" + std::string((const char*)&cmap[m], 8) + ".app";
            if (p.empty()) return false;
        }
        data.clear();
        if (!nand.read(p, data)) return false;
        u8 h[20];
        size_t real = (size_t)tmd.r64(o + 8);
        if (data.size() > real) data.resize(real);    // drop padding
        sha1(data.data(), data.size(), h);
        hash_ok = !std::memcmp(h, tmd.p + o + 16, 20);
        return true;
    };

    const std::string menu = "/title/00000001/00000002";
    Bytes tb;
    if (!nand.read(menu + "/content/title.tmd", tb)) throw Error("cannot read the System Menu's title.tmd");
    View tmd(tb);
    int ver = tmd.r16(0x1DC);
    u32 n = tmd.r16(0x1DE), boot = tmd.r16(0x1E0);
    s.version = menu_version_name(ver);
    log("System Menu " + s.version + fmt(", %u contents", (unsigned)n));
    out.write("raw/system_menu/title.tmd", tb);

    Json j;
    j.obj().kv("title_id", "00000001-00000002").kv("version", ver).kv("version_name", s.version).kv("ios", tmd.r32(0x188)).key("contents").arr();
    for (u32 i = 0; i < n; i++) {
        size_t o = 0x1E4 + i * 36;
        std::string id = fmt("%08x", (unsigned)tmd.r32(o));
        bool ok = false;
        Bytes data;
        j.obj().kv("id", id).kv("index", (int)tmd.r16(o + 4)).kv("shared", (tmd.r16(o + 6) & 0x8000) != 0).kv("boot", tmd.r16(o + 4) == boot).kv("size", tmd.r32(o + 12)).kv("sha1", tmd.hex(o + 16, 20));
        s.contents++;
        if (!load(menu, tmd, i, data, ok)) { s.missing++; j.kv("status", "missing").end(); log("MISSING content " + id); continue; }
        if (!ok) { s.bad_hash++; log("hash mismatch in " + id + " (themed menu?)"); }
        j.kv("status", ok ? "verified" : "modified").end();
        out.write("raw/system_menu/" + id + ".app", data);
        size_t before = conv.records.size();
        // A content that is itself a single file keeps an .app name so that it cannot
        // clash with the folder an archive unpacks into.
        bool archive = View(data).tag(0, "\x55\xAA\x38\x2D") || imet_at(View(data));
        try { conv.run("system_menu/" + id + (archive ? "" : ".app"), View(data)); }
        catch (const std::exception& e) { conv.records.push_back({"system_menu/" + id, "?", "error", e.what(), data.size()}); }
        log(fmt("  %s: %u files", id.c_str(), (unsigned)(conv.records.size() - before)));
    }
    j.end();

    if (channels) {                                   // icon + banner + jingle of every installed channel
        j.key("channels").arr();
        for (const char* hi : {"00010001", "00010002", "00010008"}) {
          std::vector<std::string> ids = nand.list(std::string("/title/") + hi);
          std::sort(ids.begin(), ids.end());          // same output whatever order the file system uses
          for (const std::string& lo : ids) {
            std::string dir = std::string("/title/") + hi + "/" + lo;
            Bytes t, data;
            if (lo.size() != 8 || !nand.read(dir + "/content/title.tmd", t)) continue;
            try {
                View v(t);
                std::string code;
                for (int k = 0; k < 4; k++) code += (char)std::strtoul(lo.substr(k * 2, 2).c_str(), nullptr, 16);
                for (u32 i = 0; i < v.r16(0x1DE); i++) {
                    if (v.r16(0x1E4 + i * 36 + 4) != 0) continue;    // content index 0 is the banner
                    bool ok = false;
                    if (!load(dir, v, i, data, ok) || !imet_at(View(data))) break;
                    std::string p = "channels/" + std::string(hi) + "-" + safe_name(code);
                    j.obj().kv("title_id", std::string(hi) + "-" + lo).kv("code", code).kv("version", (int)v.r16(0x1DC)).kv("path", p).end();
                    conv.run(p, View(data));
                    break;
                }
            } catch (const std::exception& e) { conv.records.push_back({dir, "?", "error", e.what(), 0}); }
          }
        }
        j.end();
    }
    j.end();
    log("Writing manifest");
    write_manifest(out, conv, j.s, s);
    return s;
}

}  // namespace mnw
