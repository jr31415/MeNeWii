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
// sequence is the one CleanRip (emu_kidid, GPL) uses.
class Sectors : public DiscReader {
public:
    explicit Sectors(DiscDrive& drive) : drive_(drive) {}
    bool read(std::uint64_t off, u32 len, u8* to) override {
        if (*(volatile u32*)0xCD800064 != 0xFFFFFFFF || !buffer_.p) return false;
        for (u32 done = 0; done < len;) {
            const u32 n = std::min(len - done, kChunk);
            bool got = false;
            for (int tries = 0; tries < 5 && !got; tries++) {
                if (tries == 2 || tries == 4) drive_.restart();       // as if put in anew
                got = raw(off + done, n);
                if (!got) usleep(100000);
            }
            if (!got) {
                report("copy: the disc would not read at %u KB", (unsigned)((off + done) >> 10));
                return false;
            }
            std::memcpy(to + done, buffer_.p, n);
            done += n;
        }
        return true;
    }

private:
    bool raw(std::uint64_t off, u32 len) {
        volatile u32* const reg = (volatile u32*)0xCD806000;
        DCInvalidateRange(buffer_.p, len);
        reg[0] = 0x2E;                                // what it last reported is cleared
        reg[1] = 0;
        reg[2] = 0xA8000000u;                         // read: from a place in words, so many bytes
        reg[3] = (u32)(off >> 2);
        reg[4] = len;
        reg[5] = (u32)buffer_.p & 0x1FFFFFFF;
        reg[6] = len;
        reg[7] = 3;                                   // into memory, and go
        const u64 from = gettime();
        while (reg[7] & 1) {
            if (diff_sec(from, gettime()) > 30) return false;
            usleep(200);
        }
        DCInvalidateRange(buffer_.p, len);
        return !(reg[0] & 0x4);
    }
    DiscDrive& drive_;
    Buffer buffer_;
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
        reader_.reset(new Sectors(drive_));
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
    if (reader_) drive_.hold(false);
    reader_.reset();
}

void WiiDumps::stop() {
    if (job_) job_->cancel();
    if (thread_ != LWP_THREAD_NULL) LWP_JoinThread(thread_, nullptr);
    thread_ = LWP_THREAD_NULL;
}

}  // namespace mnw
