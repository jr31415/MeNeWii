#pragma once
#include <memory>
#include "json.h"
namespace mnw {

struct Wave {
    int rate = 0;
    bool loop = false;
    u32 loop_start = 0, loop_end = 0;                 // samples; loop_end is exclusive
    std::vector<std::vector<s16>> ch;
    size_t frames() const { return ch.empty() ? 0 : ch[0].size(); }
};

// Parses the WaveInfo structure shared by RWAV, BNS and the WAVE block of RWSD/RBNK.
// `base` is what the offsets inside the info are relative to; samples live in `data`.
Wave parse_wave_info(View d, size_t info, size_t base, View data);
Wave parse_rwav(View d);
Wave parse_bns(View d);
Wave parse_rstm(View d);
Wave parse_wav(View d);                               // plain PCM, as the sound of a channel may be
Wave parse_aiff(View d);

void write_wav(Sink& out, const std::string& path, const Wave& w);
void wave_json(Json& j, const Wave& w);

// Incremental stereo 16-bit WAV writer (long music never has to fit in memory).
class WavStream {
public:
    WavStream(Sink& out, const std::string& path, int rate);
    ~WavStream();
    void put(const s16* lr, size_t frames);
    void finish(bool loop, u32 start, u32 end);
    u32 frames = 0;
private:
    FILE* f_;
    int rate_;
    Sink& out_;
};

void convert_brsar(View d, Sink& out, const std::string& path, std::vector<std::string>& warnings);

// --- sequences -----------------------------------------------------------------------
struct Region {                                       // one key/velocity zone of an instrument
    int wave = -1;
    u8 attack = 127, decay = 127, sustain = 127, release = 127, hold = 0;
    u8 note_off = 0, alt = 0, key = 60, volume = 127, pan = 64, surround = 0;
    float tune = 1;
};
struct Zone { int key_lo, key_hi, vel_lo, vel_hi; Region r; };
struct Bank {
    std::vector<std::vector<Zone>> prog;
    std::vector<std::shared_ptr<Wave>> waves;
    const Region* find(u32 program, int key, int vel) const;
};
std::string rseq_json(View data, const std::map<u32, std::string>& labels, const std::vector<u32>& entries);
struct RenderInfo { double seconds = 0; bool loop = false; double loop_start = 0, loop_end = 0; bool truncated = false, held = false; float gain = 1; u32 notes = 0; u32 missing = 0; };
RenderInfo render_seq(View data, u32 start, u32 alloc_tracks, const Bank& bank, Sink& out, const std::string& path);
}
