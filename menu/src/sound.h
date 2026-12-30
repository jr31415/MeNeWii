// Everything one can hear: the menu's own music and effects, played live from its sound archive,
// and the sounds of channels. The same code runs in the desktop tests.
#pragma once
#include <atomic>
#include <functional>

#include "brsar.h"
#include "synth.h"

namespace mnw {

class Sounds {
public:
    explicit Sounds(Bytes archive);                   // the console's IplSound.brsar; decodes all instruments
    ~Sounds();
    // One thread gives the orders ...
    int play(const char* name, float volume = 1);     // returns a number to refer to it by (0: there is no such sound)
    int play(std::shared_ptr<const Wave> wave, float volume = 1);
    void volume(int id, float to, int frames = 0);    // glides there; frames of the picture
    void aim(int id, float pan, float pitch = 1);     // from -1 left to 1 right; pitch: a factor on the speed
    void stop(int id, int frames = 0);                // fades out; the sound is gone afterwards
    void hold(int id, bool on);                       // pauses and goes on
    void freeze(bool on, int frames);                 // every sound there now is fades out and waits, or comes back
    void clear();                                     // every sound there now is ends
    bool playing(int id) const;
    // ... another one asks for the next 3 ms (kMixFrame samples, stereo, kMixRate).
    void render(s16* out);
    bool mono = false;
    std::function<void(const char*)> on_play;         // for tests: told about every sound of the menu
private:
    struct Sound;
    struct Order { enum Kind : u8 { kStart, kVolume, kStop, kHold, kFreeze, kClear, kAim } kind; int id; float to; int frames; Sound* sound; float pitch = 1; };
    // Orders travel one way and finished sounds the other, so neither side ever waits and
    // the mixing side never allocates.
    template <class T, int N> struct Pipe {
        T items[N];
        std::atomic<u32> in{0}, out{0};
        bool put(const T& t) { u32 i = in.load(std::memory_order_relaxed); if (i - out.load(std::memory_order_acquire) >= (u32)N) return false; items[i % N] = t; in.store(i + 1, std::memory_order_release); return true; }
        bool get(T& t) { u32 o = out.load(std::memory_order_relaxed); if (o == in.load(std::memory_order_acquire)) return false; t = items[o % N]; out.store(o + 1, std::memory_order_release); return true; }
    };
    int start(Sound* s, float volume);
    void obey(const Order& o);
    void remove(int i);

    Bytes data_;
    SoundArchive ar_;
    std::map<std::string, int> index_;
    std::vector<std::shared_ptr<Bank>> banks_;
    std::map<u32, std::vector<std::shared_ptr<Wave>>> waves_;      // by file: the sounds that are single recordings
    Pipe<Order, 64> orders_;
    Pipe<Sound*, 64> done_;
    static constexpr int kMax = 32;
    Sound* now_[kMax];
    int count_ = 0, next_id_ = 1;
    std::atomic<int> alive_[kMax], obeyed_{0};        // the numbers of the sounds in now_; the latest one that was started
    Reverb reverb_;
};

}  // namespace mnw
