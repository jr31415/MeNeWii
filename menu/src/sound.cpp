#include "sound.h"

#include <cmath>
#include <cstring>

namespace mnw {

namespace {
constexpr float kUpdates = 1001 / 60.0f / 3;          // 3 ms updates per frame of the picture
}

struct Sounds::Sound {
    int id = 0, player = -1, priority = 64;
    float level = 1;                                  // from the archive
    Glide fade;                                       // on top of that; counted in updates
    Glide duck;                                       // and on top of that, while everything waits
    bool stopping = false, held = false, frozen = false;
    std::unique_ptr<Sequence> seq;                    // either written music ...
    std::shared_ptr<const Wave> wave;                 // ... or one recording
    Voice voice;
    double rate = 1;
    float pan = 0, pitch = 1;                         // set while it plays

    bool mix(const MixBus& bus) {                     // false once there is nothing left to hear
        const float v = level * fade.v * duck.v;
        if (seq) { seq->ticks(); seq->mix(bus, v, pan, pitch); return !seq->done(); }
        voice.env.ms(3);
        return !voice.env.silent() && voice.mix(bus, rate * pitch, v * voice.level * powf(10.f, voice.env.v / 200.f), voice.pan + pan);
    }
};

Sounds::Sounds(Bytes archive) : data_(std::move(archive)), ar_(View(data_)) {
    for (size_t i = 0; i < ar_.sounds.size(); i++) if (ar_.sounds[i]) index_[ar_.sound(i).name] = (int)i;
    for (size_t i = 0; i < ar_.banks.size(); i++) banks_.push_back(ar_.banks[i] ? ar_.bank((u32)i) : nullptr);
    for (size_t i = 0; i < ar_.sounds.size(); i++) if (ar_.sounds[i]) {
        SoundArchive::Sound s = ar_.sound(i);
        if (s.type == SoundArchive::kWave && !waves_.count(s.file)) waves_[s.file] = ar_.waves(s.file, s.name);
    }
    for (std::atomic<int>& a : alive_) a = 0;
}
Sounds::~Sounds() {
    for (int i = 0; i < count_; i++) delete now_[i];
    Order o; while (orders_.get(o)) delete o.sound;
    Sound* s; while (done_.get(s)) delete s;
}

int Sounds::start(Sound* s, float v) {
    for (Sound* old; done_.get(old);) delete old;
    s->id = next_id_++;
    s->fade.set(v, 0);
    s->duck.set(1, 0);
    if (orders_.put({Order::kStart, s->id, 0, 0, s})) return s->id;
    delete s;
    return 0;
}

int Sounds::play(const char* name, float v) {
    auto f = index_.find(name);
    if (f == index_.end()) return 0;
    if (on_play) on_play(name);
    const SoundArchive::Sound x = ar_.sound((size_t)f->second);
    std::unique_ptr<Sound> s(new Sound);
    s->player = (int)x.player; s->priority = x.priority; s->level = x.volume / 127.f;
    if (x.type == SoundArchive::kSequence) {
        const u32 bank = ar_.d.r32(x.detail.at + 4);
        if (bank >= banks_.size() || !banks_[bank]) return 0;
        s->seq.reset(new Sequence(ar_.sequence(x.file), ar_.d.r32(x.detail.at), *banks_[bank]));
    } else if (x.type == SoundArchive::kWave) {
        // A "wave sound" can hold several notes; the menu's are all a single one that starts at once.
        const SarBody b(ar_.files[x.file].data);
        const size_t w = b.ref(b.body + 4 + ar_.d.r32(x.detail.at) * 8).at, info = b.ref(w).at;
        const Region r = ar_.region(b.f, b.ref(b.ref(w + 16).at + 4).at);
        const auto& all = waves_[x.file];
        if (r.wave < 0 || (size_t)r.wave >= all.size() || !all[r.wave]) return 0;
        s->wave = all[r.wave];
        s->rate = (double)s->wave->rate / kMixRate * b.f.rf(info) * r.tune * std::pow(2.0, (60 - r.key) / 12.0);
        s->voice.w = s->wave.get();
        s->voice.level = r.volume / 127.f;
        s->voice.pan = (r.pan - 64) / 63.f + (b.f.r8(info + 4) - 64) / 63.f;
        s->voice.send_a = b.f.r8(info + 6) / 127.f;
        s->voice.env.set(r.attack, r.hold, r.decay, r.sustain, r.release);
    } else return 0;
    return start(s.release(), v);
}

int Sounds::play(std::shared_ptr<const Wave> w, float v) {
    if (!w || !w->frames()) return 0;
    Sound* s = new Sound;
    s->wave = w;
    s->rate = (double)w->rate / kMixRate;
    s->voice.w = w.get();
    s->voice.env.set(127, 0, 127, 127, 127);
    return start(s, v);
}

void Sounds::volume(int id, float to, int frames) { if (id) orders_.put({Order::kVolume, id, to, frames, nullptr}); }
void Sounds::aim(int id, float pan, float pitch) { if (id) orders_.put({Order::kAim, id, pan, 0, nullptr, pitch}); }
void Sounds::stop(int id, int frames) { if (id) orders_.put({Order::kStop, id, 0, frames, nullptr}); }
void Sounds::hold(int id, bool on) { if (id) orders_.put({Order::kHold, id, on ? 1.f : 0.f, 0, nullptr}); }
void Sounds::freeze(bool on, int frames) { orders_.put({Order::kFreeze, next_id_ - 1, on ? 1.f : 0.f, frames, nullptr}); }
void Sounds::clear() { orders_.put({Order::kClear, next_id_ - 1, 0, 0, nullptr}); }
bool Sounds::playing(int id) const {
    if (!id) return false;
    if (id > obeyed_.load(std::memory_order_acquire)) return true;                             // on its way
    for (const std::atomic<int>& a : alive_) if (a.load(std::memory_order_relaxed) == id) return true;
    return false;
}

// --- the mixing side ----------------------------------------------------------------------
void Sounds::remove(int i) {
    done_.put(now_[i]);                               // as many places as there are orders, so there is always one
    now_[i] = now_[--count_];
    for (int k = 0; k < kMax; k++) alive_[k].store(k < count_ ? now_[k]->id : 0, std::memory_order_relaxed);
}

void Sounds::obey(const Order& o) {
    if (o.kind == Order::kStart) {
        // Every sound belongs to a player that allows so many at a time: the least important one makes room.
        Sound* s = o.sound;
        const int max = s->player >= 0 && (size_t)s->player < ar_.players.size() && ar_.players[s->player] ? ar_.d.r8(ar_.players[s->player] + 4) : kMax;
        int same = 0, least = -1;
        for (int i = 0; i < count_; i++) if (now_[i]->player == s->player && !now_[i]->stopping) { same++; if (least < 0 || now_[i]->priority < now_[least]->priority || (now_[i]->priority == now_[least]->priority && now_[i]->id < now_[least]->id)) least = i; }
        const bool room = same < max || now_[least]->priority <= s->priority;
        if (same >= max && room) { now_[least]->stopping = true; now_[least]->fade.set(0, 1); }
        if (room && count_ < kMax) { now_[count_] = s; alive_[count_++].store(s->id, std::memory_order_relaxed); }
        else done_.put(s);
        obeyed_.store(o.id, std::memory_order_release);
        return;
    }
    if (o.kind == Order::kFreeze || o.kind == Order::kClear) {   // those that were there when it was asked
        for (int i = 0; i < count_; i++) {
            Sound& s = *now_[i];
            if (s.id > o.id) continue;
            if (o.kind == Order::kClear) { s.stopping = true; s.held = s.frozen = false; s.fade.set(0, 1); }
            else {
                s.frozen = o.to != 0;
                s.duck.set(s.frozen ? 0.f : 1.f, (int)std::lround(o.frames * kUpdates));
            }
        }
        return;
    }
    for (int i = 0; i < count_; i++) {
        Sound& s = *now_[i];
        if (s.id != o.id || s.stopping) continue;
        const int t = (int)std::lround(o.frames * kUpdates);
        if (o.kind == Order::kVolume) s.fade.set(o.to, t);
        if (o.kind == Order::kStop) { s.stopping = true; s.held = false; s.fade.set(0, std::max(t, 1)); }
        if (o.kind == Order::kHold) s.held = o.to != 0;
        if (o.kind == Order::kAim) { s.pan = o.to; s.pitch = o.pitch; }
    }
}

void Sounds::render(s16* out) {
    Order o;
    while (orders_.get(o)) obey(o);
    s32 main[kMixFrame * 2] = {}, fx[kMixFrame * 2] = {};
    const MixBus bus{main, fx, nullptr, mono};
    for (int i = 0; i < count_;) {
        Sound& s = *now_[i];
        if (s.held || (s.frozen && !s.duck.t)) { i++; continue; }
        s.duck.tick();
        const bool last = s.stopping && s.fade.t <= 1;
        s.fade.tick();
        if (!s.mix(bus) || last) remove(i); else i++;
    }
    reverb_.run(fx, main);
    for (int i = 0; i < kMixFrame * 2; i++) {
        const s32 x = (main[i] + (1 << (kMixShift - 1))) >> kMixShift;
        out[i] = (s16)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
    }
}

}  // namespace mnw
