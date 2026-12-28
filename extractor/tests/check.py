"""Checks converted output of the synthetic NAND against the values that went in.
usage: check.py <output folder>"""
import json, os, struct, sys, wave, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fixtures as fx
R = sys.argv[1]; A = R + "/assets/"; fails = []; count = 0
def eq(what, got, want):
    global count; count += 1
    if got != want: fails.append(f"{what}\n     got {got!r}\n    want {want!r}")
def J(p): return json.load(open(A + p, encoding="utf-8"))
def png(p):
    d = open(A + p, "rb").read(); assert d[:8] == b"\x89PNG\r\n\x1a\n"; w, h = struct.unpack(">II", d[16:24]); o, z = 8, b""
    while o < len(d):
        n, t = struct.unpack(">I4s", d[o:o + 8]); body = d[o + 8:o + 8 + n]; assert zlib.crc32(t + body) == struct.unpack(">I", d[o + 8 + n:o + 12 + n])[0]
        if t == b"IDAT": z += body
        o += n + 12
    raw = zlib.decompress(z); prev = bytes(w * 4); rows = []
    for y in range(h):
        f, r = raw[y * (w * 4 + 1)], raw[y * (w * 4 + 1) + 1:(y + 1) * (w * 4 + 1)]
        if f == 2: r = bytes((a + b) & 255 for a, b in zip(r, prev))
        rows.append([tuple(r[i:i + 4]) for i in range(0, w * 4, 4)]); prev = r
    return rows
def wav(p):
    with wave.open(A + p) as w: n, c, rate = w.getnframes(), w.getnchannels(), w.getframerate(); s = struct.unpack(f"<{n * c}h", w.readframes(n))
    return s, c, rate
def loop_points(p):
    d = open(A + p, "rb").read(); i = d.find(b"smpl", 0, 64); return struct.unpack("<II", d[i + 52:i + 60]) if i >= 0 else None
def pitch(s, rate): 
    up = [i for i in range(1, len(s)) if s[i - 1] < 0 <= s[i]]; return (len(up) - 1) * rate / (up[-1] - up[0]) if len(up) > 1 else 0

M = "system_menu/00000097/"
for base in (M + "layout/common/button.ash/arc/", M + "layout/common/yaz.szs/arc/", "channels/00010002-HAAA/meta/icon.bin/arc/", "channels/00010002-HAAA/meta/banner.bin/arc/"):
    r5 = png(base + "timg/a.tpl.0.png")[0]; eq("RGB5A3", r5[:4], [(255, 0, 0, 255), (255, 0, 0, 255), (255, 0, 0, 0), (0, 0, 255, 255)])
    eq("I4", png(base + "timg/a.tpl.1.png")[0][:4], [(0, 0, 0, 0), (255,) * 4, (136,) * 4, (0,) * 4])
    eq("CMPR", png(base + "timg/a.tpl.2.png")[5][:4], [(255, 0, 0, 255), (0, 0, 255, 255), (159, 0, 95, 255), (95, 0, 159, 255)])
    eq("RGBA8", png(base + "timg/a.tpl.3.png")[3][3], (10, 20, 30, 128)); eq("CI8", png(base + "timg/a.tpl.4.png")[1][:2], [(255, 0, 0, 255), (0, 255, 0, 255)])
    L = J(base + "blyt/a.brlyt.json"); eq("layout size", L["size"], [608, 456]); eq("textures", L["textures"], ["a.tpl", "b.tpl"]); eq("fonts", L["fonts"], ["wbf1.brfna"])
    root = L["panes"][0]; pic, txt, bnd = root["children"]; wnd = txt["children"][0]
    eq("tree", [x["name"] for x in (root, pic, txt, bnd, wnd)], ["RootPane", "P_a", "T_a", "B_a", "W_a"]); eq("types", [x["type"] for x in (pic, txt, bnd, wnd)], ["picture", "textbox", "bounding", "window"])
    eq("srt", (pic["translate"], pic["rotate"], pic["scale"], pic["size"], pic["alpha"], pic["user_data"]), ([1, 2, 3], [0, 0, 45], [2, 3], [10, 20], 128, "hello"))
    eq("origin", (pic["origin_x"], pic["origin_y"], txt["origin_x"], txt["origin_y"]), ("center", "center", "left", "top"))
    eq("vertex colors", pic["vertex_colors"]["bottom_left"], [8, 9, 10, 11]); eq("uv", pic["tex_coords"], [[[0, 0], [1, 0], [0, 1], [1, 1]]]); eq("pic material", pic["material_name"], "mat_a")
    eq("user data", pic["user_data_ext"], [{"name": "key", "value": [7, -9]}])
    eq("text", (txt["text"], txt["font_name"], txt["font_size"], txt["char_space"], txt["line_space"], txt["text_align_x"], txt["text_align_y"], txt["color_bottom"]), ("Wii \u3042", "wbf1.brfna", [16, 18], 1, 2, "right", "center", [5, 6, 7, 8]))
    eq("window", (wnd["inflation"], wnd["frames"], wnd["content"]["material_name"]), ({"left": 1, "right": 2, "top": 3, "bottom": 4}, [{"material": 0, "material_name": "mat_a", "flip": "rot90"}], "mat_a"))
    eq("groups", L["groups"], [{"name": "RootGroup", "panes": [], "children": [{"name": "G_in", "panes": ["P_a", "T_a"]}]}]); m = L["materials"][0]
    eq("tev colors", (m["tev_colors"][0], m["tev_konst"][3], m["material_color"]), ([-5, 300, 0, 255], [12, 13, 14, 15], [9, 8, 7, 6]))
    eq("tex map", m["tex_maps"], [{"texture": 1, "texture_name": "b.tpl", "wrap_s": "repeat", "wrap_t": "mirror", "min_filter": "linear", "mag_filter": "linear"}])
    eq("tex srt", m["tex_srts"], [{"translate": [1, 2], "rotate": 90, "scale": [.5, .25]}]); eq("swap", m["tev_swap_table"][:2], ["rgba", "rrra"]); eq("no leftovers", "trailing" in m, False)
    s = m["tev_stages"][0]; eq("tev in", (s["color"]["in"], s["alpha"]["in"]), (["zero", "texc", "c0", "zero"], ["texa", "zero", "zero", "zero"]))
    eq("tev", (s["color"]["bias"], s["color"]["clamp"], s["color"]["out"], s["color"]["konst_sel"], s["ras_swap"], s["tex_swap"]), ("add_half", True, "reg0", 12, 3, 0))
    eq("alpha test", m["alpha_compare"], {"comp0": "greater", "ref0": 10, "op": "or", "comp1": "always", "ref1": 20}); eq("blend", m["blend"], {"type": "blend", "src": "src_alpha", "dst": "inv_src_alpha", "logic_op": "copy"})
    N = J(base + "anim/a_FocusOn.brlan.json"); eq("anim", (N["frames"], N["loop"], N["textures"], N["tag"]), (60, True, ["b.tpl"], {"name": "FocusOn", "order": 2, "start_frame": 5, "end_frame": 65, "child_binding": True, "groups": ["G_in"]}))
    p, q = N["animations"]; eq("tracks", [(t["kind"], t["property"], t["curve"], t["keys"]) for t in p["tracks"]], [("pane_srt", "translate.x", "hermite", [[0, 1, .5], [30, 100, 0]]), ("visibility", "visible", "step", [[0, 1], [10, 0]]), ("vertex_color", "pane_alpha", "hermite", [[0, 255, 0]])])
    eq("mat tracks", (q["target_type"], [(t["kind"], t["property"]) for t in q["tracks"]]), ("material", [("texture_pattern", "texture"), ("material_color", "tev_konst0.b"), ("texture_srt", "scale.s")]))

for f in ("wbf1.brfna", "plain.brfnt"):
    F = J("system_menu/00000005/" + f + ".json"); eq(f, (F["char_map"], F["widths"], F["ascent"], F["cell_width"], F["encoding"]), ({"0041": 0, "3042": 1}, [{"first": 0, "last": 1, "values": [[-1, 3, 4], [0, 2, 3]]}], 7, 3, "utf16"))
    eq(f + " sheet", png("system_menu/00000005/" + F["sheets"][0])[0][:4], [(0,) * 4, (255,) * 4, (255,) * 4, (0,) * 4])
eq("bmg", [(m["id"], m["text"]) for m in J(M + "message/ipl.bmg.json")["messages"]], [(100, "Hello \u3042"), (205, "A{060001 02}B".replace(" ", ""))])
want = [n * 1024 for n in fx.NIBS]; S = "channels/00010002-HAAA/meta/sound.bin"
s, c, rate = wav(S + ".wav"); eq("bns", (list(s), c, rate, loop_points(S + ".wav")), (want, 1, 32000, (14, 39)))
eq("banner names", J("channels/00010002-HAAA/channel.json")["names"]["english"], ["Line1", "Line2"])

B = M + "sound/IplSound.brsar/"; K = J(B + "sounds.json"); mus, sfx, clk, held = K["sounds"]
eq("sound names", [x["name"] for x in K["sounds"]], ["MUSIC", "SFX", "CLICK", "HELD"]); eq("params", (mus["user_params"], clk["volume"], K["banks"][0]["name"], K["players"][0]["max_sounds"], K["groups"][0]["files"]), ([11, 22], 90, "BANK_A", 3, [0, 1, 2]))
s, c, rate = wav(B + "sounds/CLICK.wav"); eq("wave sound", (list(s), rate), (want, 32000))          # 16 kHz sample played at pitch 2.0
s, c, rate = wav(B + "sounds/MUSIC.wav"); left = s[::2]; beat = rate // 2                            # 120 bpm
eq("music loop", (mus["loop"], round(mus["loop_start_seconds"], 1), round(mus["loop_end_seconds"], 1), mus["notes"]), (True, 1.5, 2.5, 5))
got = [round(pitch(left[int((b + .2) * beat):int((b + .8) * beat)], rate)) for b in range(5)]; eq("music pitches", got, [800, 400, 504, 400, 504])   # C5, then C4 + E4 twice
eq("loop points", tuple(round(x / rate, 1) for x in loop_points(B + "sounds/MUSIC.wav")), (1.5, 2.5)); eq("sfx", (sfx["notes"], sfx["loop"]), (1, False))
s, c, rate = wav(B + "sounds/HELD.wav"); lo, hi = loop_points(B + "sounds/HELD.wav"); eq("held note", (held["held_until_stopped"], (hi + 1 - lo) % 320, hi + 1 == len(s) // 2, round(pitch(s[::2], rate))), (True, 0, True, 400)); eq("held seam", max(abs(s[2 * (lo + i)] - s[2 * lo + 2 * i + 640]) for i in range(50)) <= 1, True)
Q = J(B + "sequences/000.json"); ops = {x[0]: x[1:] for x in Q["commands"]}; eq("labels", sorted(Q["labels"]), ["SEQ_HELD", "SEQ_MUSIC", "SEQ_SFX"]); vals = list(ops.values())
for want_op in (["tempo", 120], ["open_track", 1, 64], ["wait", 200], ["note", 72, 127, 48], ["program", 1, {"if": True}], ["note", 64, 127, {"random": [24, 24]}], ["volume", 0, {"over_ticks": 24}]): eq(f"seq has {want_op}", want_op in vals, True)
I = J(B + "banks/BANK_A/bank.json")["instruments"]; eq("bank regions", [(r["keys"], r["velocities"], r["volume"], r["original_key"]) for r in I[1]["regions"]], [([0, 59], [0, 127], 127, 48), ([60, 127], [0, 63], 64, 60), ([60, 127], [64, 127], 100, 60)])

eq("zip", open(A + M + "data/skin.zip/skin/a.txt").read(), "hello " * 50); eq("utf16 text", open(A + M + "data/home.csv", encoding="utf-8").read(), "\u65e5,1")
eq("speaker pcm", wav(M + "data/volume.bwav.wav"), ((0, 5, -5, 9), 1, 6000))
eq("names stay distinct", {f: open(A + M + "names/" + f, "rb").read() for f in os.listdir(A + M + "names")}, {"%83J.txt": b"ka", "%83L.txt": b"ki", "Up.txt": b"1", "up.txt~": b"2"})
man = json.load(open(R + "/manifest.json")); st = {f["path"].split("/")[-1]: f["status"] for f in man["files"]}
eq("contents", [c["status"] for c in man["title"]["contents"]], ["verified"] * 3); eq("statuses", (st["config.txt"], st["blob.xyz"], st["broken.brlyt"], st["00000098.app"]), ("copied", "raw_only", "error", "copied"))
eq("raw kept", open(R + "/raw/" + M + "data/blob.xyz", "rb").read(), b"REFFmystery" + bytes(range(64))); eq("raw unpacked", open(R + "/raw/" + M + "layout/common/button.ash/arc/blyt/a.brlyt", "rb").read(), fx.brlyt())
print(f"{count - len(fails)} of {count} checks passed"); [print("FAIL", f) for f in fails[:12]]; sys.exit(bool(fails))
