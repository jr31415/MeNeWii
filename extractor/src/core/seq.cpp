// Sequences as files: every command in JSON, and the sound rendered to WAV. Both go through the
// decoder in synth.cpp, so what is documented in the JSON is what gets played.
#include <cmath>

#include "synth.h"

namespace mnw {

std::string rseq_json(View d, const std::map<u32, std::string>& labels, const std::vector<u32>& entries) {
    std::map<u32, Cmd> seen;
    std::vector<u32> todo(entries);
    for (auto& l : labels) todo.push_back(l.first);
    std::vector<std::string> errors;
    while (!todo.empty()) {
        u32 p = todo.back();
        todo.pop_back();
        while (!seen.count(p)) {
            try {
                Cmd c = decode_cmd(d, p);
                seen[p] = c;
                if (c.op == 0x89 || c.op == 0x8A) todo.push_back(c.a[0]);
                if (c.op == 0x88) todo.push_back(c.a[1]);
                if ((c.op == 0x89 || c.op == 0xFD || c.op == 0xFF) && !c.cond) break;
                p = c.next;
            } catch (const std::exception& e) { errors.push_back(e.what()); break; }
        }
    }
    Json j;
    j.obj().kv("format", "rseq").kv("default_tempo", 120).kv("default_timebase", 48);
    j.key("labels").obj();
    for (auto& l : labels) j.kv(l.second.c_str(), l.first);
    j.end().key("commands").arr();
    for (auto& e : seen) {
        const Cmd& c = e.second;
        j.arr(true).v(e.first).v(c.name);             // [offset, name, args..., {modifiers}]
        if (c.op < 0x80) j.v(c.op);
        for (int i = 0; i < c.n; i++) {
            if (i == c.n - 1 && c.last == RANDOM) j.obj().key("random").arr(true).v((int)c.lo).v((int)c.hi).end().end();
            else if (i == c.n - 1 && c.last == VAR) j.obj().kv("var", c.a[i]).end();
            else j.v(c.a[i]);
        }
        if (c.cond || c.time) {
            j.obj();
            if (c.cond) j.kv("if", true);
            if (c.time == 0xA3) j.kv("over_ticks", (int)c.t0);
            if (c.time == 0xA4) j.key("over_ticks_random").arr(true).v((int)c.t0).v((int)c.t1).end();
            if (c.time == 0xA5) j.kv("over_ticks_var", (int)c.t0);
            j.end();
        }
        j.end();
    }
    j.end();
    if (!errors.empty()) { j.key("errors").arr(); for (auto& x : errors) j.v(x); j.end(); }
    j.end();
    return j.s;
}

static RenderInfo render_pass(View d, u32 start, const Bank& bank, float gain, float& peak, Sink& out, const std::string& path) {
    const u32 kMax = 8 * 60 * kMixRate;               // no menu cue is remotely this long
    Sequence p(d, start, bank);
    WavStream wav(out, path, kMixRate);
    RenderInfo r;
    u32 tail = 0, held_from = 0, held_to = 0;
    s32 buf[kMixFrame * 2];
    s16 pcm[kMixFrame * 2];
    while (true) {
        p.ticks();
        // Intro + two passes: the second pass carries the ringing tail of the first,
        // so looping between its two ends is seamless.
        if (p.loop_at.size() >= 2) break;
        if (!r.held && p.active()) if (double l = p.held_loop()) { r.held = true; held_from = wav.frames; held_to = held_from + (u32)l; }
        if (!p.active() && (p.voices.empty() || (tail += kMixFrame) > 10u * kMixRate)) break;
        if (wav.frames >= kMax) { r.truncated = true; break; }
        std::memset(buf, 0, sizeof buf);
        p.mix({buf}, gain);
        for (int i = 0; i < kMixFrame * 2; i++) {
            const s32 x = (buf[i] + (1 << (kMixShift - 1))) >> kMixShift;
            if (std::abs(x) > peak) peak = (float)std::abs(x);
            pcm[i] = (s16)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
        }
        if (r.held && wav.frames + kMixFrame >= held_to) { wav.put(pcm, held_to - wav.frames); break; }
        wav.put(pcm, kMixFrame);
    }
    r.loop = p.loop_at.size() >= 2 && p.loop_at[1] > p.loop_at[0];
    if (r.loop) { r.loop_start = (double)p.loop_at[0] / kMixRate; r.loop_end = (double)p.loop_at[1] / kMixRate; }
    u32 ls = r.loop ? p.loop_at[0] : 0, le = r.loop ? p.loop_at[1] : 0;
    if (r.held) { r.loop = true; ls = held_from; le = held_to; r.loop_start = (double)ls / kMixRate; r.loop_end = (double)le / kMixRate; }
    r.seconds = (double)wav.frames / kMixRate;
    r.notes = r.loop ? p.loop_notes : p.notes;
    r.missing = p.missing;
    wav.finish(r.loop, ls, le);
    r.gain = gain;
    return r;
}

// Rendered at full level; only if that would clip, once more with less gain.
RenderInfo render_seq(View d, u32 start, u32, const Bank& bank, Sink& out, const std::string& path) {
    float peak = 0;
    RenderInfo r = render_pass(d, start, bank, 1.f, peak, out, path);
    if (peak > 32767.f) { float g = 32000.f / peak; peak = 0; r = render_pass(d, start, bank, g, peak, out, path); }
    return r;
}

}  // namespace mnw
