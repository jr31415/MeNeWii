// BRFNT / BRFNA fonts -> glyph sheets (PNG) + metrics and character map (JSON).
#include "compress.h"
#include "formats.h"
#include "image.h"

namespace mnw {

void convert_brfnt(View d, Sink& out, const std::string& path) {
    // Section offsets stored in a font point just past the 8-byte section header.
    size_t finf = 0, p = d.r16(12);
    std::string sections;
    for (u32 i = 0, n = d.r16(14); i < n; i++) {
        if (d.tag(p, "FINF")) finf = p + 8;
        sections += (i ? " " : "") + d.str(p, 4);
        u32 sz = d.r32(p + 4);
        if (sz < 8) throw Error("bad font section");
        p += sz;
    }
    if (!finf) throw Error("font has no FINF section");
    size_t g = d.r32(finf + 8), w = d.r32(finf + 12), m = d.r32(finf + 16);

    Json j;
    j.obj().kv("source", path).kv("sections", sections);
    j.kv("line_feed", (int)d.rs8(finf + 1)).kv("height", (int)d.r8(finf + 20)).kv("width", (int)d.r8(finf + 21)).kv("ascent", (int)d.r8(finf + 22));
    static const char* const enc[] = {"utf8", "utf16", "sjis", "cp1252"};
    u32 e = d.r8(finf + 7);
    j.kv("encoding", e < 4 ? enc[e] : "unknown").kv("alternate_glyph", (int)d.r16(finf + 2));
    j.key("default_width").arr(true).v((int)d.rs8(finf + 4)).v((int)d.r8(finf + 5)).v((int)d.rs8(finf + 6)).end();

    int cw = d.r8(g), ch = d.r8(g + 1), sheets = d.r16(g + 8), f = d.r16(g + 10);
    int per_row = d.r16(g + 12), rows = d.r16(g + 14), sw = d.r16(g + 16), sh = d.r16(g + 18);
    u32 size = d.r32(g + 4);
    size_t img = d.r32(g + 20);
    bool packed = f & 0x8000;
    f &= 0x7FFF;
    j.kv("cell_width", cw).kv("cell_height", ch).kv("cell_pitch_x", cw + 1).kv("cell_pitch_y", ch + 1);
    j.kv("baseline", (int)d.rs8(g + 2)).kv("max_char_width", (int)d.r8(g + 3));
    j.kv("glyphs_per_row", per_row).kv("rows_per_sheet", rows).kv("sheet_width", sw).kv("sheet_height", sh);
    j.kv("format", gx_format_name(f)).kv("compressed_sheets", packed);
    j.key("sheets").arr();
    std::vector<std::string> errors;
    for (int i = 0; i < sheets; i++) {
        try {
            Bytes tmp;
            View src;
            if (packed) {                             // archive fonts: u32 length + Huffman block
                u32 len = d.r32(img);
                View z = d.sub(img + 4, len);
                img += 4 + len;
                tmp = (z.r8(0) & 0xF0) == 0x20 ? huffman(z) : lz(z);
                src = View(tmp);
            } else { src = d.sub(img, size); img += size; }
            std::string name = path + fmt(".sheet%02d.png", i);
            out.write(name, png(gx_decode(f, sw, sh, src)));
            j.v(name.substr(name.rfind('/') + 1));
        } catch (const std::exception& x) { j.null(); errors.push_back(fmt("sheet %d: %s", i, x.what())); if (packed) break; }
    }
    j.end();

    j.key("widths").arr();                            // glyph index range -> [left, glyph width, advance]
    for (int guard = 0; w && guard < 4096; guard++) {
        u32 a = d.r16(w), b = d.r16(w + 2);
        j.obj().kv("first", a).kv("last", b).key("values").arr(true);
        for (u32 i = 0; b >= a && i <= b - a; i++) j.arr(true).v((int)d.rs8(w + 8 + i * 3)).v((int)d.r8(w + 9 + i * 3)).v((int)d.rs8(w + 10 + i * 3)).end();
        j.end().end();
        w = d.r32(w + 4);
    }
    j.end().key("char_map").obj();                    // hex character code -> glyph index
    for (int guard = 0; m && guard < 4096; guard++) {
        u32 a = d.r16(m), b = d.r16(m + 2), method = d.r16(m + 4);
        if (method == 0) { u32 off = d.r16(m + 12); for (u32 c = a; c <= b; c++) j.kv(fmt("%04x", (unsigned)c).c_str(), (c - a + off) & 0xFFFF); }
        else if (method == 1) { for (u32 c = a; c <= b; c++) { u32 x = d.r16(m + 12 + (c - a) * 2); if (x != 0xFFFF) j.kv(fmt("%04x", (unsigned)c).c_str(), x); } }
        else if (method == 2) { for (u32 i = 0, n = d.r16(m + 12); i < n; i++) { u32 x = d.r16(m + 16 + i * 4); if (x != 0xFFFF) j.kv(fmt("%04x", d.r16(m + 14 + i * 4)).c_str(), x); } }
        else errors.push_back(fmt("unknown character map method %u", (unsigned)method));
        m = d.r32(m + 8);
    }
    j.end();
    if (!errors.empty()) { j.key("errors").arr(); for (auto& x : errors) j.v(x); j.end(); }
    j.end();
    out.write(path + ".json", j.s);
    if (!errors.empty()) throw Error(errors[0]);
}

std::string bmg_json(View d) {
    u32 enc = d.r8(16);                               // 1 cp1252, 2 UTF-16, 3 Shift-JIS, 4 UTF-8
    size_t p = 32, inf = 0, dat = 0, mid = 0;
    std::string sections;
    for (u32 i = 0, n = d.r32(12); i < n && p + 8 <= d.n; i++) {
        if (d.tag(p, "INF1")) inf = p;
        else if (d.tag(p, "DAT1")) dat = p;
        else if (d.tag(p, "MID1")) mid = p;
        sections += (i ? " " : "") + d.str(p, 4);
        u32 sz = d.r32(p + 4);
        if (sz < 8) throw Error("bad BMG section");
        p += sz;
    }
    if (!inf || !dat) throw Error("BMG without INF1/DAT1");
    u32 count = d.r16(inf + 8), es = d.r16(inf + 10);
    Json j;
    static const char* const en[] = {"unknown", "cp1252", "utf16", "sjis", "utf8"};
    j.obj().kv("format", "bmg").kv("encoding", enc < 5 ? en[enc] : "unknown").kv("sections", sections).key("messages").arr();
    for (u32 i = 0; i < count; i++) {
        size_t e = inf + 16 + i * es, t = dat + 8 + d.r32(e);
        j.obj().kv("index", i);
        if (mid && i < d.r16(mid + 8)) j.kv("id", d.r32(mid + 16 + i * 4));
        std::string s;
        if (enc == 2) for (;;) {                      // 0x1A escapes embed colours, icons, variables
            u32 c = d.r16(t);
            if (!c) break;
            if (c == 0x1A) { u32 len = d.r8(t + 2); if (len < 4) break; s += "{" + d.hex(t + 2, len - 2) + "}"; t += len; continue; }
            u32 lo = c >= 0xD800 && c < 0xDC00 ? d.r16(t + 2) : 0;
            if (lo) { put_utf8(s, 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00)); t += 4; }
            else { put_utf8(s, c); t += 2; }
        } else for (u8 c; (c = d.r8(t)); ) {
            if (c == 0x1A) { u32 len = d.r8(t + 1); if (len < 2) break; s += "{" + d.hex(t + 1, len - 1) + "}"; t += len; continue; }
            if (enc == 1 && c >= 0x80) put_utf8(s, c); else s += (char)c;
            t++;
        }
        j.kv("text", s);
        if (es > 4) j.kv("attributes", d.hex(e + 4, es - 4));
        j.end();
    }
    j.end().end();
    return j.s;
}

}  // namespace mnw
