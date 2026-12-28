// BRLYT (layout) and BRLAN (animation) -> JSON. Lossless by design: anything not
// understood is emitted as hex instead of being dropped.
#include "formats.h"

namespace mnw {
namespace {

u32 bits(u32 v, int pos, int n) { return v >> pos & ((1u << n) - 1); }

template <size_t N> std::string pick(const char* const (&t)[N], u32 i) {
    return i < N ? t[i] : fmt("unknown_%u", (unsigned)i);
}

const char* const kWrap[] = {"clamp", "repeat", "mirror"};
const char* const kMin[] = {"near", "linear", "near_mip_near", "lin_mip_near", "near_mip_lin", "lin_mip_lin"};
const char* const kMag[] = {"near", "linear"};
const char* const kH[] = {"left", "center", "right"};
const char* const kV[] = {"top", "center", "bottom"};
const char* const kBlendType[] = {"none", "blend", "logic", "subtract"};
const char* const kSrc[] = {"zero", "one", "dst_color", "inv_dst_color", "src_alpha", "inv_src_alpha", "dst_alpha", "inv_dst_alpha"};
const char* const kDst[] = {"zero", "one", "src_color", "inv_src_color", "src_alpha", "inv_src_alpha", "dst_alpha", "inv_dst_alpha"};
const char* const kLogic[] = {"clear", "and", "rev_and", "copy", "inv_and", "noop", "xor", "or", "nor", "equiv", "inv", "rev_or", "inv_copy", "inv_or", "nand", "set"};
const char* const kComp[] = {"never", "less", "equal", "lequal", "greater", "nequal", "gequal", "always"};
const char* const kAop[] = {"and", "or", "xor", "xnor"};
const char* const kCc[] = {"cprev", "aprev", "c0", "a0", "c1", "a1", "c2", "a2", "texc", "texa", "rasc", "rasa", "one", "half", "konst", "zero"};
const char* const kCa[] = {"aprev", "a0", "a1", "a2", "texa", "rasa", "konst", "zero"};
const char* const kReg[] = {"prev", "reg0", "reg1", "reg2"};
const char* const kBias[] = {"zero", "add_half", "sub_half"};
const char* const kScale[] = {"1", "2", "4", "1/2"};
const char* const kFlip[] = {"none", "flip_u", "flip_v", "rot90", "rot180", "rot270"};

std::string tev_op(u32 op) {
    static const char* const cmp[] = {"comp_r8_gt", "comp_r8_eq", "comp_gr16_gt", "comp_gr16_eq", "comp_bgr24_gt", "comp_bgr24_eq", "comp_rgb8_gt", "comp_rgb8_eq"};
    return op == 0 ? "add" : op == 1 ? "sub" : op >= 8 ? cmp[op & 7] : fmt("unknown_%u", (unsigned)op);
}
std::string swap4(u32 b) {
    static const char c[] = "rgba";
    std::string s;
    for (int i = 0; i < 4; i++) s += c[bits(b, i * 2, 2)];
    return s;
}

struct Lyt {
    View d;                       // whole file
    Json j;
    std::vector<std::string> textures, fonts, materials;

    static std::string name_of(const std::vector<std::string>& v, u32 i) { return i < v.size() ? v[i] : ""; }

    void name_list(View s, std::vector<std::string>& out) {
        u32 n = s.r16(8);
        for (u32 i = 0; i < n; i++) out.push_back(s.str(12 + s.r32(12 + i * 8)));
    }

    void srt(View s, size_t o) {
        j.obj().floats("translate", s, o, 2).kv("rotate", s.rf(o + 8)).floats("scale", s, o + 12, 2).end();
    }

    void tev_stage(View s, size_t o) {
        u32 b[16];
        for (int i = 0; i < 16; i++) b[i] = s.r8(o + i);
        j.obj();
        j.kv("tex_coord", b[0]).kv("color_channel", b[1]).kv("tex_map", bits(b[3], 0, 1) << 8 | b[2]);
        j.kv("ras_swap", bits(b[3], 1, 2)).kv("tex_swap", bits(b[3], 3, 2));
        j.key("color").obj().key("in").arr(true);
        for (u32 v : {b[4] & 15, b[4] >> 4, b[5] & 15, b[5] >> 4}) j.v(pick(kCc, v));
        j.end().kv("op", tev_op(bits(b[6], 0, 4))).kv("bias", pick(kBias, bits(b[6], 4, 2))).kv("scale", pick(kScale, bits(b[6], 6, 2)));
        j.kv("clamp", bits(b[7], 0, 1) != 0).kv("out", pick(kReg, bits(b[7], 1, 2))).kv("konst_sel", bits(b[7], 3, 5)).end();
        j.key("alpha").obj().key("in").arr(true);
        for (u32 v : {b[8] & 15, b[8] >> 4, b[9] & 15, b[9] >> 4}) j.v(pick(kCa, v));
        j.end().kv("op", tev_op(bits(b[10], 0, 4))).kv("bias", pick(kBias, bits(b[10], 4, 2))).kv("scale", pick(kScale, bits(b[10], 6, 2)));
        j.kv("clamp", bits(b[11], 0, 1) != 0).kv("out", pick(kReg, bits(b[11], 1, 2))).kv("konst_sel", bits(b[11], 3, 5)).end();
        j.key("indirect").obj().kv("stage", bits(b[12], 0, 2)).kv("bias", bits(b[13], 0, 3)).kv("matrix", bits(b[13], 3, 4));
        j.kv("wrap_s", bits(b[14], 0, 3)).kv("wrap_t", bits(b[14], 3, 3)).kv("format", bits(b[15], 0, 2));
        j.kv("add_prev", bits(b[15], 2, 1) != 0).kv("utc_lod", bits(b[15], 3, 1) != 0).kv("alpha", bits(b[15], 4, 2)).end();
        j.kv("raw", s.hex(o, 16)).end();
    }

    void material(View s, size_t o, size_t end) {
        std::string name = s.str(o, 20);
        materials.push_back(name);
        j.obj().kv("name", name);
        j.key("tev_colors").arr();                    // signed 10-bit, may lie outside 0..255
        for (int i = 0; i < 3; i++) { j.arr(true); for (int k = 0; k < 4; k++) j.v((int)s.rs16(o + 20 + i * 8 + k * 2)); j.end(); }
        j.end().key("tev_konst").arr();
        for (int i = 0; i < 4; i++) { j.arr(true); for (int k = 0; k < 4; k++) j.v((int)s.r8(o + 44 + i * 4 + k)); j.end(); }
        j.end();
        u32 r = s.r32(o + 0x3C);
        j.kv("resource_bits", fmt("0x%08x", (unsigned)r));
        size_t p = o + 0x40;

        j.key("tex_maps").arr();
        for (u32 i = 0; i < bits(r, 0, 4); i++, p += 4) {
            u32 t = s.r16(p), ws = s.r8(p + 2), wt = s.r8(p + 3);
            j.obj().kv("texture", t).kv("texture_name", name_of(textures, t));
            j.kv("wrap_s", pick(kWrap, ws & 3)).kv("wrap_t", pick(kWrap, wt & 3));
            // filters are stored relative to GX_LINEAR so that 0 means "linear"
            j.kv("min_filter", pick(kMin, (bits(ws, 2, 3) + 1) & 7)).kv("mag_filter", pick(kMag, (bits(wt, 2, 1) + 1) & 1)).end();
        }
        j.end().key("tex_srts").arr();
        for (u32 i = 0; i < bits(r, 4, 4); i++, p += 20) srt(s, p);
        j.end().key("tex_coord_gens").arr();
        for (u32 i = 0; i < bits(r, 8, 4); i++, p += 4)
            j.obj().kv("type", (int)s.r8(p)).kv("source", (int)s.r8(p + 1)).kv("matrix", (int)s.r8(p + 2)).end();
        j.end();
        if (bits(r, 25, 1)) { j.key("channel_control").obj().kv("color_source", s.r8(p) ? "vertex" : "register").kv("alpha_source", s.r8(p + 1) ? "vertex" : "register").end(); p += 4; }
        if (bits(r, 27, 1)) { j.bytes("material_color", s, p, 4); p += 4; }
        if (bits(r, 12, 1)) { j.key("tev_swap_table").arr(true); for (int i = 0; i < 4; i++) j.v(swap4(s.r8(p + i))); j.end(); p += 4; }
        j.key("indirect_srts").arr();
        for (u32 i = 0; i < bits(r, 13, 2); i++, p += 20) srt(s, p);
        j.end().key("indirect_stages").arr();
        for (u32 i = 0; i < bits(r, 15, 3); i++, p += 4)
            j.obj().kv("tex_coord", (int)s.r8(p)).kv("tex_map", (int)s.r8(p + 1)).kv("scale_s", (int)s.r8(p + 2)).kv("scale_t", (int)s.r8(p + 3)).end();
        j.end().key("tev_stages").arr();
        for (u32 i = 0; i < bits(r, 18, 5); i++, p += 16) tev_stage(s, p);
        j.end();
        if (bits(r, 23, 1)) {
            u32 c = s.r8(p);
            j.key("alpha_compare").obj().kv("comp0", pick(kComp, c & 15)).kv("ref0", (int)s.r8(p + 2)).kv("op", pick(kAop, s.r8(p + 1)));
            j.kv("comp1", pick(kComp, c >> 4)).kv("ref1", (int)s.r8(p + 3)).end();
            p += 4;
        }
        if (bits(r, 24, 1)) {
            j.key("blend").obj().kv("type", pick(kBlendType, s.r8(p))).kv("src", pick(kSrc, s.r8(p + 1)));
            j.kv("dst", pick(kDst, s.r8(p + 2))).kv("logic_op", pick(kLogic, s.r8(p + 3))).end();
            p += 4;
        }
        if (p > end) throw Error("material '" + name + "' overruns its slot: format mismatch");
        if (p < end) j.kv("trailing", s.hex(p, end - p));
        j.end();
    }

    void mat1(View s) {
        u32 n = s.r16(8);
        std::vector<u32> off;
        for (u32 i = 0; i < n; i++) off.push_back(s.r32(12 + i * 4));
        j.key("materials").arr();
        for (u32 i = 0; i < n; i++) {
            size_t end = s.n;
            for (u32 o : off) if (o > off[i] && o < end) end = o;
            material(s, off[i], end);
        }
        j.end();
    }

    void colors(View s, size_t o) {
        j.key("vertex_colors").obj();
        const char* c[] = {"top_left", "top_right", "bottom_left", "bottom_right"};
        for (int i = 0; i < 4; i++) j.bytes(c[i], s, o + i * 4, 4);
        j.end();
    }
    void mat_ref(u32 m, const char* k = "material") { j.kv(k, m).kv(fmt("%s_name", k).c_str(), name_of(materials, m)); }
    void uvs(View s, size_t o, u32 n) {
        j.key("tex_coords").arr();                    // each: TL, TR, BL, BR as [u, v]
        for (u32 i = 0; i < n; i++, o += 32) {
            j.arr(true);
            for (int k = 0; k < 4; k++) j.arr(true).v(s.rf(o + k * 8)).v(s.rf(o + k * 8 + 4)).end();
            j.end();
        }
        j.end();
    }

    void pane(View s, const std::string& kind) {
        u32 flag = s.r8(8), pos = s.r8(9);
        j.kv("type", kind == "pan1" ? "pane" : kind == "pic1" ? "picture" : kind == "txt1" ? "textbox" : kind == "wnd1" ? "window" : "bounding");
        j.kv("name", s.str(12, 16)).kv("user_data", s.str(28, 8));
        j.kv("visible", (flag & 1) != 0).kv("influenced_alpha", (flag & 2) != 0).kv("location_adjust", (flag & 4) != 0).kv("flags", flag);
        j.kv("origin_x", pick(kH, pos % 3)).kv("origin_y", pick(kV, pos / 3)).kv("alpha", (int)s.r8(10));
        j.floats("translate", s, 0x24, 3).floats("rotate", s, 0x30, 3).floats("scale", s, 0x3C, 2).floats("size", s, 0x44, 2);
        const size_t e = 0x4C;
        if (kind == "pic1") {
            colors(s, e);
            mat_ref(s.r16(e + 16));
            uvs(s, e + 20, s.r8(e + 18));
        } else if (kind == "txt1") {
            u32 buf = s.r16(e), len = s.r16(e + 2), font = s.r16(e + 6), tp = s.r8(e + 8), to = s.r32(e + 12);
            j.kv("text", len && to ? utf16be(s, to, len) : std::string()).kv("buffer_bytes", buf).kv("string_bytes", len);
            mat_ref(s.r16(e + 4));
            j.kv("font", font).kv("font_name", name_of(fonts, font));
            j.kv("text_align_x", pick(kH, tp % 3)).kv("text_align_y", pick(kV, tp / 3)).kv("line_align", (int)s.r8(e + 9));
            j.bytes("color_top", s, e + 16, 4).bytes("color_bottom", s, e + 20, 4).floats("font_size", s, e + 24, 2);
            j.kv("char_space", s.rf(e + 32)).kv("line_space", s.rf(e + 36));
        } else if (kind == "wnd1") {
            j.key("inflation").obj().kv("left", s.rf(e)).kv("right", s.rf(e + 4)).kv("top", s.rf(e + 8)).kv("bottom", s.rf(e + 12)).end();
            u32 frames = s.r8(e + 16), c = s.r32(e + 20), f = s.r32(e + 24);
            j.key("content").obj();
            colors(s, c);
            mat_ref(s.r16(c + 16));
            uvs(s, c + 20, s.r8(c + 18));
            j.end().key("frames").arr();              // order: LT, RT, LB, RB, L, R, T, B
            for (u32 i = 0; i < frames; i++) {
                u32 o = s.r32(f + i * 4);
                j.obj();
                mat_ref(s.r16(o));
                j.kv("flip", pick(kFlip, s.r8(o + 2))).end();
            }
            j.end();
        }
    }

    void user_data(View s) {
        u32 n = s.r16(8);
        j.key("user_data_ext").arr();
        for (u32 i = 0; i < n; i++) {
            size_t e = 12 + i * 12;
            u32 cnt = s.r16(e + 8), t = s.r8(e + 10), at = e + s.r32(e + 4);
            j.obj().kv("name", s.str(e + s.r32(e))).key("value");
            if (t == 0) j.v(s.str(at, cnt));
            else { j.arr(true); for (u32 k = 0; k < cnt; k++) t == 1 ? j.v((int)s.rs32(at + k * 4)) : j.v(s.rf(at + k * 4)); j.end(); }
            j.end();
        }
        j.end();
    }

    std::string run() {
        size_t p = d.r16(12);
        u32 n = d.r16(14);
        std::vector<std::string> unknown;
        // Open JSON scopes mirror the pas1/pae1 and grs1/gre1 nesting of the file.
        enum Phase { kHead, kPanes, kGroups } ph = kHead;
        bool pane_open = false, group_open = false;
        int depth = 0;
        j.obj().kv("format", "brlyt").kv("version", (int)d.r16(6));
        for (u32 i = 0; i < n; i++) {
            std::string tag = d.sub(p, 4).str(0, 4);
            View s = d.sub(p, d.r32(p + 4));
            if (s.n < 8) throw Error("bad section size");
            p += s.n;
            bool is_pane = tag == "pan1" || tag == "pic1" || tag == "txt1" || tag == "wnd1" || tag == "bnd1";
            if (tag == "lyt1") j.kv("centered", s.r8(8) != 0).floats("size", s, 12, 2);
            else if (tag == "txl1") { name_list(s, textures); j.key("textures").arr(); for (auto& t : textures) j.v(t); j.end(); }
            else if (tag == "fnl1") { name_list(s, fonts); j.key("fonts").arr(); for (auto& t : fonts) j.v(t); j.end(); }
            else if (tag == "mat1") mat1(s);
            else if (is_pane) {
                if (ph == kHead) { j.key("panes").arr(); ph = kPanes; }
                if (pane_open) j.end();
                j.obj();
                pane_open = true;
                pane(s, tag);
            } else if (tag == "usd1" && pane_open) user_data(s);
            else if (tag == "pas1") { if (!pane_open) throw Error("pas1 without a pane"); j.key("children").arr(); pane_open = false; depth++; }
            else if (tag == "pae1") { if (depth-- <= 0) throw Error("unbalanced pae1"); if (pane_open) j.end(); j.end(); pane_open = true; }
            else if (tag == "grp1") {
                if (ph == kPanes) { if (pane_open) j.end(); pane_open = false; j.end(); }
                if (ph != kGroups) { j.key("groups").arr(); ph = kGroups; }
                if (group_open) j.end();
                j.obj().kv("name", s.str(8, 16)).key("panes").arr();
                for (u32 k = 0; k < s.r16(24); k++) j.v(s.str(28 + k * 16, 16));
                j.end();
                group_open = true;
            } else if (tag == "grs1") { j.key("children").arr(); group_open = false; }
            else if (tag == "gre1") { if (group_open) j.end(); j.end(); group_open = true; }
            else unknown.push_back(tag + ":" + s.hex(0, s.n));
        }
        if (depth) throw Error("unbalanced pas1");
        if (pane_open || group_open) j.end();
        if (ph != kHead) j.end();
        if (!unknown.empty()) { j.key("unknown_sections").arr(); for (auto& u : unknown) j.v(u); j.end(); }
        j.end();
        return j.s;
    }
};

std::string rgba_target(const char* base, u32 t) {
    static const char* c[] = {"r", "g", "b", "a"};
    return fmt("%s.%s", base, c[t & 3]);
}

std::string target_name(const std::string& k, u32 t) {
    std::string kk = k.substr(2);                     // "RLPA" -> "PA"
    if (kk == "PA") {
        static const char* const n[] = {"translate.x", "translate.y", "translate.z", "rotate.x", "rotate.y", "rotate.z", "scale.x", "scale.y", "size.w", "size.h"};
        return pick(n, t);
    }
    if (kk == "TS" || kk == "IM") {
        static const char* const n[] = {"translate.s", "translate.t", "rotate", "scale.s", "scale.t"};
        return pick(n, t);
    }
    if (kk == "VI") return "visible";
    if (kk == "TP") return "texture";                 // value indexes "textures"
    if (kk == "VC") {
        static const char* const v[] = {"top_left", "top_right", "bottom_left", "bottom_right"};
        return t < 16 ? rgba_target(v[t / 4], t) : t == 16 ? "pane_alpha" : fmt("unknown_%u", (unsigned)t);
    }
    if (kk == "MC") {
        if (t < 4) return rgba_target("material_color", t);
        if (t < 16) return rgba_target(fmt("tev_color%u", (unsigned)(t - 4) / 4).c_str(), t);
        if (t < 32) return rgba_target(fmt("tev_konst%u", (unsigned)(t - 16) / 4).c_str(), t);
    }
    return fmt("unknown_%u", (unsigned)t);
}

const char* kind_name(const std::string& k) {
    std::string kk = k.substr(2);
    return kk == "PA" ? "pane_srt" : kk == "VI" ? "visibility" : kk == "VC" ? "vertex_color" : kk == "MC" ? "material_color"
         : kk == "TS" ? "texture_srt" : kk == "TP" ? "texture_pattern" : kk == "IM" ? "indirect_srt" : "unknown";
}

}  // namespace

std::string brlyt_json(View d) {
    Lyt l;
    l.d = d;
    return l.run();
}

std::string brlan_json(View d) {
    Json j;
    j.obj().kv("format", "brlan").kv("version", (int)d.r16(6)).kv("fps", 60);
    size_t p = d.r16(12);
    u32 n = d.r16(14);
    std::vector<std::string> unknown;
    for (u32 i = 0; i < n; i++) {
        std::string tag = d.sub(p, 4).str(0, 4);
        View s = d.sub(p, d.r32(p + 4));
        if (s.n < 8) throw Error("bad section size");
        p += s.n;
        if (tag == "pat1") {                          // which layout groups this clip binds to
            u32 groups = s.r16(10), name = s.r32(12), go = s.r32(16);
            j.key("tag").obj().kv("name", s.str(name)).kv("order", (int)s.r16(8));
            j.kv("start_frame", (int)s.rs16(20)).kv("end_frame", (int)s.rs16(22)).kv("child_binding", s.r8(24) != 0);
            j.key("groups").arr();
            size_t stride = 20;
            for (u32 g = 0; g < groups; g++) j.v(s.str(go + g * stride, 16));
            j.end().end();
        } else if (tag == "pai1") {
            u32 files = s.r16(12), conts = s.r16(14), co = s.r32(16);
            j.kv("frames", (int)s.r16(8)).kv("loop", s.r8(10) != 0);
            j.key("textures").arr();
            for (u32 f = 0; f < files; f++) j.v(s.str(20 + s.r32(20 + f * 4)));
            j.end().key("animations").arr();
            for (u32 c = 0; c < conts; c++) {
                size_t o = s.r32(co + c * 4);
                j.obj().kv("target", s.str(o, 20)).kv("target_type", s.r8(o + 21) == 0 ? "pane" : s.r8(o + 21) == 1 ? "material" : "unknown");
                j.key("tracks").arr();
                for (u32 t = 0; t < s.r8(o + 20); t++) {
                    size_t io = o + s.r32(o + 24 + t * 4);
                    std::string kind = s.str(io, 4);
                    for (u32 k = 0; k < s.r8(io + 4); k++) {
                        size_t to = io + s.r32(io + 8 + k * 4);
                        u32 id = s.r8(to), tg = s.r8(to + 1), curve = s.r8(to + 2), keys = s.r16(to + 4);
                        size_t ko = to + s.r32(to + 8);
                        j.obj().kv("kind", kind_name(kind)).kv("tag", kind).kv("index", id).kv("property", target_name(kind, tg)).kv("property_id", tg);
                        j.kv("curve", curve == 1 ? "step" : curve == 2 ? "hermite" : "constant");
                        j.key("keys").arr();          // hermite: [frame, value, slope]; step: [frame, value]
                        for (u32 q = 0; q < keys; q++) {
                            j.arr(true);
                            if (curve == 1) j.v(s.rf(ko + q * 8)).v((int)s.r16(ko + q * 8 + 4));
                            else j.v(s.rf(ko + q * 12)).v(s.rf(ko + q * 12 + 4)).v(s.rf(ko + q * 12 + 8));
                            j.end();
                        }
                        j.end().end();
                    }
                }
                j.end().end();
            }
            j.end();
        } else unknown.push_back(tag + ":" + s.hex(0, s.n));
    }
    if (!unknown.empty()) { j.key("unknown_sections").arr(); for (auto& u : unknown) j.v(u); j.end(); }
    j.end();
    return j.s;
}

}  // namespace mnw
