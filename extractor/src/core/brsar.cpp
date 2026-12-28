// BRSAR sound archive: opening it, and every table to JSON, every wave to WAV, every sequence rendered.
#include "brsar.h"

#include <cmath>

namespace mnw {
namespace {

void region_json(Json& j, const Region& r) {
    j.kv("wave", r.wave).kv("attack", (int)r.attack).kv("decay", (int)r.decay).kv("sustain", (int)r.sustain).kv("release", (int)r.release);
    j.kv("hold", (int)r.hold).kv("note_off_type", (int)r.note_off).kv("alternate_assign", (int)r.alt).kv("original_key", (int)r.key);
    j.kv("volume", (int)r.volume).kv("pan", (int)r.pan).kv("surround_pan", (int)r.surround).kv("tune", r.tune);
}

// Instrument: direct region, or key ranges / key index, each possibly split by velocity.
void collect(const SarBody& s, const SarRef& r, int level, Zone z, std::vector<Zone>& out) {
    if (!r.ok || r.type == 4) return;
    auto clip = [&](int lo, int hi) {
        Zone q = z;
        if (level == 0) { q.key_lo = lo; q.key_hi = hi; } else { q.vel_lo = lo; q.vel_hi = hi; }
        return q;
    };
    if (r.type == 1) { z.r = SoundArchive::region(s.f, r.at); out.push_back(z); }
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

}  // namespace

Region SoundArchive::region(View f, size_t o) {
    Region r;
    r.wave = f.rs32(o);
    r.attack = f.r8(o + 4); r.decay = f.r8(o + 5); r.sustain = f.r8(o + 6); r.release = f.r8(o + 7); r.hold = f.r8(o + 8);
    r.note_off = f.r8(o + 10); r.alt = f.r8(o + 11);
    r.key = f.r8(o + 12); r.volume = f.r8(o + 13); r.pan = f.r8(o + 14); r.surround = f.r8(o + 15);
    r.tune = f.rf(o + 16);
    return r;
}

SoundArchive::SoundArchive(View data) : d(data) {
    size_t symb = d.r32(16);
    info = d.r32(24) + 8;
    if (symb && d.tag(symb, "SYMB")) {
        size_t base = symb + 8, st = base + d.r32(base);
        for (u32 i = 0, n = d.r32(st); i < n; i++) names.push_back(d.str(base + d.r32(st + 4 + i * 4)));
    }
    auto table = [&](size_t at) {
        std::vector<size_t> v;
        SarRef r = ref(at);
        if (r.ok) for (u32 i = 0, n = d.r32(r.at); i < n; i++) { SarRef e = ref(r.at + 4 + i * 8); v.push_back(e.ok ? e.at : 0); }
        return v;
    };
    sounds = table(info); banks = table(info + 8); players = table(info + 16); file_infos = table(info + 24); groups = table(info + 32);
    files.resize(file_infos.size());
    for (size_t g : groups) {
        if (!g) continue;
        size_t go = d.r32(g + 16), gw = d.r32(g + 24);
        SarRef items = ref(g + 32);
        if (items.ok && !ref(g + 8).ok) for (u32 i = 0, n = d.r32(items.at); i < n; i++) {
            size_t it = ref(items.at + 4 + i * 8).at;
            u32 id = d.r32(it);
            if (id >= files.size() || files[id].ok) continue;
            try {
                files[id].data = d.sub(go + d.r32(it + 4), d.r32(it + 8));
                u32 wl = d.r32(it + 16);
                if (wl) files[id].wave = d.sub(gw + d.r32(it + 12), wl);
                files[id].ok = true;
            } catch (const std::exception& e) { problems.push_back(fmt("file %u: %s", (unsigned)id, e.what())); }
        }
    }
}

SoundArchive::Sound SoundArchive::sound(size_t i) const {
    size_t s = sounds.at(i);
    if (!s) throw Error("no such sound");
    Sound x;
    x.name = name(d.r32(s));
    x.file = d.r32(s + 4); x.player = d.r32(s + 8);
    x.space = ref(s + 12); x.detail = ref(s + 24);
    x.volume = d.r8(s + 20); x.priority = d.r8(s + 21); x.type = d.r8(s + 22); x.remote_filter = d.r8(s + 23);
    x.param[0] = d.r32(s + 32); x.param[1] = d.r32(s + 36);
    x.pan_mode = d.r8(s + 40); x.pan_curve = d.r8(s + 41); x.actor_player = d.r8(s + 42);
    return x;
}

int SoundArchive::find(const std::string& n) const {
    for (size_t i = 0; i < sounds.size(); i++) if (sounds[i] && name(d.r32(sounds[i])) == n) return (int)i;
    return -1;
}

// Waves come either as a WAVE table inside the file (old) or as an RWAR archive (new).
std::vector<std::shared_ptr<Wave>> SoundArchive::waves(u32 file, const std::string& who) {
    if (file >= files.size() || !files[file].ok) throw Error("file missing");
    const SarBody s(files[file].data);
    const View wd = files[file].wave;
    std::vector<std::shared_ptr<Wave>> v;
    auto add = [&](u32 i, auto&& read) {
        try { v.push_back(std::make_shared<Wave>(read())); }
        catch (const std::bad_alloc&) { throw; }
        catch (const std::exception& e) { v.push_back(nullptr); problems.push_back(fmt("%s wave %u: %s", who.c_str(), (unsigned)i, e.what())); }
    };
    if (s.wave && s.f.tag(s.wave, "WAVE")) {
        // RBNK lists its waves as references (relative to the block body), RWSD as plain
        // offsets (relative to the block itself).
        u32 n = s.f.r32(s.wave + 8);
        bool refs = n && s.f.r8(s.wave + 12) == 1;
        for (u32 i = 0; i < n; i++) add(i, [&] { size_t at = refs ? s.wave + 8 + s.f.r32(s.wave + 16 + i * 8) : s.wave + s.f.r32(s.wave + 12 + i * 4); return parse_wave_info(s.f, at, at, wd); });
    } else if (wd.tag(0, "RWAR")) {
        size_t tabl = wd.r32(16), dat = wd.r32(24);
        for (u32 i = 0, n = wd.r32(tabl + 8); i < n; i++) add(i, [&] {
            size_t o = dat + wd.r32(tabl + 12 + i * 12 + 4);
            if (!wd.tag(o, "RWAV") && wd.tag(o + 8, "RWAV")) o += 8;
            return parse_rwav(wd.from(o));
        });
    } else if (wd.tag(0, "RWAV")) add(0, [&] { return parse_rwav(wd); });
    else problems.push_back(who + ": no wave data found");
    return v;
}

std::shared_ptr<Bank> SoundArchive::bank(u32 i) {
    if (i >= banks.size() || !banks[i]) throw Error("bank missing");
    u32 file = d.r32(banks[i] + 4);
    if (file >= files.size() || !files[file].ok || !files[file].data.tag(0, "RBNK")) throw Error("no data");
    const SarBody s(files[file].data);
    auto b = std::make_shared<Bank>();
    b->waves = waves(file, "bank " + name(d.r32(banks[i])));
    for (u32 k = 0, n = s.f.r32(s.body); k < n; k++) {
        std::vector<Zone> zones;
        collect(s, s.ref(s.body + 4 + k * 8), 0, Zone{0, 127, 0, 127, Region()}, zones);
        b->prog.push_back(std::move(zones));
    }
    return b;
}

View SoundArchive::sequence(u32 file) const {
    if (file >= files.size() || !files[file].ok) throw Error("sequence file missing");
    View f = files[file].data;
    size_t data = f.r32(16);
    return f.sub(data, f.r32(20)).from(f.r32(data + 8));
}

void convert_brsar(View data, Sink& out, const std::string& path, std::vector<std::string>& warn) {
    SoundArchive ar(data);
    const View d = ar.d;
    auto name = [&](size_t at) { return ar.name(d.r32(at)); };
    Json j;
    j.obj().kv("source", path).kv("version", (int)d.r16(6));

    j.key("groups").arr();
    for (size_t g : ar.groups) {
        if (!g) { j.null(); continue; }
        SarRef ext = ar.ref(g + 8), items = ar.ref(g + 32);
        j.obj().kv("name", name(g)).kv("external_file", ext.ok ? d.str(ext.at) : std::string()).key("files").arr(true);
        if (items.ok) for (u32 i = 0, n = d.r32(items.at); i < n; i++) j.v(d.r32(ar.ref(items.at + 4 + i * 8).at));
        j.end().end();
    }
    j.end().key("players").arr();
    for (size_t p : ar.players) { if (!p) { j.null(); continue; } j.obj().kv("name", name(p)).kv("max_sounds", (int)d.r8(p + 4)).kv("heap_size", d.r32(p + 8)).end(); }
    j.end().key("files").arr();
    for (size_t i = 0; i < ar.files.size(); i++) {
        const size_t f = ar.file_infos[i];
        const View v = ar.files[i].data;
        if (!f) { j.null(); continue; }
        SarRef ext = ar.ref(f + 12);
        j.obj().kv("type", v.n ? v.str(0, 4) : "none").kv("size", d.r32(f)).kv("wave_size", d.r32(f + 4));
        j.kv("external_file", ext.ok ? d.str(ext.at) : std::string()).end();
        if (ext.ok) warn.push_back("references external file " + d.str(ext.at));
        if (v.n) out.write(path + fmt("/files/%03u.%s", (unsigned)i, safe_name(lower(v.str(0, 4))).c_str()), v.p, v.n);
    }
    j.end();

    // Banks: instruments + samples, kept for rendering.
    std::map<u32, std::shared_ptr<Bank>> loaded;
    j.key("banks").arr();
    for (size_t bi = 0; bi < ar.banks.size(); bi++) {
        if (!ar.banks[bi]) { j.null(); continue; }
        std::string bn = name(ar.banks[bi]);
        j.obj().kv("name", bn).kv("file", d.r32(ar.banks[bi] + 4)).end();
        try {
            auto b = ar.bank((u32)bi);
            std::string dir = path + "/banks/" + safe_name(bn.empty() ? fmt("bank_%u", (unsigned)bi) : bn);
            Json q;
            q.obj().kv("name", bn).key("instruments").arr();
            for (size_t i = 0; i < b->prog.size(); i++) {
                q.obj().kv("program", (u32)i).key("regions").arr();
                for (const Zone& z : b->prog[i]) {
                    q.obj().key("keys").arr(true).v(z.key_lo).v(z.key_hi).end().key("velocities").arr(true).v(z.vel_lo).v(z.vel_hi).end();
                    region_json(q, z.r);
                    q.end();
                }
                q.end().end();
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
    for (size_t i = 0; i < ar.sounds.size(); i++) if (ar.sounds[i]) { SoundArchive::Sound x = ar.sound(i); if (x.type == ar.kSequence && x.detail.ok) entries[x.file].push_back(d.r32(x.detail.at)); }
    for (auto& e : entries) try {
        View body = ar.sequence(e.first), f = ar.files[e.first].data;
        size_t labl = f.r32(24);
        std::map<u32, std::string> labels;
        if (labl && f.tag(labl, "LABL")) for (u32 i = 0, n = f.r32(labl + 8); i < n; i++) {
            size_t o = labl + 8 + f.r32(labl + 12 + i * 4);
            labels[f.r32(o)] = f.str(o + 8, f.r32(o + 4));
        }
        out.write(path + fmt("/sequences/%03u.json", (unsigned)e.first), rseq_json(body, labels, e.second));
    } catch (const std::exception& x) { warn.push_back(fmt("sequence file %u: %s", (unsigned)e.first, x.what())); }

    std::vector<std::shared_ptr<Wave>> rwsd;
    u32 rwsd_file = (u32)-1;
    std::set<std::string> used;
    j.key("sounds").arr();
    for (size_t i = 0; i < ar.sounds.size(); i++) {
        if (!ar.sounds[i]) { j.null(); continue; }
        const SoundArchive::Sound x = ar.sound(i);
        const std::string& n = x.name;
        const size_t at = x.detail.at;
        j.obj().kv("id", (u32)i).kv("name", n).kv("type", x.type == ar.kSequence ? "sequence" : x.type == ar.kStream ? "stream" : x.type == ar.kWave ? "wave" : "unknown");
        j.kv("file", x.file).kv("player", x.player).kv("volume", x.volume).kv("priority", x.priority).kv("remote_filter", x.remote_filter);
        j.key("user_params").arr(true).v(x.param[0]).v(x.param[1]).end();
        j.kv("pan_mode", x.pan_mode).kv("pan_curve", x.pan_curve).kv("actor_player", x.actor_player);
        if (x.space.ok) j.key("sound_3d").obj().kv("flags", d.r32(x.space.at)).kv("decay_curve", (int)d.r8(x.space.at + 4)).kv("decay_ratio", (int)d.r8(x.space.at + 5)).kv("doppler", (int)d.r8(x.space.at + 6)).end();
        std::string base = safe_name(n.empty() ? fmt("sound_%04u", (unsigned)i) : n);
        if (!used.insert(lower(base)).second) base += fmt("_%u", (unsigned)i);
        std::string rel = "sounds/" + base + ".wav", wav = path + "/" + rel;
        size_t level = j.depth();
        try {
            if (!x.detail.ok) throw Error("no detail record");
            if (x.type == ar.kSequence) {
                u32 off = d.r32(at), bank = d.r32(at + 4), tracks = d.r32(at + 8);
                j.kv("offset", off).kv("bank", bank).kv("alloc_tracks", tracks).kv("channel_priority", (int)d.r8(at + 12)).kv("release_priority_fix", (int)d.r8(at + 13));
                if (!loaded.count(bank)) throw Error("bank missing");
                RenderInfo r = render_seq(ar.sequence(x.file), off, tracks, *loaded[bank], out, wav);
                j.kv("wav", rel).kv("sequence", fmt("sequences/%03u.json", (unsigned)x.file)).kv("seconds", r.seconds).kv("notes", r.notes).kv("playback_gain", x.volume / 127.f / r.gain).kv("loop", r.loop);
                if (r.held) j.kv("held_until_stopped", true);
                if (r.loop) j.kv("loop_start_seconds", r.loop_start).kv("loop_end_seconds", r.loop_end);
                if (r.truncated) { j.kv("truncated", true); warn.push_back(n + ": render stopped at the time limit"); }
                if (r.missing) { j.kv("notes_without_sample", r.missing); warn.push_back(fmt("%s: %u notes had no sample", n.c_str(), (unsigned)r.missing)); }
            } else if (x.type == ar.kWave) {
                u32 idx = d.r32(at);
                j.kv("index", idx).kv("alloc_tracks", d.r32(at + 4)).kv("channel_priority", (int)d.r8(at + 8)).kv("release_priority_fix", (int)d.r8(at + 9));
                if (rwsd_file != x.file) { rwsd = ar.waves(x.file, fmt("file %u", (unsigned)x.file)); rwsd_file = x.file; }
                const SarBody f(ar.files[x.file].data);
                if (idx >= f.f.r32(f.body)) throw Error("wave sound index out of range");
                size_t w = f.ref(f.body + 4 + idx * 8).at;
                SarRef wi = f.ref(w), tt = f.ref(w + 8), nt = f.ref(w + 16);
                float pitch = f.f.rf(wi.at);
                j.kv("pitch", pitch).kv("pan", (int)f.f.r8(wi.at + 4)).kv("surround_pan", (int)f.f.r8(wi.at + 5));
                j.kv("fx_send_a", (int)f.f.r8(wi.at + 6)).kv("fx_send_b", (int)f.f.r8(wi.at + 7)).kv("fx_send_c", (int)f.f.r8(wi.at + 8)).kv("main_send", (int)f.f.r8(wi.at + 9));
                j.key("tracks").arr();
                if (tt.ok) for (u32 t = 0, tn = f.f.r32(tt.at); t < tn; t++) {
                    SarRef ti = f.ref(tt.at + 4 + t * 8), ev = f.ref(ti.at);
                    j.arr();                          // [position, length, note index]
                    if (ev.ok) for (u32 e = 0, en = f.f.r32(ev.at); e < en; e++) {
                        size_t eo = f.ref(ev.at + 4 + e * 8).at;
                        j.arr(true).v(f.f.rf(eo)).v(f.f.rf(eo + 4)).v(f.f.r32(eo + 8)).end();
                    }
                    j.end();
                }
                j.end().key("notes").arr();
                if (nt.ok) for (u32 k = 0, kn = f.f.r32(nt.at); k < kn; k++) {
                    Region r = ar.region(f.f, f.ref(nt.at + 4 + k * 8).at);
                    j.obj();
                    region_json(j, r);
                    if (r.wave >= 0 && (size_t)r.wave < rwsd.size() && rwsd[r.wave]) {
                        // Samples stay untouched; the playback pitch goes into the sample rate.
                        Wave c = *rwsd[r.wave];
                        double ratio = pitch * r.tune * pow(2.0, (60 - r.key) / 12.0);
                        if (ratio > 0.01 && ratio < 100) c.rate = (int)lround(c.rate * ratio);
                        std::string rn = k ? "sounds/" + base + fmt(".note%u.wav", (unsigned)k) : rel;
                        write_wav(out, path + "/" + rn, c);
                        j.kv("wav", rn).kv("playback_gain", x.volume / 127.f * (r.volume / 127.f));
                        wave_json(j, c);
                    } else warn.push_back(n + ": wave missing");
                    j.end();
                }
                j.end();
            } else if (x.type == ar.kStream) {
                j.kv("start_position", d.r32(at)).kv("alloc_channels", (int)d.r16(at + 4)).kv("alloc_track_flags", (int)d.r16(at + 6));
                if (x.file < ar.files.size() && ar.files[x.file].ok && ar.files[x.file].data.tag(0, "RSTM")) {
                    Wave w = parse_rstm(ar.files[x.file].data);
                    write_wav(out, wav, w);
                    j.kv("wav", rel);
                    wave_json(j, w);
                } else {
                    SarRef ext = x.file < ar.file_infos.size() && ar.file_infos[x.file] ? ar.ref(ar.file_infos[x.file] + 12) : SarRef{0, 0, 0, false};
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
    warn.insert(warn.end(), ar.problems.begin(), ar.problems.end());
}

}  // namespace mnw
