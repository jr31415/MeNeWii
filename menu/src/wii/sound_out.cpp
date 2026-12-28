#include "sound_out.h"

#include <gccore.h>
#include <malloc.h>
#include <ogc/semaphore.h>

#include <cstdlib>
#include <cstring>

namespace mnw {

namespace {
// One block is being heard, the next one is ready and the one after that is being mixed.
constexpr int kBlocks = 3;
constexpr u32 kBytes = kMixFrame * 4;
u32* block[kBlocks];                                  // samples of both sides: right, left
volatile u32 heard;                                   // blocks that have begun to play
volatile bool running;
std::atomic<Sounds*> source{nullptr};
sem_t wake;
lwp_t thread;

void begun() {                                        // interrupt: a block has begun, so the output wants to know the next one
    heard = heard + 1;
    AUDIO_InitDMA((u32)block[heard % kBlocks], kBytes);
    LWP_SemPost(wake);
}

void* mixer(void*) {
    for (u32 n = 2;; n++) {
        LWP_SemWait(wake);
        if (!running) return nullptr;
        u32* b = block[n % kBlocks];
        if (Sounds* s = source) {
            s->render((s16*)b);                       // left, right
            for (int i = 0; i < kMixFrame; i++) b[i] = b[i] << 16 | b[i] >> 16;
        } else std::memset(b, 0, kBytes);
        DCFlushRange(b, kBytes);
    }
}
}  // namespace

SoundOut::SoundOut() {
    for (u32*& b : block) { b = (u32*)memalign(32, kBytes); std::memset(b, 0, kBytes); DCFlushRange(b, kBytes); }
    heard = 0;
    running = true;
    source = nullptr;
    LWP_SemInit(&wake, 0, 1000);
    LWP_CreateThread(&thread, mixer, nullptr, nullptr, 32 * 1024, 110);                    // goes before everything but interrupts
    AUDIO_Init(nullptr);
    AUDIO_SetDSPSampleRate(AI_SAMPLERATE_32KHZ);
    AUDIO_RegisterDMACallback(begun);
    AUDIO_InitDMA((u32)block[0], kBytes);
    AUDIO_StartDMA();
}

void SoundOut::play(Sounds* s) { source = s; }

SoundOut::~SoundOut() {
    AUDIO_StopDMA();
    AUDIO_RegisterDMACallback(nullptr);
    running = false;
    LWP_SemPost(wake);
    LWP_JoinThread(thread, nullptr);
    LWP_SemDestroy(wake);
    for (u32* b : block) std::free(b);
}

}  // namespace mnw
