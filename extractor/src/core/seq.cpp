// RSEQ: disassembler (JSON) and software synthesiser (WAV). Both share one decoder,
// so what is documented in the JSON is what gets played.
#include <cmath>

#include "audio.h"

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

enum Src : u8 { IMM, RANDOM, VAR };
struct Cmd {
    int op = 0;                                       // < 0x80: note number
    const char* name = "note";
    int n = 0;                                        // argument count
    s32 a[2] = {0, 0};
    Src last = IMM;                                   // how the last argument is obtained
    s16 lo = 0, hi = 0;
    bool cond = false;                                // only runs if the last comparison held
    int time = 0;                                     // 0xA3..0xA5: value is reached gradually
    s16 t0 = 0, t1 = 0;
    u32 next = 0;
};

Cmd decode(View d, u32 p) {
    Cmd c;
    Src src = IMM;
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

// ---- synthesiser -------------------------------------------------------------------
const int kRate = 32000;                              // the console's native mix rate
const int kFrame = 96;                                // 3 ms, the sound driver's update period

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

struct Env {
    enum { ATTACK, HOLD, DECAY, SUSTAIN, RELEASE } st = ATTACK;
    float v = -904.f, ka = 0, kd = 0, ks = 0, kr = 0;
    int hold = 0;
    void ms(int n) {
        while (n--) switch (st) {
            case ATTACK: v *= ka; if (v > -1 / 32.f) { v = 0; st = HOLD; } break;
            case HOLD: if (hold-- <= 0) st = DECAY; break;
            case DECAY: v -= kd; if (v <= ks) { v = ks; st = SUSTAIN; } break;
            case SUSTAIN: break;
            case RELEASE: v -= kr; break;
        }
    }
};

struct Voice {
    const Wave* w = nullptr;
    int track = 0, key = 60, prio = 64;
    float orig = 60, tune = 1, gain = 1, pan = 0;
    int length = 0;                                   // ticks left; < 0 = until released
    bool ignore_off = false, dead = false;
    Env env;
    double pos = 0;
    float sweep = 0; int sweep_len = 0, sweep_t = 0;  // semitones, ms
    float lfo_t = 0;
    float gl = -1, gr = -1;                           // smoothed output gains
};

struct Move { float v = 0, to = 0; int t = 0;         // a value that can glide over ticks
    void set(float x, int ticks) { to = x; t = ticks; if (ticks <= 0) { v = x; t = 0; } }
    void tick() { if (t > 0) { v += (to - v) / t; t--; } } };

struct Track {
    bool on = false;
    u32 pc = 0;
    int wait = 0, prog = 0;
    std::vector<u32> calls;
    std::vector<std::pair<u32, int>> loops;
    bool cond = true, note_wait = true, tie = false, porta = false, mute = false, damper = false, wait_note_end = false;
    Move vol, expr, pan, bend;
    int bend_range = 2, transpose = 0, vel_range = 127, porta_key = 60, porta_time = 0, init_pan = 0, prio = 64;
    int mod_depth = 0, mod_speed = 16, mod_type = 0, mod_range = 1, mod_delay = 0;
    int a = -1, d = -1, s = -1, r = -1, hold = -1;
    float sweep = 0;
    s16 var[16];
    u32 steps = 0;
    Track() { vol.set(127, 0); expr.set(127, 0); for (s16& x : var) x = -1; }
};

struct Player {
    View d;
    const Bank& bank;
    Track tr[16];
    std::vector<Voice> voices;
    s16 vars[32];
    Move main;
    int tempo = 120, timebase = 48;
    u32 rng = 0x12345678;
    u32 now = 0, notes = 0, missing = 0;              // current sample position
    int loop_track = -1;
    u32 loop_target = 0;
    std::vector<u32> loop_at;
    u32 loop_notes = 0;                               // notes heard up to the latest loop jump

    Player(View v, const Bank& b) : d(v), bank(b) { main.set(127, 0); for (s16& x : vars) x = -1; }

    s16& var(Track& t, int i) { static s16 dummy; return i < 32 ? vars[i] : i < 48 ? t.var[i - 32] : (dummy = -1); }
    int random(int lo, int hi) {
        rng = rng * 1664525u + 1013904223u;
        return lo + (int)((u64)(rng >> 16) * (u32)(hi - lo + 1) >> 16);
    }

    void release(Voice& v) { if (!v.ignore_off && v.env.st != Env::RELEASE) v.env.st = Env::RELEASE; }

    void note(int ti, int key, int vel, int len) {
        Track& t = tr[ti];
        key = key + t.transpose;
        key = key < 0 ? 0 : key > 127 ? 127 : key;
        vel = vel * t.vel_range / 127;
        notes++;
        Voice* v = nullptr;
        if (t.tie) for (Voice& x : voices) if (x.track == ti && !x.dead && x.env.st != Env::RELEASE) v = &x;
        bool fresh = !v;
        if (fresh) {
            const Region* r = bank.find(t.prog, key, vel);
            const Wave* w = r && r->wave >= 0 && (size_t)r->wave < bank.waves.size() ? bank.waves[r->wave].get() : nullptr;
            if (!w || !w->frames()) { missing++; return; }
            if (voices.size() >= 64) voices.erase(voices.begin());
            voices.push_back(Voice());
            v = &voices.back();
            v->w = w; v->track = ti; v->orig = r->key; v->tune = r->tune;
            v->gain = r->volume / 127.f; v->pan = (r->pan - 64) / 63.f; v->ignore_off = r->note_off == 1;
            v->env.ka = attack_coef(t.a >= 0 ? t.a : r->attack);
            v->env.kd = fall_rate(t.d >= 0 ? t.d : r->decay);
            v->env.ks = square_db(t.s >= 0 ? t.s : r->sustain);
            v->env.kr = fall_rate(t.r >= 0 ? t.r : r->release);
            int h = t.hold >= 0 ? t.hold : r->hold;
            v->env.hold = (h + 1) * (h + 1) / 4;
            v->gain *= (vel / 127.f) * (vel / 127.f);
        }
        v->key = key;
        v->length = t.tie ? -1 : len > 0 ? len : -1;
        v->sweep = t.sweep + (t.porta ? (float)(t.porta_key - key) : 0);
        v->sweep_t = 0;
        float ms_tick = 60000.f / (tempo * timebase);
        v->sweep_len = t.porta_time == 0 ? (int)(len * ms_tick) : (int)(t.porta_time * t.porta_time * fabsf(v->sweep) * 5 / 4);
        t.porta_key = key;
    }

    void step(int ti) {                               // run one track for one tick
        Track& t = tr[ti];
        if (!t.on) return;
        t.vol.tick(); t.expr.tick(); t.pan.tick(); t.bend.tick();
        if (t.wait_note_end) {
            for (Voice& v : voices) if (v.track == ti && !v.dead) return;
            t.wait_note_end = false;
        }
        if (t.wait > 0 && --t.wait > 0) return;
        for (int guard = 0; t.on && t.wait == 0 && !t.wait_note_end; guard++) {
            if (guard > 20000) { t.on = false; return; }   // runaway loop without a wait
            Cmd c = decode(d, t.pc);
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
                case 0x88: if (x > 0 && x < 16 && !tr[x].on) { tr[x] = Track(); tr[x].on = true; tr[x].pc = c.a[1]; tr[x].prio = t.prio; } break;
                case 0x89:
                    if ((u32)x <= at && !c.cond && t.calls.empty()) {    // backwards jump: the music loops here
                        if (loop_track < 0) { loop_track = ti; loop_target = x; }
                        if (loop_track == ti && loop_target == (u32)x) { loop_at.push_back(now); loop_notes = notes; }
                    }
                    t.pc = x;
                    break;
                case 0x8A: if (t.calls.size() < 16) { t.calls.push_back(t.pc); t.pc = x; } break;
                case 0xFD: if (!t.calls.empty()) { t.pc = t.calls.back(); t.calls.pop_back(); } break;
                case 0xD4: t.loops.push_back({t.pc, x}); break;
                case 0xFC:
                    if (!t.loops.empty()) {
                        auto& l = t.loops.back();
                        if (l.second == 0) {
                            if (loop_track < 0) { loop_track = ti; loop_target = l.first; }
                            if (loop_track == ti && loop_target == l.first) { loop_at.push_back(now); loop_notes = notes; }
                            t.pc = l.first;
                        } else if (--l.second > 0) t.pc = l.first;
                        else t.loops.pop_back();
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
                case 0xC6: t.prio = x; break;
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

    void tick() {
        for (Voice& v : voices) if (v.length > 0 && --v.length == 0) { if (tr[v.track].damper) v.length = 1; else release(v); }
        main.tick();
        for (int i = 0; i < 16; i++) step(i);
    }

    void mix(float* buf, float gain) {                // one 3 ms frame
        for (Voice& v : voices) {
            Track& t = tr[v.track];
            v.env.ms(3);
            if (v.env.v <= -904.f) { v.dead = true; continue; }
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
            float pan = v.pan + (t.pan.v + t.init_pan) / 63.f + (t.mod_type == 2 ? lfo : 0);
            pan = pan < -1 ? -1 : pan > 1 ? 1 : pan;
            float tv = t.vol.v / 127.f * (t.expr.v / 127.f) * (main.v / 127.f);
            float g = gain * v.gain * tv * tv * powf(10.f, db / 200.f);
            float gl = g * sqrtf((1 - pan) * .5f), gr = g * sqrtf((1 + pan) * .5f);
            if (v.gl < 0) { v.gl = gl; v.gr = gr; }
            float dl = (gl - v.gl) / kFrame, dr = (gr - v.gr) / kFrame;
            double inc = (double)v.w->rate / kRate * v.tune * powf(2.f, semi / 12.f);
            const std::vector<s16>& L = v.w->ch[0];
            const std::vector<s16>& R = v.w->ch.size() > 1 ? v.w->ch[1] : L;
            bool loop = v.w->loop;
            u32 end = loop ? v.w->loop_end : (u32)L.size(), ls = v.w->loop_start;
            for (int i = 0; i < kFrame; i++) {
                u32 p = (u32)v.pos;
                if (p >= end) {
                    if (!loop) { v.dead = true; break; }
                    v.pos = ls + fmod(v.pos - end, (double)(end - ls));
                    p = (u32)v.pos;
                }
                u32 q = p + 1 < end ? p + 1 : loop ? ls : p;
                float f = (float)(v.pos - p);
                buf[i * 2] += (L[p] + (L[q] - L[p]) * f) * v.gl;
                buf[i * 2 + 1] += (R[p] + (R[q] - R[p]) * f) * v.gr;
                v.gl += dl; v.gr += dr;
                v.pos += inc;
            }
        }
        size_t k = 0;
        for (size_t i = 0; i < voices.size(); i++) if (!voices[i].dead) { if (k != i) voices[k] = voices[i]; k++; }
        voices.resize(k);
    }
    // "Hold until told otherwise" cues (e.g. dragging a channel): every track is waiting for
    // a note without an end, and all that sounds is looping samples at a constant level.
    // Returns the shortest seamless loop in output samples, or 0.
    double held_loop() const {
        for (int i = 0; i < 16; i++) {
            if (!tr[i].on) continue;
            if (!tr[i].wait_note_end || tr[i].mod_depth) return 0;
        }
        double len = 0;
        for (const Voice& v : voices) {
            if (!v.w->loop || v.length >= 0 || v.env.st != Env::SUSTAIN || v.sweep_t < v.sweep_len) return 0;
            const Track& t = tr[v.track];
            double inc = (double)v.w->rate / kRate * v.tune * powf(2.f, (v.key - v.orig + t.bend.v / 127.f * t.bend_range) / 12.f);
            double l = (v.w->loop_end - v.w->loop_start) / inc;
            if (len && fabs(l - len) > 0.5) return 5.0 * kRate;    // unrelated loops: no common period, take 5 s
            len = l;
        }
        if (!len) return 0;
        double best = 0, err = 1;                     // whole periods, 1-3 s, closest to a whole sample count
        for (double n = ceil(kRate / len); n * len < 3.0 * kRate + len; n++) {
            double e = fabs(n * len - round(n * len));
            if (e < err - 1e-6) { err = e; best = round(n * len); }
        }
        return best;
    }
    bool active() const { for (const Track& t : tr) if (t.on) return true; return false; }
};

}  // namespace

const Region* Bank::find(u32 p, int key, int vel) const {
    if (p >= prog.size()) return nullptr;
    for (const Zone& z : prog[p]) if (key >= z.key_lo && key <= z.key_hi && vel >= z.vel_lo && vel <= z.vel_hi) return &z.r;
    return nullptr;
}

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
                Cmd c = decode(d, p);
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
    const u32 kMax = 8 * 60 * kRate;                  // no menu cue is remotely this long
    Player p(d, bank);
    p.tr[0].on = true;
    p.tr[0].pc = start;
    WavStream wav(out, path, kRate);
    double acc = 1;                                   // the first tick happens immediately
    RenderInfo r;
    u32 tail = 0, held_from = 0, held_to = 0;
    float buf[kFrame * 2];
    s16 pcm[kFrame * 2];
    while (true) {
        for (; acc >= 1 && p.loop_at.size() < 2; acc -= 1) p.tick();
        // Intro + two passes: the second pass carries the ringing tail of the first,
        // so looping between its two ends is seamless.
        if (p.loop_at.size() >= 2) break;
        if (!r.held && p.active()) if (double l = p.held_loop()) { r.held = true; held_from = wav.frames; held_to = held_from + (u32)l; }
        if (!p.active() && (p.voices.empty() || (tail += kFrame) > 10u * kRate)) break;
        if (wav.frames >= kMax) { r.truncated = true; break; }
        std::memset(buf, 0, sizeof buf);
        p.mix(buf, gain);
        for (int i = 0; i < kFrame * 2; i++) {
            float x = buf[i];
            if (fabsf(x) > peak) peak = fabsf(x);
            pcm[i] = (s16)(x > 32767 ? 32767 : x < -32768 ? -32768 : lrintf(x));
        }
        if (r.held && wav.frames + kFrame >= held_to) { wav.put(pcm, held_to - wav.frames); break; }
        wav.put(pcm, kFrame);
        p.now = wav.frames;
        acc += (double)p.tempo * p.timebase / 60.0 * kFrame / kRate;
    }
    r.loop = p.loop_at.size() >= 2 && p.loop_at[1] > p.loop_at[0];
    if (r.loop) { r.loop_start = (double)p.loop_at[0] / kRate; r.loop_end = (double)p.loop_at[1] / kRate; }
    u32 ls = r.loop ? p.loop_at[0] : 0, le = r.loop ? p.loop_at[1] : 0;
    if (r.held) { r.loop = true; ls = held_from; le = held_to; r.loop_start = (double)ls / kRate; r.loop_end = (double)le / kRate; }
    r.seconds = (double)wav.frames / kRate;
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
