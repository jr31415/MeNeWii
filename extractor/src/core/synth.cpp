// The sequence player: what it does when, and how loud. All numbers follow the console's sound
// library; checked against recordings of the real Wii Menu.
#include "synth.h"

#include <algorithm>
#include <cmath>

namespace mnw {
namespace {

enum Arg { NONE, A_U8, A_S8, A_S16, A_VAR, A_U24, A_U16 };
struct Op { const char* name; Arg a, b; };

const Op* op_info(int c) {
    static const std::map<int, Op> t = {
        {0x80, {"wait", A_VAR, NONE}}, {0x81, {"program", A_VAR, NONE}}, {0x88, {"open_track", A_U8, A_U24}},
        {0x89, {"jump", A_U24, NONE}}, {0x8A, {"call", A_U24, NONE}},
        {0xB0, {"timebase", A_U8, NONE}}, {0xB1, {"env_hold", A_S8, NONE}}, {0xB2, {"monophonic", A_U8, NONE}},
        {0xB3, {"velocity_range", A_U8, NONE}}, {0xB4, {"biquad_type", A_U8, NONE}}, {0xB5, {"biquad_value", A_U8, NONE}},
        {0xC0, {"pan", A_U8, NONE}}, {0xC1, {"volume", A_U8, NONE}}, {0xC2, {"main_volume", A_U8, NONE}},
        {0xC3, {"transpose", A_S8, NONE}}, {0xC4, {"pitch_bend", A_S8, NONE}}, {0xC5, {"bend_range", A_U8, NONE}},
        {0xC6, {"priority", A_U8, NONE}}, {0xC7, {"note_wait", A_U8, NONE}}, {0xC8, {"tie", A_U8, NONE}},
        {0xC9, {"portamento_key", A_U8, NONE}}, {0xCA, {"mod_depth", A_U8, NONE}}, {0xCB, {"mod_speed", A_U8, NONE}},
        {0xCC, {"mod_type", A_U8, NONE}}, {0xCD, {"mod_range", A_U8, NONE}}, {0xCE, {"portamento", A_U8, NONE}},
        {0xCF, {"portamento_time", A_U8, NONE}}, {0xD0, {"attack", A_S8, NONE}}, {0xD1, {"decay", A_S8, NONE}},
        {0xD2, {"sustain", A_S8, NONE}}, {0xD3, {"release", A_S8, NONE}}, {0xD4, {"loop_start", A_U8, NONE}},
        {0xD5, {"expression", A_U8, NONE}}, {0xD6, {"print_var", A_U8, NONE}}, {0xD7, {"surround_pan", A_U8, NONE}},
        {0xD8, {"lpf_cutoff", A_U8, NONE}}, {0xD9, {"fx_send_a", A_U8, NONE}}, {0xDA, {"fx_send_b", A_U8, NONE}},
        {0xDB, {"main_send", A_U8, NONE}}, {0xDC, {"init_pan", A_U8, NONE}}, {0xDD, {"mute", A_U8, NONE}},
        {0xDE, {"fx_send_c", A_U8, NONE}}, {0xDF, {"damper", A_U8, NONE}},
        {0xE0, {"mod_delay", A_S16, NONE}}, {0xE1, {"tempo", A_S16, NONE}}, {0xE3, {"sweep_pitch", A_S16, NONE}},
        {0xFC, {"loop_end", NONE, NONE}}, {0xFD, {"return", NONE, NONE}}, {0xFE, {"alloc_tracks", A_U16, NONE}}, {0xFF, {"end", NONE, NONE}},
        {0xF080, {"var_set", A_U8, A_S16}}, {0xF081, {"var_add", A_U8, A_S16}}, {0xF082, {"var_sub", A_U8, A_S16}},
        {0xF083, {"var_mul", A_U8, A_S16}}, {0xF084, {"var_div", A_U8, A_S16}}, {0xF085, {"var_shift", A_U8, A_S16}},
        {0xF086, {"var_random", A_U8, A_S16}}, {0xF087, {"var_and", A_U8, A_S16}}, {0xF088, {"var_or", A_U8, A_S16}},
        {0xF089, {"var_xor", A_U8, A_S16}}, {0xF08A, {"var_not", A_U8, A_S16}}, {0xF08B, {"var_mod", A_U8, A_S16}},
        {0xF090, {"cmp_eq", A_U8, A_S16}}, {0xF091, {"cmp_ge", A_U8, A_S16}}, {0xF092, {"cmp_gt", A_U8, A_S16}},
        {0xF093, {"cmp_le", A_U8, A_S16}}, {0xF094, {"cmp_lt", A_U8, A_S16}}, {0xF095, {"cmp_ne", A_U8, A_S16}},
        {0xF0E0, {"user_call", A_U16, NONE}}};
    auto i = t.find(c);
    return i == t.end() ? nullptr : &i->second;
}

float square_db(int v) {                              // 0..127 -> attenuation in 0.1 dB
    if (v <= 0) return -723.f;
    float x = 400.f * log10f((v > 127 ? 127 : v) / 127.f);
    return x < -722.f ? -722.f : x;
}
float attack_coef(int a) {
    static const u8 fast[19] = {143, 137, 132, 127, 123, 116, 109, 100, 92, 84, 73, 63, 51, 38, 26, 14, 5, 1, 0};
    int v = a >= 109 ? fast[(a > 127 ? 127 : a) - 109] : 255 - a;
    return powf(v / 256.f, 0.2f);
}
float fall_rate(int r) {                              // 0.1 dB per ms
    if (r >= 127) return 65535.f;
    if (r == 126) return 24.f;
    return r < 50 ? (r * 2 + 1) / 128.f / 5.f : 60.f / (126 - r) / 5.f;
}

}  // namespace

Cmd decode_cmd(View d, u32 p) {
    Cmd c;
    CmdSrc src = IMM;
    int b = d.r8(p++);
    for (;;) {                                        // prefixes can stack
        if (b == 0xA0) src = RANDOM;
        else if (b == 0xA1) src = VAR;
        else if (b == 0xA2) c.cond = true;
        else if (b >= 0xA3 && b <= 0xA5) c.time = b;
        else break;
        b = d.r8(p++);
    }
    Arg args[2] = {A_U8, A_VAR};
    if (b >= 0x80) {
        if (b == 0xF0) b = 0xF000 | d.r8(p++);
        const Op* o = op_info(b);
        if (!o) throw Error(fmt("unknown sequence command 0x%02x at 0x%x", (unsigned)b, (unsigned)(p - 1)));
        c.name = o->name;
        args[0] = o->a; args[1] = o->b;
    }
    c.op = b;
    c.n = args[0] == NONE ? 0 : args[1] == NONE ? 1 : 2;
    for (int i = 0; i < c.n; i++) {
        if (i == c.n - 1 && src != IMM) {
            c.last = src;
            if (src == RANDOM) { c.lo = d.rs16(p); c.hi = d.rs16(p + 2); p += 4; }
            else c.a[i] = d.r8(p++);
            continue;
        }
        switch (args[i]) {
            case A_U8: c.a[i] = d.r8(p++); break;
            case A_S8: c.a[i] = d.rs8(p++); break;
            case A_S16: c.a[i] = d.rs16(p); p += 2; break;
            case A_U16: c.a[i] = d.r16(p); p += 2; break;
            case A_U24: c.a[i] = (s32)d.r24(p); p += 3; break;
            case A_VAR: { u32 v = 0; u8 x; int g = 0; do { x = d.r8(p++); v = v << 7 | (x & 127); } while (x & 128 && ++g < 5); c.a[i] = (s32)v; break; }
            case NONE: break;
        }
    }
    if (c.time == 0xA3) { c.t0 = d.rs16(p); p += 2; }
    else if (c.time == 0xA4) { c.t0 = d.rs16(p); c.t1 = d.rs16(p + 2); p += 4; }
    else if (c.time == 0xA5) c.t0 = d.r8(p++);
    c.next = p;
    return c;
}

void Envelope::set(int attack, int h, int decay, int sustain, int rel) {
    ka = attack_coef(attack); kd = fall_rate(decay); ks = square_db(sustain); kr = fall_rate(rel);
    hold = (h + 1) * (h + 1) / 4;
}
void Envelope::ms(int n) {
    while (n--) switch (st) {
        case ATTACK: v *= ka; if (v > -1 / 32.f) { v = 0; st = HOLD; } break;
        case HOLD: if (hold-- <= 0) st = DECAY; break;
        case DECAY: v -= kd; if (v <= ks) { v = ks; st = SUSTAIN; } break;
        case SUSTAIN: break;
        case RELEASE: v -= kr; break;
    }
}

// The sound chip reads between samples with a filter over four of them, in 128 fine steps. Fast
// playback uses a lower cut-off, so that nothing folds back into the audible range.
struct Taps {
    s16 t[3][128][4];
    Taps() {
        static const double kCut[] = {0.25, 0.385, 0.5};
        for (int k = 0; k < 3; k++) for (int i = 0; i < 128; i++) {
            double h[4], sum = 0;
            for (int j = 0; j < 4; j++) {
                const double x = i / 128.0 + 1 - j, y = 2 * kCut[k] * x * M_PI;
                sum += h[j] = (y == 0 ? 1 : sin(y) / y) * (0.54 + 0.46 * cos(M_PI * x / 2));
            }
            for (int j = 0; j < 4; j++) t[k][i][j] = (s16)lround(h[j] / sum * 32767);
        }
    }
};
static const Taps taps;

bool WaveReader::mix(const MixBus& bus, double rate, float level, float pan) {
    const bool loop = w->loop;
    const s32 end = loop ? (s32)w->loop_end : (s32)w->frames(), len = loop ? end - (s32)w->loop_start : 0;
    const u32 inc = (u32)std::min(rate * 65536 + 0.5, 65536.0 * 1024);
    const s16 (*tap)[4] = taps.t[rate > 4 / 3.0 ? 0 : rate > 1.0001 ? 1 : 2];
    const int chans = w->ch.size() > 1 ? 2 : 1;
    const s32 pos0 = pos;
    const u32 frac0 = frac;
    const s32 sa = bus.a ? (s32)(send_a * 256) : 0, sb = bus.b ? (s32)(send_b * 256) : 0;
    bool alive = true;
    for (int c = 0; c < chans; c++) {
        float p = bus.mono ? 0 : chans == 2 ? pan + (c ? 1 : -1) : pan;
        p = p < -1 ? -1 : p > 1 ? 1 : p;
        const float to[2] = {level * sqrtf((1 - p) * .5f), level * sqrtf((1 + p) * .5f)};
        float* g = gain[c];
        if (g[0] < 0) { g[0] = to[0]; g[1] = to[1]; }
        // Volumes with 16 fractional bits, moving evenly towards the new ones.
        s32 vl = (s32)(g[0] * 65536), vr = (s32)(g[1] * 65536);
        const s32 dl = ((s32)(to[0] * 65536) - vl) / kMixFrame, dr = ((s32)(to[1] * 65536) - vr) / kMixFrame;
        g[0] = to[0]; g[1] = to[1];
        const s16* s = w->ch[c].data();
        s32 at = pos0;
        u32 fr = frac0;
        s32 out[kMixFrame * 2];
        int n = 0;
        auto put = [&](s32 x) {
            out[n * 2] = x * (vl >> 2) >> (14 - kMixShift);
            out[n * 2 + 1] = x * (vr >> 2) >> (14 - kMixShift);
            vl += dl; vr += dr;
            n++;
        };
        alive = true;
        while (n < kMixFrame) {
            // First the steps that stay clear of both ends of the sample ...
            const s32 room = end - 4 - at;
            const u64 steps = at >= 0 && room >= 0 ? (inc ? (((u64)room + 1) * 65536 - 1 - fr) / inc : kMixFrame) : 0;
            const int stop = n + (int)std::min<u64>(steps, kMixFrame - n);
            while (n < stop) {
                fr += inc; at += fr >> 16; fr &= 0xFFFF;
                const s16 *k = tap[fr >> 9], *v = s + at;
                put((v[0] * k[0] + v[1] * k[1] + v[2] * k[2] + v[3] * k[3]) >> 15);
            }
            if (n >= kMixFrame) break;
            // ... then one that does not.
            fr += inc; at += fr >> 16; fr &= 0xFFFF;
            if (!loop && at + 4 > end) { alive = false; break; }
            if (loop && at >= end) at = end - len + (at - end) % len;
            const s16* k = tap[fr >> 9];
            s32 x = 0;
            for (int j = 0; j < 4; j++) { const s32 q = at + j; if (q >= 0) x += s[q < end ? q : end - len + (q - end) % len] * k[j]; }
            put(x >> 15);
        }
        pos = at; frac = fr;
        for (int i = 0; i < n * 2; i++) bus.main[i] += out[i];
        if (sa) for (int i = 0; i < n * 2; i++) bus.a[i] += out[i] * sa >> 8;
        if (sb) for (int i = 0; i < n * 2; i++) bus.b[i] += out[i] * sb >> 8;
    }
    return alive;
}

const Region* Bank::find(u32 p, int key, int vel) const {
    if (p >= prog.size()) return nullptr;
    for (const Zone& z : prog[p]) if (key >= z.key_lo && key <= z.key_hi && vel >= z.vel_lo && vel <= z.vel_hi) return &z.r;
    return nullptr;
}

Sequence::Sequence(View v, u32 start, const Bank& b) : d(v), bank(b) {
    main.set(127, 0);
    for (s16& x : vars) x = -1;
    voices.reserve(64);
    loop_at.reserve(2);
    tr[0].on = true;
    tr[0].pc = start;
}

s16& Sequence::var(Track& t, int i) { static s16 none; return i < 32 ? vars[i] : i < 48 ? t.var[i - 32] : (none = -1); }

int Sequence::random(int lo, int hi) {
    rng = rng * 1664525u + 1013904223u;
    return lo + (int)((u64)(rng >> 16) * (u32)(hi - lo + 1) >> 16);
}

void Sequence::note(int ti, int key, int vel, int len) {
    Track& t = tr[ti];
    key = key + t.transpose;
    key = key < 0 ? 0 : key > 127 ? 127 : key;
    vel = vel * t.vel_range / 127;
    notes++;
    Voice* v = nullptr;
    if (t.tie) for (Voice& x : voices) if (x.track == ti && !x.dead && x.env.st != Envelope::RELEASE) v = &x;
    if (!v) {
        const Region* r = bank.find(t.prog, key, vel);
        const Wave* w = r && r->wave >= 0 && (size_t)r->wave < bank.waves.size() ? bank.waves[r->wave].get() : nullptr;
        if (!w || !w->frames()) { missing++; return; }
        if (voices.size() >= 64) voices.erase(voices.begin());
        voices.push_back(Voice());
        v = &voices.back();
        v->w = w; v->track = ti; v->orig = r->key; v->tune = r->tune;
        v->level = r->volume / 127.f; v->pan = (r->pan - 64) / 63.f; v->ignore_off = r->note_off == 1;
        v->env.set(t.a >= 0 ? t.a : r->attack, t.hold >= 0 ? t.hold : r->hold, t.d >= 0 ? t.d : r->decay, t.s >= 0 ? t.s : r->sustain, t.r >= 0 ? t.r : r->release);
        v->level *= (vel / 127.f) * (vel / 127.f);
    }
    v->key = key;
    v->length = t.tie ? -1 : len > 0 ? len : -1;
    v->sweep = t.sweep + (t.porta ? (float)(t.porta_key - key) : 0);
    v->sweep_t = 0;
    float ms_tick = 60000.f / (tempo * timebase);
    v->sweep_len = t.porta_time == 0 ? (int)(len * ms_tick) : (int)(t.porta_time * t.porta_time * fabsf(v->sweep) * 5 / 4);
    t.porta_key = key;
}

// A jump backwards: the music loops here. Remembers the first two passes of the first track that does it.
void Sequence::looped(int ti, u32 target) {
    if (loop_track < 0) { loop_track = ti; loop_target = target; }
    if (loop_track == ti && loop_target == target && loop_at.size() < 2) { loop_at.push_back(now); loop_notes = notes; }
}

void Sequence::step(int ti) {                         // run one track for one tick
    Track& t = tr[ti];
    if (!t.on) return;
    t.vol.tick(); t.expr.tick(); t.pan.tick(); t.bend.tick();
    if (t.wait_note_end) {
        for (Voice& v : voices) if (v.track == ti && !v.dead) return;
        t.wait_note_end = false;
    }
    if (t.wait > 0 && --t.wait > 0) return;
    for (int guard = 0; t.on && t.wait == 0 && !t.wait_note_end; guard++) {
        if (guard > 20000) { t.on = false; return; }  // runaway loop without a wait
        Cmd c = decode_cmd(d, t.pc);
        u32 at = t.pc;
        t.pc = c.next;
        if (c.cond && !t.cond) continue;
        if (c.n && c.last == RANDOM) c.a[c.n - 1] = random(c.lo, c.hi);
        else if (c.n && c.last == VAR) c.a[c.n - 1] = var(t, c.a[c.n - 1]);
        int gl = c.time == 0xA4 ? random(c.t0, c.t1) : c.time == 0xA5 ? var(t, c.t0) : c.t0;
        s32 x = c.a[0];
        if (c.op < 0x80) {
            if (!t.mute) note(ti, c.op, x, c.a[1]);
            if (t.note_wait) { if (c.a[1] > 0) t.wait = c.a[1]; else t.wait_note_end = true; }
            continue;
        }
        switch (c.op) {
            case 0x80: t.wait = x; break;
            case 0x81: t.prog = x; break;
            case 0x88: if (x > 0 && x < 16 && !tr[x].on) { tr[x] = Track(); tr[x].on = true; tr[x].pc = c.a[1]; } break;
            case 0x89: if ((u32)x <= at && !c.cond && !t.depth) looped(ti, x); t.pc = x; break;
            case 0x8A: if (t.depth < 8) { t.calls[t.depth++] = t.pc; t.pc = x; } break;
            case 0xFD: if (t.depth) t.pc = t.calls[--t.depth]; break;
            case 0xD4: if (t.nested < 8) t.loops[t.nested++] = {t.pc, x}; break;
            case 0xFC:
                if (t.nested) {
                    auto& l = t.loops[t.nested - 1];
                    if (l.left == 0) { looped(ti, l.at); t.pc = l.at; }
                    else if (--l.left > 0) t.pc = l.at;
                    else t.nested--;
                }
                break;
            case 0xFF: t.on = false; for (Voice& v : voices) if (v.track == ti && v.length < 0) release(v); break;
            case 0xB0: if (x > 0) timebase = x; break;
            case 0xB1: t.hold = x; break;
            case 0xB3: t.vel_range = x; break;
            case 0xC0: t.pan.set((float)(x - 64), gl); break;
            case 0xC1: t.vol.set((float)x, gl); break;
            case 0xC2: main.set((float)x, gl); break;
            case 0xC3: t.transpose = x; break;
            case 0xC4: t.bend.set((float)x, gl); break;
            case 0xC5: t.bend_range = x; break;
            case 0xC7: t.note_wait = x; break;
            case 0xC8: t.tie = x; for (Voice& v : voices) if (v.track == ti) release(v); break;
            case 0xC9: t.porta_key = x + t.transpose; t.porta = true; break;
            case 0xCA: t.mod_depth = x; break;
            case 0xCB: t.mod_speed = x; break;
            case 0xCC: t.mod_type = x; break;
            case 0xCD: t.mod_range = x; break;
            case 0xCE: t.porta = x; break;
            case 0xCF: t.porta_time = x; break;
            case 0xD0: t.a = x; break;
            case 0xD1: t.d = x; break;
            case 0xD2: t.s = x; break;
            case 0xD3: t.r = x; break;
            case 0xD5: t.expr.set((float)x, gl); break;
            case 0xD9: t.send_a = x / 127.f; break;
            case 0xDA: t.send_b = x / 127.f; break;
            case 0xDC: t.init_pan = x - 64; break;
            case 0xDD: t.mute = x; break;
            case 0xDF: t.damper = x >= 64; break;
            case 0xE0: t.mod_delay = x; break;
            case 0xE1: if (x > 0) tempo = x; break;
            case 0xE3: t.sweep = x / 64.f; break;
            default:
                if (c.op >= 0xF080 && c.op <= 0xF08B) {
                    s16& v = var(t, x);
                    s32 y = c.a[1];
                    switch (c.op & 15) {
                        case 0: v = (s16)y; break;       case 1: v = (s16)(v + y); break;
                        case 2: v = (s16)(v - y); break; case 3: v = (s16)(v * y); break;
                        case 4: if (y) v = (s16)(v / y); break;
                        case 5: v = (s16)(y >= 0 ? v * (1 << (y & 15)) : v >> (-y & 15)); break;
                        case 6: v = (s16)(y >= 0 ? random(0, y) : -random(0, -y)); break;
                        case 7: v &= (s16)y; break;      case 8: v |= (s16)y; break;
                        case 9: v ^= (s16)y; break;      case 10: v = (s16)~y; break;
                        case 11: if (y) v = (s16)(v % y); break;
                    }
                } else if (c.op >= 0xF090 && c.op <= 0xF095) {
                    s32 v = var(t, x), y = c.a[1];
                    switch (c.op & 15) {
                        case 0: t.cond = v == y; break; case 1: t.cond = v >= y; break; case 2: t.cond = v > y; break;
                        case 3: t.cond = v <= y; break; case 4: t.cond = v < y; break;  case 5: t.cond = v != y; break;
                    }
                }
        }
    }
}

void Sequence::tick() {
    for (Voice& v : voices) if (v.length > 0 && --v.length == 0) { if (tr[v.track].damper) v.length = 1; else release(v); }
    main.tick();
    for (int i = 0; i < 16; i++) step(i);
}

void Sequence::ticks() {
    for (; acc_ >= 1; acc_ -= 1) tick();
    // Measured on the real Wii Menu over 6000 ticks: music runs 0.16 % faster than its written
    // tempo, as if a minute had 234 x 256 milliseconds.
    acc_ += (double)tempo * timebase * (kMixFrame * 1000 / kMixRate) / (234 * 256);
}

void Sequence::mix(const MixBus& bus, float level, float place, float pitch) {
    for (Voice& v : voices) {
        // The console notices a little late that a sample has run out (a sequence may wait for it).
        if (v.ended) { if (++v.ended > 3) v.dead = true; continue; }
        Track& t = tr[v.track];
        v.env.ms(3);
        if (v.env.silent()) { v.dead = true; continue; }
        float semi = v.key - v.orig + t.bend.v / 127.f * t.bend_range;
        if (v.sweep_t < v.sweep_len) { semi += v.sweep * (1 - (float)v.sweep_t / v.sweep_len); v.sweep_t += 3; }
        float db = v.env.v, lfo = 0;
        if (t.mod_depth) {
            float at = v.lfo_t - t.mod_delay * 5;
            if (at > 0) lfo = sinf(at / 1000.f * t.mod_speed * 0.390625f * 6.2831853f) * t.mod_depth / 128.f * t.mod_range;
        }
        v.lfo_t += 3;
        if (t.mod_type == 0) semi += lfo;
        if (t.mod_type == 1) db += lfo * 60;
        float pan = v.pan + (t.pan.v + t.init_pan) / 63.f + (t.mod_type == 2 ? lfo : 0) + place;
        float tv = t.vol.v / 127.f * (t.expr.v / 127.f) * (main.v / 127.f);
        v.send_a = t.send_a; v.send_b = t.send_b;
        if (!v.mix(bus, (double)v.w->rate / kMixRate * v.tune * powf(2.f, semi / 12.f) * pitch, level * v.level * tv * tv * powf(10.f, db / 200.f), pan)) v.ended = 1;
    }
    size_t k = 0;
    for (size_t i = 0; i < voices.size(); i++) if (!voices[i].dead) { if (k != i) voices[k] = voices[i]; k++; }
    voices.resize(k);
    now += kMixFrame;
}

double Sequence::held_loop() const {
    for (int i = 0; i < 16; i++) {
        if (!tr[i].on) continue;
        if (!tr[i].wait_note_end || tr[i].mod_depth) return 0;
    }
    double len = 0;
    for (const Voice& v : voices) {
        if (!v.w->loop || v.length >= 0 || v.env.st != Envelope::SUSTAIN || v.sweep_t < v.sweep_len) return 0;
        const Track& t = tr[v.track];
        double inc = (double)v.w->rate / kMixRate * v.tune * powf(2.f, (v.key - v.orig + t.bend.v / 127.f * t.bend_range) / 12.f);
        double l = (v.w->loop_end - v.w->loop_start) / inc;
        if (len && fabs(l - len) > 0.5) return 5.0 * kMixRate;    // unrelated loops: no common period, take 5 s
        len = l;
    }
    if (!len) return 0;
    double best = 0, err = 1;                         // whole periods, 1-3 s, closest to a whole sample count
    for (double n = ceil(kMixRate / len); n * len < 3.0 * kMixRate + len; n++) {
        double e = fabs(n * len - round(n * len));
        if (e < err - 1e-6) { err = e; best = round(n * len); }
    }
    return best;
}

Reverb::Reverb(float seconds, float coloration, float damping, float level) : color_(coloration), damp_(damping), level_(level) {
    static const int kComb[] = {1789, 1999, 2333}, kPass[2][3] = {{433, 149, 47}, {433, 149, 73}};
    for (int i = 0; i < 3; i++) feed_[i] = powf(10.f, -3.f * kComb[i] / (kMixRate * seconds));
    for (int s = 0; s < 2; s++) {
        side_[s].wait.size(kDelay);
        for (int i = 0; i < 3; i++) { side_[s].comb[i].size(kComb[i]); side_[s].pass[i].size(kPass[s][i]); }
    }
}

void Reverb::run(const s32* in, s32* out) {
    bool any = false;
    for (int i = 0; i < kMixFrame * 2 && !any; i++) any = in[i] != 0;
    quiet_ = any ? 0 : quiet_ + 1;
    if (quiet_ > 4 * kMixRate / kMixFrame) return;    // faded away long ago
    for (int s = 0; s < 2; s++) {
        Side& d = side_[s];
        float low = d.low;
        for (int i = s; i < kMixFrame * 2; i += 2) {
            float x = d.wait.buf[d.wait.at];
            d.wait.buf[d.wait.at] = (float)in[i];
            if (++d.wait.at == d.wait.buf.size()) d.wait.at = 0;
            float y = 0;
            for (int k = 0; k < 3; k++) {
                Line& l = d.comb[k];
                const float o = l.buf[l.at];
                y += o;
                l.buf[l.at] = x + feed_[k] * o;
                if (++l.at == l.buf.size()) l.at = 0;
            }
            for (Line& l : d.pass) {
                const float o = l.buf[l.at], z = y + color_ * o;
                l.buf[l.at] = z;
                if (++l.at == l.buf.size()) l.at = 0;
                y = o - color_ * z;
            }
            low = (1 - damp_) * y + damp_ * low;
            out[i] += (s32)(low * level_);
        }
        d.low = std::fabs(low) < 1e-6f ? 0 : low;
    }
}

}  // namespace mnw
