// BRSAR sound archive: every table to JSON, every wave to WAV, every sequence rendered.
#include "audio.h"

namespace mnw {
namespace {

struct Ref { u8 kind, type; size_t at; bool ok; };

struct Sar {
    View d;
    Sink& out;
    std::string path;
    std::vector<std::string>& warn;
    size_t info = 0;
    std::vector<std::string> names;
    struct FileLoc { View data, wave; bool ok = false; };
    std::vector<FileLoc> files;

    Sar(View v, Sink& o, const std::string& p, std::vector<std::string>& w) : d(v), out(o), path(p), warn(w) {}

    Ref ref(size_t o, size_t base) const { Ref r{d.r8(o), d.r8(o + 1), base + d.r32(o + 4), false}; r.ok = r.kind == 1 && d.r32(o + 4) != 0; return r; }
    std::string name(u32 i) const { return i < names.size() ? names[i] : ""; }
    std::vector<size_t> table(size_t ref_at) const {
        std::vector<size_t> v;
        Ref r = ref(ref_at, info);
        if (!r.ok) return v;
        for (u32 i = 0, n = d.r32(r.at); i < n; i++) { Ref e = ref(r.at + 4 + i * 8, info); v.push_back(e.ok ? e.at : 0); }
        return v;
    }

    void run();
};

// Offsets inside RWSD / RBNK DATA blocks are relative to the block body.
struct Sub {
    View f;
    size_t data = 0, wave = 0, body = 0;
    explicit Sub(View v) : f(v) { data = v.r32(16); wave = v.r32(24); body = data + 8; }
    Ref ref(size_t o) const { Ref r{f.r8(o), f.r8(o + 1), body + f.r32(o + 4), false}; r.ok = r.kind == 1 && f.r32(o + 4) != 0; return r; }
};

// Waves come either as a WAVE table inside the file (old) or as an RWAR archive (new).
std::vector<std::shared_ptr<Wave>> load_waves(const Sub& s, View wd, std::vector<std::string>& warn, const std::string& who) {
    std::vector<std::shared_ptr<Wave>> v;
    auto add = [&](u32 i, Wave (*fn)(const Sub&, View, size_t), size_t at) {
        try { v.push_back(std::make_shared<Wave>(fn(s, wd, at))); }
        catch (const std::exception& e) { v.push_back(nullptr); warn.push_back(fmt("%s wave %u: %s", who.c_str(), (unsigned)i, e.what())); }
    };
    if (s.wave && s.f.tag(s.wave, "WAVE")) {
        // RBNK lists its waves as references (relative to the block body), RWSD as plain
        // offsets (relative to the block itself).
        u32 n = s.f.r32(s.wave + 8);
        bool refs = n && s.f.r8(s.wave + 12) == 1;
        for (u32 i = 0; i < n; i++)
            add(i, [](const Sub& q, View w, size_t at) { return parse_wave_info(q.f, at, at, w); },
                refs ? s.wave + 8 + s.f.r32(s.wave + 16 + i * 8) : s.wave + s.f.r32(s.wave + 12 + i * 4));
    } else if (wd.tag(0, "RWAR")) {
        size_t tabl = wd.r32(16), dat = wd.r32(24);
        for (u32 i = 0, n = wd.r32(tabl + 8); i < n; i++) {
            size_t o = dat + wd.r32(tabl + 12 + i * 12 + 4);
            if (!wd.tag(o, "RWAV") && wd.tag(o + 8, "RWAV")) o += 8;
            add(i, [](const Sub&, View w, size_t at) { return parse_rwav(w.from(at)); }, o);
        }
    } else if (wd.tag(0, "RWAV")) {
        add(0, [](const Sub&, View w, size_t at) { return parse_rwav(w.from(at)); }, 0);
    } else warn.push_back(who + ": no wave data found");
    return v;
}

Region region(View f, size_t o) {
    Region r;
    r.wave = f.rs32(o);
    r.attack = f.r8(o + 4); r.decay = f.r8(o + 5); r.sustain = f.r8(o + 6); r.release = f.r8(o + 7); r.hold = f.r8(o + 8);
    r.note_off = f.r8(o + 10); r.alt = f.r8(o + 11);
    r.key = f.r8(o + 12); r.volume = f.r8(o + 13); r.pan = f.r8(o + 14); r.surround = f.r8(o + 15);
    r.tune = f.rf(o + 16);
    return r;
}
void region_json(Json& j, const Region& r) {
    j.kv("wave", r.wave).kv("attack", (int)r.attack).kv("decay", (int)r.decay).kv("sustain", (int)r.sustain).kv("release", (int)r.release);
    j.kv("hold", (int)r.hold).kv("note_off_type", (int)r.note_off).kv("alternate_assign", (int)r.alt).kv("original_key", (int)r.key);
    j.kv("volume", (int)r.volume).kv("pan", (int)r.pan).kv("surround_pan", (int)r.surround).kv("tune", r.tune);
}

// Instrument: direct region, or key ranges / key index, each possibly split by velocity.
void collect(const Sub& s, const Ref& r, int level, Zone z, std::vector<Zone>& out) {
    if (!r.ok || r.type == 4) return;
    auto clip = [&](int lo, int hi) {
        Zone q = z;
        if (level == 0) { q.key_lo = lo; q.key_hi = hi; } else { q.vel_lo = lo; q.vel_hi = hi; }
        return q;
    };
    if (r.type == 1) { z.r = region(s.f, r.at); out.push_back(z); }
    else if (level >= 2) return;
    else if (r.type == 2) {
        u32 n = s.f.r8(r.at);
        size_t refs = r.at + ((1 + n + 3) & ~3u);
        int lo = 0;
        for (u32 i = 0; i < n; i++) { int hi = s.f.r8(r.at + 1 + i); collect(s, s.ref(refs + i * 8), level + 1, clip(lo, hi), out); lo = hi + 1; }
    } else if (r.type == 3) {
        int lo = s.f.r8(r.at), hi = s.f.r8(r.at + 1);
        for (int k = lo; k <= hi; k++) collect(s, s.ref(r.at + 4 + (k - lo) * 8), level + 1, clip(k, k), out);
    }
}

void Sar::run() {
    size_t symb = d.r32(16), inf = d.r32(24);
    info = inf + 8;
    if (symb && d.tag(symb, "SYMB")) {
        size_t base = symb + 8, st = base + d.r32(base);
        for (u32 i = 0, n = d.r32(st); i < n; i++) names.push_back(d.str(base + d.r32(st + 4 + i * 4)));
    }
    auto sounds = table(info), banks = table(info + 8), players = table(info + 16), fs = table(info + 24), groups = table(info + 32);
    Json j;
    j.obj().kv("source", path).kv("version", (int)d.r16(6));

    j.key("groups").arr();
    files.resize(fs.size());
    for (size_t g : groups) {
        if (!g) { j.null(); continue; }
        size_t go = d.r32(g + 16), gw = d.r32(g + 24);
        Ref ext = ref(g + 8, info), items = ref(g + 32, info);
        j.obj().kv("name", name(d.r32(g))).kv("external_file", ext.ok ? d.str(ext.at) : std::string()).key("files").arr(true);
        if (items.ok) for (u32 i = 0, n = d.r32(items.at); i < n; i++) {
            Ref it = ref(items.at + 4 + i * 8, info);
            u32 id = d.r32(it.at);
            j.v(id);
            if (id >= files.size() || files[id].ok || ext.ok) continue;
            try {
                files[id].data = d.sub(go + d.r32(it.at + 4), d.r32(it.at + 8));
                u32 wl = d.r32(it.at + 16);
                if (wl) files[id].wave = d.sub(gw + d.r32(it.at + 12), wl);
                files[id].ok = true;
            } catch (const std::exception& e) { warn.push_back(fmt("file %u: %s", (unsigned)id, e.what())); }
        }
        j.end().end();
    }
    j.end().key("players").arr();
    for (size_t p : players) { if (!p) { j.null(); continue; } j.obj().kv("name", name(d.r32(p))).kv("max_sounds", (int)d.r8(p + 4)).kv("heap_size", d.r32(p + 8)).end(); }
    j.end().key("files").arr();
    for (size_t i = 0; i < fs.size(); i++) {
        if (!fs[i]) { j.null(); continue; }
        Ref ext = ref(fs[i] + 12, info);
        j.obj().kv("type", files[i].ok ? files[i].data.str(0, 4) : "none").kv("size", d.r32(fs[i])).kv("wave_size", d.r32(fs[i] + 4));
        j.kv("external_file", ext.ok ? d.str(ext.at) : std::string()).end();
        if (ext.ok) warn.push_back("references external file " + d.str(ext.at));
        if (files[i].ok) out.write(path + fmt("/files/%03u.%s", (unsigned)i, safe_name(lower(files[i].data.str(0, 4))).c_str()), files[i].data.p, files[i].data.n);
    }
    j.end();

    // Banks: instruments + samples, kept for rendering.
    std::map<u32, std::shared_ptr<Bank>> loaded;
    j.key("banks").arr();
    for (size_t bi = 0; bi < banks.size(); bi++) {
        if (!banks[bi]) { j.null(); continue; }
        std::string bn = name(d.r32(banks[bi]));
        u32 fid = d.r32(banks[bi] + 4);
        j.obj().kv("name", bn).kv("file", fid).end();
        if (fid >= files.size() || !files[fid].ok || !files[fid].data.tag(0, "RBNK")) { warn.push_back("bank " + bn + " has no data"); continue; }
        try {
            Sub s(files[fid].data);
            auto b = std::make_shared<Bank>();
            std::string dir = path + "/banks/" + safe_name(bn.empty() ? fmt("bank_%u", (unsigned)bi) : bn);
            b->waves = load_waves(s, files[fid].wave, warn, "bank " + bn);
            Json q;
            q.obj().kv("name", bn).key("instruments").arr();
            for (u32 i = 0, n = s.f.r32(s.body); i < n; i++) {
                std::vector<Zone> zones;
                collect(s, s.ref(s.body + 4 + i * 8), 0, Zone{0, 127, 0, 127, Region()}, zones);
                q.obj().kv("program", i).key("regions").arr();
                for (const Zone& z : zones) {
                    q.obj().key("keys").arr(true).v(z.key_lo).v(z.key_hi).end().key("velocities").arr(true).v(z.vel_lo).v(z.vel_hi).end();
                    region_json(q, z.r);
                    q.end();
                }
                q.end().end();
                b->prog.push_back(std::move(zones));
            }
            q.end().key("waves").arr();
            for (size_t i = 0; i < b->waves.size(); i++) {
                if (!b->waves[i]) { q.null(); continue; }
                std::string wn = fmt("wave_%03u.wav", (unsigned)i);
                write_wav(out, dir + "/" + wn, *b->waves[i]);
                q.obj().kv("file", wn);
                wave_json(q, *b->waves[i]);
                q.end();
            }
            q.end().end();
            out.write(dir + "/bank.json", q.s);
            loaded[(u32)bi] = b;
        } catch (const std::exception& e) { warn.push_back("bank " + bn + ": " + e.what()); }
    }
    j.end();

    // Sequence files are shared by many sounds; gather the entry points first.
    std::map<u32, std::vector<u32>> entries;
    for (size_t s : sounds) if (s && d.r8(s + 22) == 1) { Ref x = ref(s + 24, info); if (x.ok) entries[d.r32(s + 4)].push_back(d.r32(x.at)); }
    for (auto& e : entries) try {
        if (e.first >= files.size() || !files[e.first].ok) continue;
        View f = files[e.first].data;
        size_t data = f.r32(16), labl = f.r32(24);
        std::map<u32, std::string> labels;
        if (labl && f.tag(labl, "LABL")) for (u32 i = 0, n = f.r32(labl + 8); i < n; i++) {
            size_t o = labl + 8 + f.r32(labl + 12 + i * 4);
            labels[f.r32(o)] = f.str(o + 8, f.r32(o + 4));
        }
        out.write(path + fmt("/sequences/%03u.json", (unsigned)e.first), rseq_json(f.sub(data, f.r32(20)).from(f.r32(data + 8)), labels, e.second));
    } catch (const std::exception& x) { warn.push_back(fmt("sequence file %u: %s", (unsigned)e.first, x.what())); }

    std::map<u32, std::vector<std::shared_ptr<Wave>>> rwsd;
    u32 rwsd_cached = (u32)-1;
    std::set<std::string> used;
    j.key("sounds").arr();
    for (size_t i = 0; i < sounds.size(); i++) {
        size_t s = sounds[i];
        if (!s) { j.null(); continue; }
        std::string n = name(d.r32(s));
        u32 fid = d.r32(s + 4), type = d.r8(s + 22), vol = d.r8(s + 20);
        Ref x = ref(s + 24, info), p3 = ref(s + 12, info);
        j.obj().kv("id", (u32)i).kv("name", n).kv("type", type == 1 ? "sequence" : type == 2 ? "stream" : type == 3 ? "wave" : "unknown");
        j.kv("file", fid).kv("player", d.r32(s + 8)).kv("volume", vol).kv("priority", (int)d.r8(s + 21)).kv("remote_filter", (int)d.r8(s + 23));
        j.key("user_params").arr(true).v(d.r32(s + 32)).v(d.r32(s + 36)).end();
        j.kv("pan_mode", (int)d.r8(s + 40)).kv("pan_curve", (int)d.r8(s + 41)).kv("actor_player", (int)d.r8(s + 42));
        if (p3.ok) j.key("sound_3d").obj().kv("flags", d.r32(p3.at)).kv("decay_curve", (int)d.r8(p3.at + 4)).kv("decay_ratio", (int)d.r8(p3.at + 5)).kv("doppler", (int)d.r8(p3.at + 6)).end();
        std::string base = safe_name(n.empty() ? fmt("sound_%04u", (unsigned)i) : n);
        if (!used.insert(lower(base)).second) base += fmt("_%u", (unsigned)i);
        std::string rel = "sounds/" + base + ".wav", wav = path + "/" + rel;
        size_t level = j.depth();
        try {
            if (!x.ok) throw Error("no detail record");
            if (type == 1) {
                u32 off = d.r32(x.at), bank = d.r32(x.at + 4), tracks = d.r32(x.at + 8);
                j.kv("offset", off).kv("bank", bank).kv("alloc_tracks", tracks).kv("channel_priority", (int)d.r8(x.at + 12)).kv("release_priority_fix", (int)d.r8(x.at + 13));
                if (fid >= files.size() || !files[fid].ok) throw Error("sequence file missing");
                if (!loaded.count(bank)) throw Error("bank missing");
                View f = files[fid].data;
                size_t data = f.r32(16);
                View body = f.sub(data, f.r32(20)).from(f.r32(data + 8));
                RenderInfo r = render_seq(body, off, tracks, *loaded[bank], out, wav);
                j.kv("wav", rel).kv("sequence", fmt("sequences/%03u.json", (unsigned)fid)).kv("seconds", r.seconds).kv("notes", r.notes).kv("playback_gain", vol / 127.f / r.gain).kv("loop", r.loop);
                if (r.held) j.kv("held_until_stopped", true);
                if (r.loop) j.kv("loop_start_seconds", r.loop_start).kv("loop_end_seconds", r.loop_end);
                if (r.truncated) { j.kv("truncated", true); warn.push_back(n + ": render stopped at the time limit"); }
                if (r.missing) { j.kv("notes_without_sample", r.missing); warn.push_back(fmt("%s: %u notes had no sample", n.c_str(), (unsigned)r.missing)); }
            } else if (type == 3) {
                u32 idx = d.r32(x.at);
                j.kv("index", idx).kv("alloc_tracks", d.r32(x.at + 4)).kv("channel_priority", (int)d.r8(x.at + 8)).kv("release_priority_fix", (int)d.r8(x.at + 9));
                if (fid >= files.size() || !files[fid].ok) throw Error("wave sound file missing");
                Sub f(files[fid].data);
                if (rwsd_cached != fid) { rwsd.clear(); rwsd[fid] = load_waves(f, files[fid].wave, warn, fmt("file %u", (unsigned)fid)); rwsd_cached = fid; }
                if (idx >= f.f.r32(f.body)) throw Error("wave sound index out of range");
                size_t w = f.ref(f.body + 4 + idx * 8).at;
                Ref wi = f.ref(w), tt = f.ref(w + 8), nt = f.ref(w + 16);
                float pitch = f.f.rf(wi.at);
                j.kv("pitch", pitch).kv("pan", (int)f.f.r8(wi.at + 4)).kv("surround_pan", (int)f.f.r8(wi.at + 5));
                j.kv("fx_send_a", (int)f.f.r8(wi.at + 6)).kv("fx_send_b", (int)f.f.r8(wi.at + 7)).kv("fx_send_c", (int)f.f.r8(wi.at + 8)).kv("main_send", (int)f.f.r8(wi.at + 9));
                j.key("tracks").arr();
                if (tt.ok) for (u32 t = 0, tn = f.f.r32(tt.at); t < tn; t++) {
                    Ref ti = f.ref(tt.at + 4 + t * 8), ev = f.ref(ti.at);
                    j.arr();                          // [position, length, note index]
                    if (ev.ok) for (u32 e = 0, en = f.f.r32(ev.at); e < en; e++) {
                        size_t eo = f.ref(ev.at + 4 + e * 8).at;
                        j.arr(true).v(f.f.rf(eo)).v(f.f.rf(eo + 4)).v(f.f.r32(eo + 8)).end();
                    }
                    j.end();
                }
                j.end().key("notes").arr();
                if (nt.ok) for (u32 k = 0, kn = f.f.r32(nt.at); k < kn; k++) {
                    Region r = region(f.f, f.ref(nt.at + 4 + k * 8).at);
                    j.obj();
                    region_json(j, r);
                    const auto& ws = rwsd[fid];
                    if (r.wave >= 0 && (size_t)r.wave < ws.size() && ws[r.wave]) {
                        // Samples stay untouched; the playback pitch goes into the sample rate.
                        Wave c = *ws[r.wave];
                        double ratio = pitch * r.tune * pow(2.0, (60 - r.key) / 12.0);
                        if (ratio > 0.01 && ratio < 100) c.rate = (int)lround(c.rate * ratio);
                        std::string rn = k ? "sounds/" + base + fmt(".note%u.wav", (unsigned)k) : rel;
                        write_wav(out, path + "/" + rn, c);
                        j.kv("wav", rn).kv("playback_gain", vol / 127.f * (r.volume / 127.f));
                        wave_json(j, c);
                    } else warn.push_back(n + ": wave missing");
                    j.end();
                }
                j.end();
            } else if (type == 2) {
                j.kv("start_position", d.r32(x.at)).kv("alloc_channels", (int)d.r16(x.at + 4)).kv("alloc_track_flags", (int)d.r16(x.at + 6));
                if (fid < files.size() && files[fid].ok && files[fid].data.tag(0, "RSTM")) {
                    Wave w = parse_rstm(files[fid].data);
                    write_wav(out, wav, w);
                    j.kv("wav", rel);
                    wave_json(j, w);
                } else {
                    Ref ext = fid < fs.size() && fs[fid] ? ref(fs[fid] + 12, info) : Ref{0, 0, 0, false};
                    j.kv("external_file", ext.ok ? d.str(ext.at) : std::string());
                }
            }
        } catch (const std::exception& e) {
            j.close_to(level);
            j.kv("error", e.what());
            warn.push_back("sound " + n + ": " + e.what());
        }
        j.end();
    }
    j.end().end();
    out.write(path + "/sounds.json", j.s);
}

}  // namespace

void convert_brsar(View d, Sink& out, const std::string& path, std::vector<std::string>& warnings) {
    Sar(d, out, path, warnings).run();
}

}  // namespace mnw
