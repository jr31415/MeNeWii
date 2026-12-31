// Copying the disc in the drive to the SD card or a USB drive, as the files a backup is kept in: a Wii
// disc as a WBFS file, split so that FAT32 takes it; a GameCube disc as an image.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "platform.h"
#include "tr.h"

namespace mnw {

class DiscCopy {
public:
    enum Phase { kPlanning, kAskReplace, kCopying, kDone, kFailed, kCancelled };

    // open: the drive and where to write, taken when the work begins. Null: the reason is in `why`.
    struct Ends { DiscReader* disc = nullptr; CopyTarget* to = nullptr; };
    explicit DiscCopy(std::function<Ends(Tr& why)> open) : open_(std::move(open)) {}

    // One piece of the work; false once it is over. To be called from one thread only.
    bool work();

    // These may be called from another thread than work().
    Phase phase() const { return phase_; }
    bool over() const { return phase_ >= kDone; }
    bool waiting() const { return phase_ == kAskReplace && !replace_; }
    Tr why() const { return why_; }                   // of kFailed
    const std::string& trouble() const { return trouble_; }       // and, of a disc that would not read, how
    u32 done() const { return done_; }                // in KB
    u32 total() const { return total_; }
    void replace() { replace_ = true; }               // the answer to kAskReplace; "no" is cancel()
    void cancel() { cancel_ = true; }
    // Once done: what the menu knows the copy as, and where it is on its card or drive.
    const std::string& key() const { return key_; }
    const std::string& path() const { return paths_.front(); }

private:
    bool plan();
    bool start();
    bool piece();
    bool fail(Tr why);
    void abandon();                                   // what has been written goes
    bool bytes(std::uint64_t off, u32 len, Bytes& out);     // of the disc, from anywhere in it
    bool put(const u8* data, u32 len);                // at the end of the copy, across its parts

    std::function<Ends(Tr&)> open_;
    Ends ends_;
    volatile Phase phase_ = kPlanning;
    volatile bool replace_ = false, cancel_ = false;
    volatile u32 done_ = 0, total_ = 0;
    Tr why_ = Tr::kDiscUnreadable;
    std::string trouble_;

    bool wii_ = false;
    std::string key_;
    std::vector<std::string> paths_;                  // the copy's file, or its parts
    std::vector<u32> kept_;                           // of a Wii disc: the blocks that are copied, in order
    Bytes head_;                                      // of a WBFS file: its first block
    std::uint64_t disc_size_ = 0, size_ = 0, at_ = 0; // of the disc, of the copy, and how far it has got
    size_t part_ = 0;                                 // the one being written
    bool open_part_ = false;
};

// What the machine gives for a copy.
struct Dumps {
    virtual ~Dumps() {}
    virtual std::shared_ptr<DiscCopy> start(int volume) = 0;   // to 0 the SD card, or 1 a USB drive
    virtual void tick() {}                                     // once a frame, where there is no thread
    virtual void stop() {}                                     // ends what is going on, and waits for it
};

}  // namespace mnw
