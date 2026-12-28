#include "audio.h"

namespace mnw {
namespace {

u32 nibble_to_sample(u32 a) { u32 r = a % 16; return a / 16 * 14 + (r > 2 ? r - 2 : 0); }

struct Dsp {                                          // GameCube/Wii DSP-ADPCM channel state
    s16 coef[16];
    s32 h1 = 0, h2 = 0;
    Dsp(View d, size_t o) { for (int i = 0; i < 16; i++) coef[i] = d.rs16(o + i * 2); }
    void frame(const u8* s, int n, std::vector<s16>& out) {
        int scale = 1 << (s[0] & 15), c1 = coef[(s[0] >> 4 & 7) * 2], c2 = coef[(s[0] >> 4 & 7) * 2 + 1];
        for (int i = 0; i < n; i++) {
            int nib = i & 1 ? s[1 + i / 2] & 15 : s[1 + i / 2] >> 4;
            if (nib > 7) nib -= 16;
            s32 v = (s32)(((s64_t)nib * scale * 2048 + 1024 + (s64_t)c1 * h1 + (s64_t)c2 * h2) >> 11);
            v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
            out.push_back((s16)v);
            h2 = h1; h1 = v;
        }
    }
    using s64_t = long long;
};

void decode_adpcm(View s, u32 samples, Dsp& st, std::vector<s16>& out) {
    for (size_t p = 0; samples; p += 8) {
        int n = samples < 14 ? (int)samples : 14;
        s.need(p, 1 + (n + 1) / 2);
        st.frame(s.p + p, n, out);
        samples -= n;
    }
}

void le(Bytes& b, u32 v, int n) { while (n--) { b.push_back((u8)v); v >>= 8; } }
void tag(Bytes& b, const char* t) { b.insert(b.end(), t, t + 4); }

Bytes wav_header(int chans, int rate, u32 frames, bool loop, u32 ls, u32 lend) {
    u32 data = frames * chans * 2, smpl = loop ? 68 : 0;
    Bytes b;
    tag(b, "RIFF"); le(b, 36 + smpl + data, 4); tag(b, "WAVE");
    tag(b, "fmt "); le(b, 16, 4); le(b, 1, 2); le(b, chans, 2); le(b, rate, 4); le(b, rate * chans * 2, 4); le(b, chans * 2, 2); le(b, 16, 2);
    if (loop) {                                       // standard sampler chunk with one forward loop
        tag(b, "smpl"); le(b, 60, 4); le(b, 0, 4); le(b, 0, 4); le(b, rate ? 1000000000u / rate : 0, 4); le(b, 60, 4);
        le(b, 0, 4); le(b, 0, 4); le(b, 0, 4); le(b, 1, 4); le(b, 0, 4);
        le(b, 0, 4); le(b, 0, 4); le(b, ls, 4); le(b, lend ? lend - 1 : 0, 4); le(b, 0, 4); le(b, 0, 4);
    }
    tag(b, "data"); le(b, data, 4);
    return b;
}

}  // namespace

Wave parse_wave_info(View d, size_t o, size_t base, View data) {
    Wave w;
    u32 format = d.r8(o), chans = d.r8(o + 2);
    w.loop = d.r8(o + 1) != 0;
    w.rate = (int)d.r24(o + 3);
    if (format > 2 || !chans || chans > 8 || !w.rate) throw Error("implausible wave header");
    u32 ls = d.r32(o + 8), le_ = d.r32(o + 12), table = d.r32(o + 16), dataoff = d.r32(o + 20);
    // ADPCM positions are DSP nibble addresses; PCM positions are plain samples.
    w.loop_start = format == 2 ? nibble_to_sample(ls) : ls;
    w.loop_end = format == 2 ? nibble_to_sample(le_) : le_;
    for (u32 c = 0; c < chans; c++) {
        size_t ci = base + d.r32(base + table + c * 4);
        View s = data.from((size_t)dataoff + d.r32(ci));
        std::vector<s16> pcm;
        u32 n = w.loop_end;
        if (format == 2) {
            u32 have = (u32)(s.n / 8 * 14 + (s.n % 8 > 1 ? (s.n % 8 - 1) * 2 : 0));
            if (n > have + 14) throw Error("wave data is truncated");
            if (n > have) n = have;
            pcm.reserve(n);
            Dsp st(d, base + d.r32(ci + 4));
            decode_adpcm(s, n, st, pcm);
        } else {
            s.need(0, (size_t)n * (format + 1));
            pcm.reserve(n);
            for (u32 i = 0; i < n; i++) pcm.push_back(format ? s.rs16(i * 2) : (s16)(s.rs8(i) << 8));
        }
        w.ch.push_back(std::move(pcm));
    }
    if (w.loop_end > w.frames()) w.loop_end = (u32)w.frames();
    if (w.loop_start >= w.loop_end) w.loop = false;
    return w;
}

Wave parse_rwav(View d) {
    size_t info = d.r32(16) + 8, data = d.r32(24) + 8;
    return parse_wave_info(d, info, info, d.from(data));
}

Wave parse_bns(View d) {
    size_t i = d.r32(16) + 8, data = d.r32(24) + 8;
    Wave w;
    u32 format = d.r8(i), chans = d.r8(i + 2);
    if (format != 0 || !chans || chans > 2) throw Error(fmt("unsupported BNS codec %u", (unsigned)format));
    w.loop = d.r8(i + 1) != 0;
    w.rate = d.r16(i + 4);
    w.loop_start = d.r32(i + 8);
    w.loop_end = d.r32(i + 12);
    size_t table = i + d.r32(i + 16);
    for (u32 c = 0; c < chans; c++) {
        size_t ci = i + d.r32(table + c * 4);
        View s = d.from(data + d.r32(ci));
        Dsp st(d, i + d.r32(ci + 4));
        std::vector<s16> pcm;
        decode_adpcm(s, w.loop_end, st, pcm);
        w.ch.push_back(std::move(pcm));
    }
    if (w.loop_start >= w.loop_end) w.loop = false;
    return w;
}

namespace {
// Samples as stored, 8 or 16 bits, one channel after the other in each frame.
void pcm_channels(Wave& w, View s, u32 chans, u32 bits, bool big, size_t frames, bool unsigned8) {
    w.ch.assign(chans, std::vector<s16>(frames));
    for (size_t i = 0, o = 0; i < frames; i++)
        for (u32 c = 0; c < chans; c++, o += bits / 8)
            w.ch[c][i] = bits == 8 ? (s16)((u16)(u8)(s.r8(o) ^ (unsigned8 ? 0x80 : 0)) << 8) : (s16)(big ? s.r16(o) : (u16)(s.r8(o) | s.r8(o + 1) << 8));
}
}  // namespace

Wave parse_wav(View d) {
    auto le16 = [&](size_t o) { return (u32)(d.r8(o) | d.r8(o + 1) << 8); };
    auto le32 = [&](size_t o) { return le16(o) | le16(o + 2) << 16; };
    if (!d.tag(0, "RIFF") || !d.tag(8, "WAVE")) throw Error("not a WAV file");
    Wave w;
    u32 format = 0, chans = 0, bits = 0;
    size_t data = 0, len = 0;
    for (size_t o = 12; o + 8 <= d.n;) {
        const size_t n = le32(o + 4), at = o + 8;
        if (d.tag(o, "fmt ")) { format = le16(at); chans = le16(at + 2); w.rate = (int)le32(at + 4); bits = le16(at + 14); }
        else if (d.tag(o, "data")) { data = at; len = std::min(n, d.n - at); }
        else if (d.tag(o, "smpl") && n >= 60 && le32(at + 28)) { w.loop = true; w.loop_start = le32(at + 44); w.loop_end = le32(at + 48) + 1; }
        o = at + n + (n & 1);
    }
    if (format != 1 || !chans || chans > 2 || (bits != 8 && bits != 16) || !data || w.rate <= 0) throw Error("unsupported WAV");
    pcm_channels(w, d.sub(data, len), chans, bits, false, len / (chans * bits / 8), true);
    if (!w.loop || w.loop_end > w.frames()) w.loop_end = (u32)w.frames();
    if (w.loop_start >= w.loop_end) w.loop = false;
    return w;
}

Wave parse_aiff(View d) {
    if (!d.tag(0, "FORM") || !d.tag(8, "AIFF")) throw Error("not an AIFF file");
    Wave w;
    u32 chans = 0, bits = 0, frames = 0;
    size_t data = 0, len = 0, inst = 0;
    std::map<int, u32> marks;
    for (size_t o = 12; o + 8 <= d.n;) {
        const size_t n = d.r32(o + 4), at = o + 8;
        if (d.tag(o, "COMM")) {
            chans = d.r16(at); frames = d.r32(at + 2); bits = d.r16(at + 6);
            const int e = (d.r16(at + 8) & 0x7FFF) - 16383;                          // the rate is an 80-bit number
            w.rate = e >= 0 && e < 31 ? (int)(d.r32(at + 10) >> (31 - e)) : 0;
        } else if (d.tag(o, "SSND") && n >= 8) { const size_t skip = d.r32(at); data = at + 8 + skip; len = n - 8 > skip ? n - 8 - skip : 0; }
        else if (d.tag(o, "MARK")) for (size_t i = 0, p = at + 2, count = d.r16(at); i < count; i++) { marks[d.rs16(p)] = d.r32(p + 2); p += 6 + ((d.r8(p + 6) + 2) & ~1u); }
        else if (d.tag(o, "INST") && n >= 20) inst = at;
        o = at + n + (n & 1);
    }
    if (!chans || chans > 2 || (bits != 8 && bits != 16) || !data || w.rate <= 0 || data > d.n) throw Error("unsupported AIFF");
    const size_t each = chans * bits / 8;
    pcm_channels(w, d.sub(data, std::min(len, d.n - data)), chans, bits, true, std::min<size_t>(frames, std::min(len, d.n - data) / each), false);
    w.loop_end = (u32)w.frames();
    if (inst && d.r16(inst + 8) && marks.count(d.rs16(inst + 10)) && marks.count(d.rs16(inst + 12))) {
        w.loop = true;
        w.loop_start = marks[d.rs16(inst + 10)];
        w.loop_end = std::min(marks[d.rs16(inst + 12)], w.loop_end);
        if (w.loop_start >= w.loop_end) w.loop = false;
    }
    return w;
}

Wave parse_rstm(View d) {
    size_t head = d.r32(16) + 8;
    size_t si = head + d.r32(head + 4), ct = head + d.r32(head + 20);
    Wave w;
    u32 format = d.r8(si), chans = d.r8(si + 2);
    w.loop = d.r8(si + 1) != 0;
    w.rate = (int)d.r24(si + 3);
    w.loop_start = d.r32(si + 8);
    w.loop_end = d.r32(si + 12);
    size_t data = d.r32(si + 16);
    u32 blocks = d.r32(si + 20), bsize = d.r32(si + 24), bsamp = d.r32(si + 28), lsamp = d.r32(si + 36), lpad = d.r32(si + 40);
    if (format > 2 || !chans || chans > 8) throw Error("implausible stream header");
    for (u32 c = 0; c < chans; c++) {
        std::vector<s16> pcm;
        pcm.reserve(w.loop_end);
        size_t ci = head + d.r32(ct + 4 + c * 8 + 4);
        std::unique_ptr<Dsp> st;
        if (format == 2) st.reset(new Dsp(d, head + d.r32(ci + 4)));
        for (u32 b = 0; b < blocks; b++) {
            bool last = b + 1 == blocks;
            size_t off = data + (size_t)b * bsize * chans + (size_t)c * (last ? lpad : bsize);
            u32 n = last ? lsamp : bsamp;
            View s = d.from(off);
            if (format == 2) decode_adpcm(s, n, *st, pcm);
            else for (u32 k = 0; k < n; k++) pcm.push_back(format ? s.rs16(k * 2) : (s16)(s.rs8(k) << 8));
        }
        w.ch.push_back(std::move(pcm));
    }
    if (w.loop_end > w.frames()) w.loop_end = (u32)w.frames();
    return w;
}

void write_wav(Sink& out, const std::string& path, const Wave& w) {
    size_t n = w.frames(), c = w.ch.size();
    Bytes b = wav_header((int)c, w.rate, (u32)n, w.loop, w.loop_start, w.loop_end);
    b.reserve(b.size() + n * c * 2);
    for (size_t i = 0; i < n; i++) for (size_t k = 0; k < c; k++) le(b, (u16)w.ch[k][i], 2);
    out.write(path, b);
}

void wave_json(Json& j, const Wave& w) {
    j.kv("sample_rate", w.rate).kv("channels", (int)w.ch.size()).kv("samples", (u32)w.frames()).kv("loop", w.loop);
    if (w.loop) j.kv("loop_start", w.loop_start).kv("loop_end", w.loop_end);
}

WavStream::WavStream(Sink& out, const std::string& path, int rate) : f_(out.open(path)), rate_(rate), out_(out) {
    Bytes h = wav_header(2, rate, 0, true, 0, 0);     // placeholder, rewritten by finish()
    std::fwrite(h.data(), 1, h.size(), f_);
}
WavStream::~WavStream() { if (f_) std::fclose(f_); }
void WavStream::put(const s16* lr, size_t n) {
    Bytes b;
    b.reserve(n * 4);
    for (size_t i = 0; i < n * 2; i++) le(b, (u16)lr[i], 2);
    if (std::fwrite(b.data(), 1, b.size(), f_) != b.size()) throw Error("write failed (card full?)");
    frames += (u32)n;
    out_.bytes += b.size();
}
void WavStream::finish(bool loop, u32 s, u32 e) {
    Bytes h = wav_header(2, rate_, frames, true, s, e);
    if (!loop) {                                      // keep the size: turn "smpl" into an ignored chunk
        std::memcpy(&h[36], "junk", 4);
        std::memset(&h[44], 0, 60);
    }
    std::fseek(f_, 0, SEEK_SET);
    std::fwrite(h.data(), 1, h.size(), f_);
    int rc = std::fclose(f_);
    f_ = nullptr;
    if (rc) throw Error("write failed (card full?)");
}

}  // namespace mnw
