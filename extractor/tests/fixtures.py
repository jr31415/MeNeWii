"""Builds a small fake NAND with synthetic files in every format the extractor supports.
Contains no Nintendo data. The encoders are written independently of the C++ decoders."""
import hashlib, io, math, os, struct, zipfile

def P(f, *a): return struct.pack(">" + f, *a)
def pad(b, n): return b + b"\0" * (-len(b) % n)
def fixed(s, n): return s.encode().ljust(n, b"\0")
def section(tag, body): body = pad(body, 4); return tag + P("I", len(body) + 8) + body
def nw4r(magic, sections, ver=8): 
    b = b"".join(sections); return magic + P("HHIHH", 0xFEFF, ver, 16 + len(b), 16, len(sections)) + b

# ---------------------------------------------------------------- containers
def u8(tree):
    nodes, strings, files = [], bytearray(b"\0"), []
    def walk(d, parent):
        for name, v in d.items():
            off = len(strings); strings.extend(name.encode("shift-jis") + b"\0"); i = len(nodes) + 1
            if isinstance(v, dict):
                nodes.append([1, off, parent, 0]); walk(v, i); nodes[i - 1][3] = len(nodes) + 1
            else: nodes.append([0, off, len(files), len(v)]); files.append(v)
    walk(tree, 0)
    head = (len(nodes) + 1) * 12 + len(strings); start = (32 + head + 63) & ~63
    pos, offs = start, []
    for f in files: offs.append(pos); pos += (len(f) + 31) & ~31
    out = b"\x55\xAA\x38\x2D" + P("III", 32, head, start) + bytes(16) + P("BBHII", 1, 0, 0, 0, len(nodes) + 1)
    for t, s, a, b in nodes: out += P("B", t) + s.to_bytes(3, "big") + P("II", a if t else offs[a], b)
    out = (out + bytes(strings)).ljust(start, b"\0")
    for f in files: out += pad(f, 32)
    return out

def matches(d, maxback, minlen, maxlen):
    i = 0; seen = {}
    while i < len(d):
        k = d[i:i + 3]; j = seen.get(k, -1) if len(k) == 3 else -1
        n = 0
        if j >= 0 and i - j <= maxback:
            while n < maxlen and i + n < len(d) and d[j + n] == d[i + n]: n += 1
        if n >= minlen: yield (i - j, n)
        else: n = 1; yield d[i]
        for q in range(i, i + n): seen[d[q:q + 3]] = q
        i += n

class Bits:
    def __init__(s): s.v = []
    def put(s, x, n): s.v += [(x >> i) & 1 for i in range(n - 1, -1, -1)]
    def done(s):
        v = s.v + [0] * (-len(s.v) % 32); return bytes(int("".join(map(str, v[i:i + 8])), 2) for i in range(0, len(v), 8))

def ash0(d):
    def tree(b, lo, hi, w):
        if hi - lo == 1: b.put(0, 1); b.put(lo, w)
        else: b.put(1, 1); m = (lo + hi) // 2; tree(b, lo, m, w); tree(b, m, hi, w)
    a, b = Bits(), Bits(); tree(a, 0, 512, 9); tree(b, 0, 2048, 11)
    for m in matches(d, 2048, 3, 258):
        if isinstance(m, tuple): a.put(0x100 + m[1] - 3, 9); b.put(m[0] - 1, 11)
        else: a.put(m, 9)
    A = a.done(); return b"ASH0" + P("II", len(d), 12 + len(A)) + A + b.done()

def lz10(d):
    out = b"\x10" + len(d).to_bytes(3, "little"); items = list(matches(d, 4096, 3, 18))
    for i in range(0, len(items), 8):
        flag, body = 0, b""
        for k, m in enumerate(items[i:i + 8]):
            if isinstance(m, tuple): flag |= 0x80 >> k; body += P("H", (m[1] - 3) << 12 | (m[0] - 1))
            else: body += bytes([m])
        out += bytes([flag]) + body
    return out

def yaz0(d):
    items = list(matches(d, 4096, 3, 0x111)); out = b"Yaz0" + P("I", len(d)) + bytes(8)
    for i in range(0, len(items), 8):
        flag, body = 0, b""
        for k, m in enumerate(items[i:i + 8]):
            if not isinstance(m, tuple): flag |= 0x80 >> k; body += bytes([m])
            elif m[1] >= 0x12: body += P("HB", m[0] - 1, m[1] - 0x12)
            else: body += P("H", (m[1] - 2) << 12 | (m[0] - 1))
        out += bytes([flag]) + body
    return out

def huff8(d):
    """Nintendo Huffman; balanced tree over at most 16 distinct values."""
    syms = sorted(set(d)); syms += [syms[-1]] * (16 - len(syms)); nodes, code = [0], {}
    level = [(0, 0, 16, "")]                     # (node index, lo, hi, path) laid out breadth-first in pairs
    while level:
        nxt = []
        for idx, lo, hi, path in level:
            mid = (lo + hi) // 2; c = len(nodes); leaf = hi - lo == 2
            nodes[idx] = (((c + 1) - ((idx + 1) & ~1)) // 2 - 1) | (0xC0 if leaf else 0)
            nodes += [syms[lo], syms[lo + 1]] if leaf else [0, 0]
            if leaf: code[syms[lo + 1]] = path + "1"; code[syms[lo]] = path + "0"
            else: nxt += [(c, lo, mid, path + "0"), (c + 1, mid, hi, path + "1")]
        level = nxt
    tree = bytes([0]) + bytes(nodes); tree += bytes(-len(tree) % 4); tree = bytes([len(tree) // 2 - 1]) + tree[1:]
    bits = "".join(code[x] for x in d); bits += "0" * (-len(bits) % 32)
    return b"\x28" + len(d).to_bytes(3, "little") + tree + b"".join(struct.pack("<I", int(bits[i:i + 32], 2)) for i in range(0, len(bits), 32))

# ---------------------------------------------------------------- textures
def tpl(images):
    """images: (w, h, format, data, palette or None)"""
    n = len(images); table = 12; heads = table + 8 * n; pos = heads + n * (36 + 12); T = H = D = b""
    pos = (pos + 31) & ~31; base = pos
    for i, (w, h, f, data, pal) in enumerate(images):
        ho = heads + i * 48; po = ho + 36 if pal else 0
        T += P("II", ho, po)
        H += P("HHIIIIII", h, w, f, base + len(D), 1, 0, 1, 1) + P("f", 0) + bytes(4); D += pad(data, 32)
        H += P("HBBII", len(pal[1]) // 2, 0, 0, pal[0], base + len(D)) if pal else bytes(12)
        if pal: D += pad(pal[1], 32)
    return (P("III", 0x0020AF30, n, table) + T + H).ljust(base, b"\0") + D

# ---------------------------------------------------------------- layout / animation
def names(tag, l):
    off, s, t = 8 * len(l), b"", b""
    for x in l: t += P("II", off + len(s), 0); s += x.encode() + b"\0"
    return section(tag, P("HH", len(l), 0) + t + s)
def pane(name, flag=1, base=4, alpha=255, t=(0, 0, 0), r=(0, 0, 0), s=(1, 1), size=(10, 20), ud=""):
    return P("BBBB", flag, base, alpha, 0) + fixed(name, 16) + fixed(ud, 8) + P("10f", *t, *r, *s, *size)
TEV = bytes([0, 4, 0, 0b00110, 0x8F, 0xF2, 0x10, 0b00000001 | 1 << 1 | 12 << 3, 0x74, 0x77, 0x00, 0x01, 0, 0, 0, 0])
def material(name):
    bits = 1 | 1 << 4 | 1 << 8 | 1 << 25 | 1 << 27 | 1 << 12 | 1 << 18 | 1 << 23 | 1 << 24
    return (fixed(name, 20) + P("12h", -5, 300, 0, 255, *range(8)) + bytes(range(16)) + P("I", bits)
        + P("HBB", 1, 1 | 0 << 2, 2) + P("5f", 1, 2, 90, .5, .25) + bytes([1, 4, 30, 0]) + bytes([1, 0, 0, 0]) + bytes([9, 8, 7, 6])
        + bytes([0b11100100, 0b11000000, 0, 0]) + TEV + bytes([0x74, 1, 10, 20]) + bytes([1, 4, 5, 3]))
def brlyt():
    m = material("mat_a"); mats = section(b"mat1", P("HHI", 1, 0, 16) + m)
    quad = P("8f", 0, 0, 1, 0, 0, 1, 1, 1); cols = bytes(range(16))
    txt = "Wii \u3042".encode("utf-16-be") + b"\0\0"
    text = pane("T_a", base=0) + P("HHHHBBHI", 64, len(txt), 0, 0, 5, 1, 0, 8 + 68 + 40) + bytes([1, 2, 3, 4, 5, 6, 7, 8]) + P("4f", 16, 18, 1, 2) + txt
    c = 8 + 68 + 28; f = c + 20 + 32
    wnd = pane("W_a") + P("4fBBHII", 1, 2, 3, 4, 1, 0, 0, c, f) + cols + P("HBB", 0, 1, 0) + quad + P("I", f + 4) + P("HBB", 0, 3, 0)
    usd = section(b"usd1", P("HH", 1, 0) + P("IIHBB", 20, 12, 2, 1, 0) + P("ii", 7, -9) + b"key\0")
    return nw4r(b"RLYT", [section(b"lyt1", P("BBHff", 1, 0, 0, 608, 456)), names(b"txl1", ["a.tpl", "b.tpl"]), names(b"fnl1", ["wbf1.brfna"]), mats,
        section(b"pan1", pane("RootPane")), section(b"pas1", b""),
        section(b"pic1", pane("P_a", alpha=128, t=(1, 2, 3), r=(0, 0, 45), s=(2, 3), ud="hello") + cols + P("HBB", 0, 1, 0) + quad), usd,
        section(b"txt1", text), section(b"pas1", b""), section(b"wnd1", wnd), section(b"pae1", b""), section(b"bnd1", pane("B_a")), section(b"pae1", b""),
        section(b"grp1", fixed("RootGroup", 16) + P("HH", 0, 0)), section(b"grs1", b""), section(b"grp1", fixed("G_in", 16) + P("HH", 2, 0) + fixed("P_a", 16) + fixed("T_a", 16)), section(b"gre1", b"")])
def curve(id_, target, kind, keys):
    k = b"".join(P("fHH", a, b, 0) for a, b in keys) if kind == 1 else b"".join(P("3f", *q) for q in keys)
    return P("BBBBHHI", id_, target, kind, 0, len(keys), 0, 12) + k
def anim(name, typ, infos):
    out, o = b"", 24 + 4 * len(infos); refs = b""
    for tag, curves in infos:
        body, co, cr = b"", 8 + 4 * len(curves), b""
        for c in curves: cr += P("I", co + len(body)); body += c
        info = tag + P("BBBB", len(curves), 0, 0, 0) + cr + body; refs += P("I", o + len(out)); out += info
    return fixed(name, 20) + P("BBH", len(infos), typ, 0) + refs + out
def brlan():
    a = [anim("P_a", 0, [(b"RLPA", [curve(0, 0, 2, [(0, 1, .5), (30, 100, 0)])]), (b"RLVI", [curve(0, 0, 1, [(0, 1), (10, 0)])]), (b"RLVC", [curve(0, 16, 2, [(0, 255, 0)])])]),
         anim("mat_a", 1, [(b"RLTP", [curve(0, 0, 1, [(0, 1)])]), (b"RLMC", [curve(0, 18, 2, [(0, 7, 0)])]), (b"RLTS", [curve(0, 3, 2, [(0, 2, 0)])])])]
    files = P("I", 4) + b"b.tpl\0\0\0"; o = 20 + len(files); refs, body = b"", b""
    for x in a: refs += P("I", o + 8 + len(body)); body += x
    pai = section(b"pai1", P("HBBHHI", 60, 1, 0, 1, 2, o) + files + refs + body)
    pat = section(b"pat1", P("HHIIhhBBH", 2, 1, 28, 36, 5, 65, 1, 0, 0) + b"FocusOn\0" + fixed("G_in", 20))
    return nw4r(b"RLAN", [pat, pai])

# ---------------------------------------------------------------- fonts / text
def font(archive=False):
    sheet = bytes([0x0F, 0xF0, 0x12, 0x34] * 8)            # 8x8 I4
    img = P("I", len(huff8(sheet))) + huff8(sheet) if archive else sheet
    finf_len, tglp = 32, 0; tg = 16 + finf_len
    glyph = P("BBbBIHHHHHHI", 3, 7, 6, 4, 32, 1, 0 | (0x8000 if archive else 0), 2, 1, 8, 8, tg + 32) + img
    glyph = section(b"TGLP", glyph); cw = tg + len(glyph)
    cwdh = section(b"CWDH", P("HHI", 0, 1, 0) + P("bBb", -1, 3, 4) + P("bBb", 0, 2, 3)); c1 = cw + len(cwdh)
    m1 = section(b"CMAP", P("HHHHI", 0x41, 0x41, 0, 0, c1 + 24 + 8) + P("HH", 0, 0))
    m2 = section(b"CMAP", P("HHHHI", 0, 0xFFFF, 2, 0, 0) + P("HHH", 1, 0x3042, 1))
    finf = section(b"FINF", P("BbHbBbBIIIBBBB", 1, 10, 0, 0, 3, 4, 1, tg + 8, cw + 8, c1 + 8, 9, 8, 7, 0))
    assert len(finf) == finf_len and len(m1) == 24
    return nw4r(b"RFNA" if archive else b"RFNT", [finf, glyph, cwdh, m1, m2])
def bmg():
    msgs = ["Hello \u3042".encode("utf-16-be") + b"\0\0", "A".encode("utf-16-be") + b"\x00\x1A\x06\x00\x01\x02" + "B".encode("utf-16-be") + b"\0\0"]
    dat = b"\0\0" + b"".join(msgs); off = [2, 2 + len(msgs[0])]
    inf = section(b"INF1", P("HHHH", 2, 8, 0, 0) + b"".join(P("II", o, 0xAB) for o in off))
    mid = section(b"MID1", P("HHI", 2, 0, 0) + P("II", 100, 205)); d = section(b"DAT1", dat)
    b = inf + d + mid; return b"MESGbmg1" + P("II", 32 + len(b), 3) + bytes([2]) + bytes(15) + b

# ---------------------------------------------------------------- audio
def adpcm(nibs):
    """Predictor off, scale 2^10: each nibble is a sample of value nib * 1024."""
    out = b""
    for i in range(0, len(nibs), 14):
        q = [x & 15 for x in nibs[i:i + 14]] + [0] * (14 - len(nibs[i:i + 14])); out += bytes([10]) + bytes(q[k] << 4 | q[k + 1] for k in range(0, 14, 2))
    return out
def nibble_addr(n): return n // 14 * 16 + (n % 14 + 2 if n % 14 else 0)
NIBS = [(i % 15) - 7 for i in range(40)]
def wave_info(fmt_, rate, loop, ls, le, data_off):
    return P("BBBBHBBIIIIII", fmt_, loop, 1, 0, rate, 0, 0, ls, le, 28, data_off, 0, 0)[:28] + P("I", 32) + P("II", 0, 60) + bytes(20) + bytes(46)
def bns():
    d = adpcm(NIBS); info = P("BBBBHHIII", 0, 1, 1, 0, 32000, 0, 14, 40, 24) + P("I", 0) + P("I", 28) + P("III", 0, 40, 0) + bytes(46)
    info = pad(info, 32); I = b"INFO" + P("I", len(info) + 8) + info; D = b"DATA" + P("I", len(d) + 8) + d
    return b"BNS " + P("HHIHHIIII", 0xFEFF, 0x100, 32 + len(I) + len(D), 32, 2, 32, len(I), 32 + len(I), len(D)) + I + D

SINE_RATE, SINE_N = 32000, 320                             # 100 Hz * k: whole cycles, so the loop is clean
def sine(): return b"".join(P("h", round(12000 * math.sin(2 * math.pi * 4 * i / SINE_N))) for i in range(SINE_N))   # 400 Hz
def ref(t, v): return P("BBHI", 1, t, 0, v)
def region(wave, key=60, vol=127, tune=1.0, adsr=(127, 127, 127, 127), hold=0):
    return P("iBBBBBBBBBBBBf", wave, *adsr, hold, 0, 0, 0, key, vol, 64, 0, tune) + bytes(28)
def snd_file(magic, data, wave):
    D = section(b"DATA", data); W = section(b"WAVE", wave); o = 32
    return magic + P("HHIHHIIII", 0xFEFF, 0x102, 32 + len(D) + len(W), 32, 2, o, len(D), o + len(D), len(W)) + D + W
def rbnk():
    # program 0: direct; program 1: key ranges 0-59 / 60-127, the upper one split by velocity
    base = 4 + 16; r0 = region(0); o1 = base + len(r0)
    rng = P("BBBB", 2, 59, 127, 0) + ref(1, o1 + 20) + ref(2, o1 + 20 + 48); r1 = region(0, key=48)
    vel = P("BBBB", 2, 63, 127, 0) + ref(1, o1 + 20 + 48 + 20) + ref(1, o1 + 20 + 96 + 20)
    data = P("I", 2) + ref(1, base) + ref(2, o1) + r0 + rng + r1 + vel + region(0, vol=64) + region(0, vol=100)
    return snd_file(b"RBNK", data, P("I", 1) + ref(0, 12) + wave_info(1, SINE_RATE, 1, 0, SINE_N, 0))
def rwsd():
    wsd = ref(0, 4 + 8 + 24) + ref(0, 4 + 8 + 24 + 32) + ref(0, 4 + 8 + 24 + 32 + 44)
    info = P("fBBBBBBH", 2.0, 64, 0, 1, 2, 3, 127, 0) + bytes(20); t = 4 + 8 + 24 + 32
    tracks = P("I", 1) + ref(0, t + 12) + ref(0, t + 20) + P("I", 1) + ref(0, t + 32) + P("ffI", 0, 0, 0)
    assert len(info) == 32 and len(tracks) == 44
    notes = P("I", 1) + ref(0, t + 44 + 12) + region(0, key=60)
    return snd_file(b"RWSD", P("I", 1) + ref(0, 12) + wsd + info + tracks + notes, P("II", 1, 16) + wave_info(2, 16000, 0, 2, nibble_addr(40), 0))
def rseq():
    s, L = b"", {}
    def u24(x): return x.to_bytes(3, "big")
    L["SEQ_MUSIC"] = 0
    s += b"\xFE\x00\x03" + b"\x88\x01" + u24(0x40) + b"\xE1\x00\x78" + b"\x81\x00\xC7\x01" + b"\xC1\x7F"
    s += bytes([72, 127, 48])                              # intro: one beat of key 72 = 800 Hz
    loop = len(s); s += bytes([60, 127, 48]) + bytes([64, 127, 0x30]) + b"\x89" + u24(loop)   # two-beat loop
    s = s.ljust(0x40, b"\0") + b"\xC1\x00\x80\x81\x48\xFF"                                    # silent second track: wait 200
    L["SEQ_SFX"] = len(s); s += b"\xF0\x80\x20\x00\x05\xF0\x90\x20\x00\x05\xA2\x81\x01" + b"\xA0\x40\x7F\x00\x18\x00\x18" + b"\xA3\xC1\x00\x00\x18" + b"\xFF"
    L["SEQ_HELD"] = len(s); s += b"\x81\x00" + bytes([60, 127, 0]) + b"\xFF"
    data = b"DATA" + P("II", 12 + len(pad(s, 32)), 12) + pad(s, 32)
    ent, eo = b"", 4 + 4 * len(L); refs = b""
    for n, o in L.items(): refs += P("I", eo + len(ent)); ent += pad(P("II", o, len(n)) + n.encode() + b"\0", 4)
    labl = b"LABL" + P("I", 8 + 4 + len(refs + ent)) + P("I", len(L)) + refs + ent
    return b"RSEQ" + P("HHIHHIIII", 0xFEFF, 0x100, 32 + len(data) + len(labl), 32, 2, 32, len(data), 32 + len(data), len(labl)) + data + labl, L
def brsar():
    seq, labels = rseq(); bnk, wsd = rbnk(), rwsd(); wd0, wd1 = sine(), adpcm(NIBS); blobs = [(seq, b""), (bnk, wd0), (wsd, wd1)]
    S = ["MUSIC", "SFX", "CLICK", "HELD", "BANK_A", "PLAYER_A", "GROUP_A"]; so, st, sr = 4 + 4 * len(S), b"", b""
    for x in S: sr += P("I", 20 + so + len(st)); st += x.encode() + b"\0"
    symb = section(b"SYMB", P("5I", 20, 0, 0, 0, 0) + P("I", len(S)) + sr + st)
    body = bytearray(48)                                   # six table references
    def put(b): o = len(body); body.extend(pad(b, 4)); return o
    def table(slot, items): o = put(P("I", len(items)) + b"".join(ref(0, x) for x in items)); body[slot * 8:slot * 8 + 8] = ref(0, o)
    def sound(name, f, typ, ext, vol): 
        e = put(ext); return put(P("III", name, f, 0) + bytes(8) + P("BBBB", vol, 64, typ, 0) + ref(typ, e) + P("II", 11, 22) + P("BBBB", 1, 0, 0, 0))
    table(0, [sound(0, 0, 1, P("IIIBBHI", labels["SEQ_MUSIC"], 0, 3, 64, 0, 0, 0), 127), sound(1, 0, 1, P("IIIBBHI", labels["SEQ_SFX"], 0, 1, 64, 0, 0, 0), 127), sound(2, 2, 3, P("IIBBHI", 0, 1, 64, 0, 0, 0), 90), sound(3, 0, 1, P("IIIBBHI", labels["SEQ_HELD"], 0, 1, 64, 0, 0, 0), 127)])
    table(1, [put(P("III", 4, 1, 0))]); table(2, [put(P("IBBHII", 5, 3, 0, 0, 4096, 0))])
    pos = put(P("I", 0)); table(3, [put(P("IIi", len(a), len(b), -1) + bytes(8) + ref(0, pos)) for a, b in blobs])
    items, d, w, W = [], 0, 0, b""; F = b""
    for i, (a, b) in enumerate(blobs): items.append(put(P("6I", i, len(F), len(a), len(W), len(b), 0))); F += pad(a, 32); W += pad(b, 32)
    it = put(P("I", 3) + b"".join(ref(0, x) for x in items)); size = len(body) + 4 + 8 + 40
    file_off = (64 + len(symb) + 8 + size + 4 + 31) & ~31; data = file_off + 32
    table(4, [put(P("Ii", 6, -1) + bytes(8) + P("4I", data, len(F), data + len(F), len(W)) + ref(0, it))]); info = section(b"INFO", bytes(body))
    out = b"RSAR" + P("HHIHH", 0xFEFF, 0x104, data + len(F) + len(W), 64, 3) + P("6I", 64, len(symb), 64 + len(symb), len(info), file_off, 32 + len(F) + len(W))
    out = out.ljust(64, b"\0") + symb + info; assert len(out) <= file_off
    return out.ljust(file_off, b"\0") + (b"FILE" + P("I", 32 + len(F) + len(W))).ljust(32, b"\0") + F + W

# ---------------------------------------------------------------- the NAND
def md5wrap(d): return b"IMD5" + P("I", len(d)) + bytes(8) + hashlib.md5(d).digest() + d
def textures():
    cmpr = P("HH", 0xF800, 0x001F) + bytes([0b00011011] * 4)            # red, blue, 5:3 mix, 3:5 mix
    return tpl([(4, 4, 5, P("16H", 0xFC00, 0x7F00, 0x0F00, *[0x801F] * 13), None), (8, 8, 0, bytes([0x0F, 0x80] * 16), None), (8, 8, 14, cmpr * 4, None),
                (4, 4, 6, bytes([128, 10] * 16) + bytes([20, 30] * 16), None), (8, 4, 9, bytes([0, 1] * 16), (1, P("2H", 0xF800, 0x07E0)))])
def zipped():
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w", zipfile.ZIP_DEFLATED) as z: z.writestr("skin/a.txt", "hello " * 50)
    return b.getvalue()
def layout_arc(): return u8({"arc": {"anim": {"a_FocusOn.brlan": brlan()}, "blyt": {"a.brlyt": brlyt()}, "timg": {"a.tpl": textures(), "b.tpl": textures()}}})
def banner():
    imet = bytes(64) + b"IMET" + P("7I", 0x600, 3, 111, 222, 333, 0, 0)[:24] 
    names_ = b"".join(("Line1".encode("utf-16-be").ljust(42, b"\0") + "Line2".encode("utf-16-be").ljust(42, b"\0")) for _ in range(10))
    head = (imet + names_).ljust(0x600, b"\0")
    return head + u8({"meta": {"icon.bin": md5wrap(b"LZ77" + lz10(layout_arc())), "banner.bin": md5wrap(layout_arc()), "sound.bin": md5wrap(b"LZ77" + lz10(bns()))}})
def tmd(tid, contents, ver, boot=0):
    b = bytearray(0x1E4); b[0:4] = P("I", 0x10001); b[0x184:0x18C] = P("Q", 0x100000050); b[0x18C:0x194] = P("Q", tid); b[0x1DC:0x1E2] = P("HHH", ver, len(contents), boot)
    for cid, idx, typ, data in contents: b += P("IHHQ", cid, idx, typ, len(data)) + hashlib.sha1(data).digest()
    return bytes(b)
def build(root):
    def w(p, d): os.makedirs(os.path.dirname(root + p), exist_ok=True); open(root + p, "wb").write(d)
    main = u8({"layout": {"common": {"button.ash": ash0(layout_arc()), "yaz.szs": yaz0(layout_arc())}}, "sound": {"IplSound.brsar": brsar()}, "message": {"ipl.bmg": bmg()},
               "names": {"\u30ab.txt": b"ka", "\u30ad.txt": b"ki", "Up.txt": b"1", "up.txt": b"2"}, "data": {"skin.zip": zipped(), "home.csv": b"\xfe\xff" + "\u65e5,1".encode("utf-16-be"), "volume.bwav": P("4h", 0, 5, -5, 9), "config.txt": b"speed=3\n", "blob.xyz": b"REFFmystery" + bytes(range(64)), "broken.brlyt": brlyt()[:200]}})
    fonts = u8({"wbf1.brfna": font(True), "plain.brfnt": font()}); dol = (P("I", 0x100).ljust(0x48, b"\0") + P("I", 0x80004000)).ljust(0xE0, b"\0") + P("I", 0x80004000) + bytes(300)
    boot = tmd(0x100000002, [(0x97, 0, 1, main), (0x98, 1, 1, dol), (5, 2, 0x8001, fonts)], 513, 1)
    d = "/title/00000001/00000002/content/"; w(d + "title.tmd", boot); w(d + "00000097.app", main); w(d + "00000098.app", dol)
    w("/shared1/content.map", b"00000003" + hashlib.sha1(fonts).digest()); w("/shared1/00000003.app", fonts)
    b = banner(); c = "/title/00010002/48414141/content/"; w(c + "title.tmd", tmd(0x0001000248414141, [(0, 0, 1, b)], 7)); w(c + "00000000.app", b)

if __name__ == "__main__":
    import sys; build(sys.argv[1])
