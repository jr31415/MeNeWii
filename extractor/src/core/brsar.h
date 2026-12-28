// BRSAR: the archive with all sounds of a program, opened for reading.
#pragma once
#include "audio.h"
namespace mnw {

struct SarRef { u8 kind, type; size_t at; bool ok; };

// The body of a wave sound (RWSD) or bank (RBNK) file; references in it count from the body's start.
struct SarBody {
    View f;
    size_t wave = 0, body = 0;
    explicit SarBody(View v) : f(v) { body = v.r32(16) + 8; wave = v.r32(24); }
    SarRef ref(size_t o) const { SarRef r{f.r8(o), f.r8(o + 1), body + f.r32(o + 4), false}; r.ok = r.kind == 1 && f.r32(o + 4) != 0; return r; }
};

struct SoundArchive {
    explicit SoundArchive(View data);

    View d;
    size_t info = 0;                                  // what the references in the tables count from
    std::vector<std::string> names;
    std::vector<size_t> sounds, banks, players, file_infos, groups;    // where each record is; 0: there is none
    struct File { View data, wave; bool ok = false; };
    std::vector<File> files;
    std::vector<std::string> problems;

    enum Type { kSequence = 1, kStream = 2, kWave = 3 };
    struct Sound {
        std::string name;
        u32 file, player, param[2];
        int volume, priority, type, remote_filter, pan_mode, pan_curve, actor_player;
        SarRef detail, space;                         // space: settings for sounds placed around the listener
    };
    Sound sound(size_t i) const;
    int find(const std::string& name) const;          // sound number, or -1
    std::string name(u32 i) const { return i < names.size() ? names[i] : ""; }
    SarRef ref(size_t o) const { SarRef r{d.r8(o), d.r8(o + 1), info + d.r32(o + 4), false}; r.ok = r.kind == 1 && d.r32(o + 4) != 0; return r; }

    std::vector<std::shared_ptr<Wave>> waves(u32 file, const std::string& who);              // null: could not be read (see problems)
    std::shared_ptr<Bank> bank(u32 i);                // instruments and their samples
    View sequence(u32 file) const;                    // the commands of a sequence file
    static Region region(View f, size_t o);
};

}  // namespace mnw
