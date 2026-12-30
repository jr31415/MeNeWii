// Plays the console's sequenced sounds in software, the way its own sound library does.
// The extractor renders with it to files; the menu plays with it live.
#pragma once
#include "audio.h"
namespace mnw {

constexpr int kMixRate = 32000;                       // the console's native mix rate
constexpr int kMixFrame = 96;                         // samples in 3 ms, the sound library's update period
constexpr int kMixShift = 4;                          // extra low bits in a mix buffer

enum CmdSrc : u8 { IMM, RANDOM, VAR };
struct Cmd {
    int op = 0;                                       // < 0x80: note number
    const char* name = "note";
    int n = 0;                                        // argument count
    s32 a[2] = {0, 0};
    CmdSrc last = IMM;                                // how the last argument is obtained
    s16 lo = 0, hi = 0;
    bool cond = false;                                // only runs if the last comparison held
    int time = 0;                                     // 0xA3..0xA5: value is reached gradually
    s16 t0 = 0, t1 = 0;
    u32 next = 0;
};
Cmd decode_cmd(View d, u32 at);

struct Envelope {
    enum { ATTACK, HOLD, DECAY, SUSTAIN, RELEASE } st = ATTACK;
    float v = -904.f, ka = 0, kd = 0, ks = 0, kr = 0; // 0.1 dB
    int hold = 0;
    void set(int attack, int hold, int decay, int sustain, int release);
    void ms(int n);
    bool silent() const { return v <= -904.f; }
};

// What sounds are added to: stereo, kMixFrame samples per side. The console adds effects to what
// is sent to its effect buses; a and b may be missing.
struct MixBus { s32* main; s32* a = nullptr; s32* b = nullptr; bool mono = false; };

// Reads one sample at any pitch and adds it to a mix.
struct WaveReader {
    const Wave* w = nullptr;
    s32 pos = -4;                                     // the oldest of the four samples that are being looked at
    u32 frac = 0;                                     // 1/65536 samples beyond that
    float gain[2][2] = {{-1, 0}, {-1, 0}};           // [channel][left, right] reached so far; < 0: none yet
    float send_a = 0, send_b = 0;                     // share that goes to the effects as well, 0..1
    // The next 3 ms at `rate` samples per output sample. Both channels of a stereo sample keep
    // their full level at pan 0 (-1..1); a mono sample is shared between the two sides.
    // Returns false once a sample without a loop has ended.
    bool mix(const MixBus& bus, double rate, float level, float pan);
};

struct Voice : WaveReader {
    int track = 0, key = 60;
    float orig = 60, tune = 1, level = 1, pan = 0;
    int length = 0;                                   // ticks left; < 0 = until released
    bool ignore_off = false, dead = false;
    int ended = 0;                                    // updates since the sample ran out
    Envelope env;
    float sweep = 0; int sweep_len = 0, sweep_t = 0;  // semitones, ms
    float lfo_t = 0;
};

struct Glide { float v = 0, to = 0; int t = 0;        // a value that can glide over ticks
    void set(float x, int ticks) { to = x; t = ticks; if (ticks <= 0) { v = x; t = 0; } }
    void tick() { if (t > 0) { v += (to - v) / t; t--; } } };

struct Track {
    bool on = false;
    u32 pc = 0;
    int wait = 0, prog = 0;
    u32 calls[8]; int depth = 0;
    struct { u32 at; int left; } loops[8]; int nested = 0;
    bool cond = true, note_wait = true, tie = false, porta = false, mute = false, damper = false, wait_note_end = false;
    Glide vol, expr, pan, bend;
    int bend_range = 2, transpose = 0, vel_range = 127, porta_key = 60, porta_time = 0, init_pan = 0;
    int mod_depth = 0, mod_speed = 16, mod_type = 0, mod_range = 1, mod_delay = 0;
    int a = -1, d = -1, s = -1, r = -1, hold = -1;
    float sweep = 0, send_a = 0, send_b = 0;
    s16 var[16];
    Track() { vol.set(127, 0); expr.set(127, 0); for (s16& x : var) x = -1; }
};

struct Sequence {
    View d;
    const Bank& bank;
    Track tr[16];
    std::vector<Voice> voices;
    s16 vars[32];
    Glide main;
    int tempo = 120, timebase = 48;
    u32 rng = 0x12345678;
    u32 now = 0, notes = 0, missing = 0;              // now: samples played
    int loop_track = -1;
    u32 loop_target = 0;
    std::vector<u32> loop_at;                         // when the music jumped back; at most two entries
    u32 loop_notes = 0;                               // notes heard up to the latest of these

    Sequence(View commands, u32 start, const Bank& b);
    void ticks();                                     // everything that happens before the next 3 ms; call once before each mix()
    // Adds the next 3 ms. pan and pitch move the whole cue: -1 left to 1 right, and a factor on how fast it plays.
    void mix(const MixBus& bus, float level, float pan = 0, float pitch = 1);
    bool active() const { for (const Track& t : tr) if (t.on) return true; return false; }
    bool done() const { return !active() && voices.empty(); }
    // "Hold until told otherwise" cues (e.g. dragging a channel): every track is waiting for
    // a note without an end, and all that sounds is looping samples at a constant level.
    // Returns the shortest seamless loop in output samples, or 0.
    double held_loop() const;
private:
    double acc_ = 1;                                  // the first tick happens immediately
    s16& var(Track& t, int i);
    int random(int lo, int hi);
    void release(Voice& v) { if (!v.ignore_off && v.env.st != Envelope::RELEASE) v.env.st = Envelope::RELEASE; }
    void note(int track, int key, int vel, int len);
    void step(int track);
    void looped(int track, u32 target);
    void tick();
};

// The reverb of the console's sound library: three combs side by side, then three all-passes and a
// low-pass, per side. The defaults are the Wii Menu's, measured from recordings of it.
class Reverb {
public:
    explicit Reverb(float seconds = 2.5f, float coloration = 0.5f, float damping = 0.95f, float level = 0.6f);
    void run(const s32* in, s32* out);                // 3 ms: adds the echo of `in` to `out`; both stereo
private:
    static constexpr int kDelay = 2 * kMixFrame;      // the way to the effect and back takes two updates
    struct Line { std::vector<float> buf; size_t at = 0; void size(int n) { buf.assign(n, 0); at = 0; } };
    struct Side { Line wait, comb[3], pass[3]; float low = 0; } side_[2];
    float feed_[3], color_, damp_, level_;
    int quiet_ = 1 << 30;                             // updates since anything went in
};

}  // namespace mnw
