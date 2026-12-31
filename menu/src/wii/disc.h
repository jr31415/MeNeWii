// The disc drive, watched beside the picture: what is in it, read as far as the menu shows it.
#pragma once
#include <gccore.h>

#include "platform.h"

namespace mnw {

// While one exists the drive is being watched. There may be only one.
class DiscDrive {
public:
    // region: the console's, as in Settings. raw: banners may be read past IOS (a Wii's drive, not a
    // Wii U's), which keeps the hardware access that a copy of the disc needs.
    DiscDrive(int region, bool raw);
    ~DiscDrive();
    bool poll(DiscInfo& out);                         // true, and out filled in, when something has changed
    void stop_when_done() { stop_ = true; }           // the console is being switched off
    // For a copy of the disc, which drives the drive itself: the watching stops, and hold() returns
    // once it has.
    void hold(bool on);
    bool restart();                                   // while held: as if the disc were put in anew

private:
    void watch();
    DiscInfo read_disc();
    std::shared_ptr<const Bytes> read_banner();       // of the open partition
    std::shared_ptr<const Bytes> read_banner_raw();   // of the disc's, unopened; null: it could not be
    void publish(const DiscInfo& d);

    const int region_;
    bool raw_;
    lwp_t thread_ = LWP_THREAD_NULL;
    mutex_t lock_ = LWP_MUTEX_NULL;
    DiscInfo info_;
    u32 version_ = 0, seen_ = 0;
    volatile bool quit_ = false, stop_ = false, hold_ = false, held_ = false;
};

}  // namespace mnw
