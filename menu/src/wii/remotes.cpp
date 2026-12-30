#include "remotes.h"

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/machine/processor.h>
#include <wiiuse/wpad.h>

#include <algorithm>
#include <cstring>

#include "report.h"

// From libwiiuse and libbte, whose headers leave these out.
extern "C" {
typedef signed char InquiryDone(void* arg, void* pcb, void* found, u16 result);
void set_speakervol(int vol);
InquiryDone bte_inquiry_complete;                     // connects the remote a scan has found
signed char hci_inquiry(u32 lap, u8 length, u8 most, InquiryDone* done);
}

namespace mnw {

namespace {
constexpr int kRemotes = 4;
constexpr u32 kSamples = 16 * 1024;                   // more than the longest of the console's sounds
constexpr int kEnable = 6;                            // frames a speaker is given to come on

struct Speaker {
    std::shared_ptr<const Bytes> waiting;             // to be sent once the speaker is on
    int wait = 0, volume = -1;
    u8 data[kSamples / 2 + 20];                       // as it is sent: it must stay while it plays
} speakers[kRemotes];

bool there(int pad) { return WPAD_Probe(pad, nullptr) == WPAD_ERR_NONE; }

void send(int pad, const Bytes& pcm) {
    static s16 samples[kSamples];
    const u32 n = std::min<u32>(pcm.size() / 2, kSamples);
    std::memcpy(samples, pcm.data(), n * 2);          // the console's order is this machine's
    Speaker& s = speakers[pad];
    std::memset(s.data, 0, sizeof s.data);
    WPADEncStatus state;
    WPAD_EncodeData(&state, WPAD_ENC_FIRST, samples, n, s.data);
    WPAD_SendStreamData(pad, s.data, (n / 2 + 19) / 20 * 20);
}

// The library's own search scans for 4 s and only then acts, with pauses between: a remote can be
// holding 1 and 2 for 6 s before it is heard. Short scans one after another find it in about one.
constexpr u32 kFirstMs = 500;                         // for the remotes to be let go of
constexpr u32 kEveryMs = 1600;
constexpr u8 kLength = 1;                             // of a scan, in the radio's units of 1.28 s
bool searching;
u64 next_scan;

// The end of a scan. The library's handler starts another at once when nothing answered, which
// would pile them up beside the ones here, so it only hears of those that found something.
signed char scanned(void* arg, void* pcb, void* found, u16 result) {
    if (found && !result) bte_inquiry_complete(arg, pcb, found, result);
    return 0;
}
}  // namespace

void wii_motor(int pad, bool on) {
    if (pad < 0 || pad >= kRemotes) return;
    const s32 r = WPAD_Rumble(pad, on);
    static bool said = false;
    if (on && !said) { said = true; report("remote %d: first buzz asked for (%d)", pad, (int)r); }
}

void wii_speak(int pad, std::shared_ptr<const Bytes> pcm, int volume) {
    if (pad < 0 || pad >= kRemotes || !pcm || !there(pad)) return;
    static bool said = false;
    if (!said) { said = true; report("remote %d: first sound asked for (%u bytes, volume %d)", pad, (unsigned)pcm->size(), volume); }
    Speaker& s = speakers[pad];
    s.waiting = std::move(pcm);
    if (!WPAD_IsSpeakerEnabled(pad) || s.volume != volume) {       // its volume is set as it comes on
        WPAD_ControlSpeaker(pad, 0);
        set_speakervol(volume * 0x40 / 127);          // the speaker's own scale ends at 0x40
        WPAD_ControlSpeaker(pad, 1);
        s.volume = volume;
        s.wait = kEnable;
    }
}

void wii_speakers_off() {
    for (int i = 0; i < kRemotes; i++) {
        speakers[i].waiting.reset();
        speakers[i].volume = -1;
        if (there(i) && WPAD_IsSpeakerEnabled(i)) WPAD_ControlSpeaker(i, 0);
    }
}

void wii_search_remotes(bool on) {
    searching = on;
    if (!on) return;
    for (Speaker& k : speakers) { k.volume = -1; k.waiting.reset(); }
    // Lets go of every remote and tells the radio's side what to do with one that is found.
    WPAD_Search();
    WPAD_StopSearch();
    next_scan = gettime() + millisecs_to_ticks(kFirstMs);
}

void wii_step_remotes() {
    for (int i = 0; i < kRemotes; i++) {
        Speaker& s = speakers[i];
        if (!s.waiting || (s.wait > 0 && s.wait--)) continue;
        if (there(i)) send(i, *s.waiting);
        s.waiting.reset();
    }
    if (!searching || gettime() < next_scan) return;
    next_scan = gettime() + millisecs_to_ticks(kEveryMs);
    u32 level;
    _CPU_ISR_Disable(level);                          // the radio's side runs on interrupts
    hci_inquiry(0x9E8B00, kLength, 255, scanned);     // the address every device answers to
    _CPU_ISR_Restore(level);
}

void wii_remotes_quiet() {
    searching = false;
    for (int i = 0; i < kRemotes; i++) wii_motor(i, false);
    wii_speakers_off();
}

}  // namespace mnw
