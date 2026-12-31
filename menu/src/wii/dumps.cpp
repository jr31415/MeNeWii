#include "dumps.h"

#include <fat.h>
#include <fcntl.h>
#include <malloc.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/usbstorage.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "report.h"

namespace mnw {

namespace {

constexpr u32 kChunk = 64 * 1024;
const char* const kUsbName = "mnwusbw";

struct Buffer {                                       // as the drive and the cards want their memory
    u8* p;
    Buffer() : p((u8*)memalign(32, kChunk)) {}
    ~Buffer() { std::free(p); }
};

// The disc drive's own registers, which full hardware access lets be used. IOS's unencrypted read
// gives only a few stretches of a disc; the drive's read command gives all of it as it is kept. The
// sequence is the one CleanRip (emu_kidid, GPL) uses: the drive reset by its pins, the disc's ID
// read, then reads (a drive IOS has just readied needs no reset: see RawDisc::make). Its interrupts
// are left off meanwhile, so that IOS's driver takes no notice.
class Sectors : public RawDisc {
public:
    Sectors(int tries, int seconds, bool as_it_is) : ready_(as_it_is), as_it_is_(as_it_is), tries_(tries), seconds_(seconds) {}

    bool read(std::uint64_t off, u32 len, u8* to) override {
        if (*(volatile u32*)0xCD800064 != 0xFFFFFFFF) return failed("A", off);
        if (!buffer_.p) return failed("M", off);
        const u32 masks = reg()[0] & 0x2A;            // which of its interrupts IOS has on
        for (u32 done = 0; done < len;) {
            const u32 n = std::min(len - done, kChunk);
            bool got = false;
            for (int tries = 0; tries < tries_ && !got; tries++) {
                // As if put in anew; sooner where the drive has only been tried as it stood.
                if (tries == 2 || tries == 4 || (tries == 1 && as_it_is_ && !used_)) ready_ = false;
                if (!ready_) ready_ = prepare();
                got = ready_ && raw(0xA8000000u, (u32)((off + done) >> 2), n);
                if (!got) usleep(100000);
            }
            if (!got) return failed(last_, off + done);
            std::memcpy(to + done, buffer_.p, n);
            done += n;
        }
        // Never reset: IOS goes on with the drive where it was, so its interrupts go back on.
        if (!used_) reg()[0] = masks | 0x54;
        return true;
    }
    std::string trouble() const override { return trouble_; }
    bool used() const override { return used_; }

private:
    static volatile u32* reg() { return (volatile u32*)0xCD806000; }

    bool failed(const std::string& how, std::uint64_t at) {
        trouble_ = how;
        report("copy: the disc would not read at %u KB (%s; access %08X, status %08X, control %08X, left %08X)", (unsigned)(at >> 10), how.c_str(),
               (unsigned)*(volatile u32*)0xCD800064, (unsigned)reg()[0], (unsigned)reg()[7], (unsigned)reg()[6]);
        return false;
    }

    static bool finished(int seconds) {
        const u64 from = gettime();
        while (reg()[7] & 1) {
            if (diff_sec(from, gettime()) > (u32)seconds) return false;
            usleep(200);
        }
        return true;
    }

    // What the drive says went wrong with its last command.
    static u32 drive_error() {
        reg()[0] = 0x54;
        reg()[2] = 0xE0000000u;
        reg()[8] = 0;
        reg()[7] = 1;                                 // an answer in the register, not in memory
        return finished(5) ? reg()[8] : 0xFFFFFFFFu;
    }

    bool prepare() {
        volatile u32* const spin = (volatile u32*)0xCD8000E0;
        volatile u32* const resets = (volatile u32*)0xCD800194;
        used_ = true;
        *spin &= ~0x10u;                              // spinning up (the pin is active low)
        *resets &= ~0x400u;                           // the drive held in reset
        usleep(1000);
        *resets |= 0x400u;
        usleep(1000);
        if (!raw(0xA8000040u, 0, 32)) {               // the disc's ID, before anything else of it
            last_ = "I " + last_;
            return false;
        }
        return true;
    }

    // One command that reads into the buffer. False: last_ says how it went wrong.
    bool raw(u32 command, u32 at, u32 len) {
        std::memset(buffer_.p, 0xA5, 32);             // to tell whether anything arrived
        DCFlushRange(buffer_.p, 32);
        DCInvalidateRange(buffer_.p, len);
        reg()[0] = 0x54;                              // what it last reported is cleared
        reg()[2] = command;                           // read: from a place in words, so many bytes
        reg()[3] = at;
        reg()[4] = len;
        reg()[5] = (u32)buffer_.p & 0x1FFFFFFF;
        reg()[6] = len;
        reg()[7] = 3;                                 // into memory, and go
        if (!finished(seconds_)) { last_ = "T"; return false; }
        DCInvalidateRange(buffer_.p, len);
        if (reg()[0] & 0x4) {
            char what[16];
            std::snprintf(what, sizeof what, "E %06X", (unsigned)drive_error());
            last_ = what;
            return false;
        }
        for (int i = 0; i < 32; i++)
            if (buffer_.p[i] != 0xA5) return true;
        last_ = "N";                                  // no complaint, and nothing written
        return false;
    }

    Buffer buffer_;
    std::string last_, trouble_;
    bool ready_, used_ = false;
    const bool as_it_is_;
    const int tries_, seconds_;
};

// A card or drive that libfat has taken up.
class FatTarget : public CopyTarget {
public:
    explicit FatTarget(const std::string& name) : name_(name) {}
    ~FatTarget() override { close(); }
    std::uint64_t room() override {
        struct statvfs v;
        if (statvfs((name_ + ":/").c_str(), &v)) return 0;
        return (std::uint64_t)v.f_bsize * v.f_bfree;
    }
    std::uint64_t size(const std::string& path) override {
        struct stat st;
        return stat(at(path).c_str(), &st) ? 0 : (std::uint64_t)(u32)st.st_size;
    }
    bool create(const std::string& path) override {
        close();
        for (size_t slash = path.find('/', 1); slash != std::string::npos; slash = path.find('/', slash + 1))
            mkdir(at(path.substr(0, slash)).c_str(), 0777);
        file_ = open(at(path).c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
        return file_ >= 0;
    }
    bool write(const u8* data, u32 len) override {
        if (file_ < 0 || !buffer_.p) return false;
        for (u32 done = 0; done < len;) {
            const u32 n = std::min(len - done, kChunk);
            std::memcpy(buffer_.p, data + done, n);
            if (::write(file_, buffer_.p, n) != (ssize_t)n) return false;
            done += n;
        }
        return true;
    }
    bool close() override {
        if (file_ < 0) return true;
        const bool ok = ::close(file_) == 0;
        file_ = -1;
        return ok;
    }
    bool rename(const std::string& from, const std::string& to) override { return ::rename(at(from).c_str(), at(to).c_str()) == 0; }
    void remove(const std::string& path) override { unlink(at(path).c_str()); }

private:
    std::string at(const std::string& path) const { return name_ + ":" + path; }
    std::string name_;
    int file_ = -1;
    Buffer buffer_;
};

}  // namespace

std::unique_ptr<RawDisc> RawDisc::make(int tries, int seconds, bool as_it_is) {
    return std::unique_ptr<RawDisc>(new Sectors(tries, seconds, as_it_is));
}

std::shared_ptr<DiscCopy> WiiDumps::start(int volume) {
    stop();
    volume_ = volume;
    job_ = std::make_shared<DiscCopy>([this](Tr& why) {
        DiscCopy::Ends ends;
        if (volume_ == 0) {
            if (!card_.ready()) { why = Tr::kNoSdCard; return ends; }
            target_.reset(new FatTarget(card_.name()));
        } else {
            if (!usb_.ready()) { why = Tr::kNoUsbDrive; return ends; }
            // Only FAT32 can be written; the menu's own reader of the drive is left as it is.
            if (!fatMount(kUsbName, &__io_usbstorage, 0, 8, 64)) { why = Tr::kNotWritten; return ends; }
            target_.reset(new FatTarget(kUsbName));
        }
        drive_.hold(true);
        reader_ = RawDisc::make(5, 30);
        ends.disc = reader_.get();
        ends.to = target_.get();
        return ends;
    });
    if (LWP_CreateThread(&thread_, [](void* p) -> void* { ((WiiDumps*)p)->run(); return nullptr; }, this, nullptr, 64 * 1024, 40) < 0) {
        thread_ = LWP_THREAD_NULL;
        job_->cancel();
        job_->work();
    }
    return job_;
}

void WiiDumps::run() {
    const u64 from = gettime();
    while (job_->work())
        if (job_->waiting()) usleep(50000);
    report("copy: %s after %u s, %u of %u MB",
           job_->phase() == DiscCopy::kDone ? "done" : job_->phase() == DiscCopy::kCancelled ? "cancelled" : "failed",
           (unsigned)diff_sec(from, gettime()), (unsigned)(job_->done() >> 10), (unsigned)(job_->total() >> 10));
    const bool usb = target_ && volume_ == 1;
    target_.reset();
    if (usb) {
        fatUnmount(kUsbName);
        usb_.forget();                                // what it had read of the drive is out of date
    }
    if (reader_) {
        if (static_cast<RawDisc*>(reader_.get())->used()) drive_.restart();   // IOS takes it up again
        drive_.hold(false);
    }
    reader_.reset();
}

void WiiDumps::stop() {
    if (job_) job_->cancel();
    if (thread_ != LWP_THREAD_NULL) LWP_JoinThread(thread_, nullptr);
    thread_ = LWP_THREAD_NULL;
}

}  // namespace mnw
