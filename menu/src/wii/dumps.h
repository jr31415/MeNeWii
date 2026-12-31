// Copying the disc in the drive on the console: the drive's sectors, the SD card or a USB drive to
// write to, and a thread for the work (disc_copy.h).
#pragma once
#include <gccore.h>

#include <memory>

#include "card.h"
#include "disc.h"
#include "disc_copy.h"
#include "volumes.h"

namespace mnw {

// The drive's sectors as they are on the disc, read past IOS, which takes full hardware access.
struct RawDisc : DiscReader {
    virtual bool used() const = 0;                    // the drive is no longer as IOS left it: restart() it
    // tries: at each piece; seconds: what each may take. as_it_is: IOS has just reset the drive and
    // read the disc's ID, so it is read as it stands, and reset only if that will not do. Each reset
    // is heard: the disc stops and spins up again.
    static std::unique_ptr<RawDisc> make(int tries, int seconds, bool as_it_is = false);
};

class WiiDumps : public Dumps {
public:
    WiiDumps(DiscDrive& drive, WiiCard& card, WiiUsb& usb) : drive_(drive), card_(card), usb_(usb) {}
    ~WiiDumps() override { stop(); }
    std::shared_ptr<DiscCopy> start(int volume) override;
    void stop() override;

private:
    void run();
    DiscDrive& drive_;
    WiiCard& card_;
    WiiUsb& usb_;
    std::shared_ptr<DiscCopy> job_;
    std::unique_ptr<DiscReader> reader_;
    std::unique_ptr<CopyTarget> target_;
    lwp_t thread_ = LWP_THREAD_NULL;
    int volume_ = 0;
};

}  // namespace mnw
