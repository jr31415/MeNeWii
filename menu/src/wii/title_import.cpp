// libogc has no calls for this way of installing, so they are made to /dev/es directly: the requests
// the Wii Menu makes to copy a channel back from an SD card (ES_ImportTitleInit's second form, then
// the contents, as the wii-ipl decompilation names them; see README, Credits).
#include "title_import.h"

#include <cstring>

#include "card.h"

namespace mnw {

namespace {
constexpr u64 kMenu = 0x0000000100000002ull;
constexpr s32 kContentBegin = 0x03, kContentData = 0x04, kContentEnd = 0x05, kTitleDone = 0x06, kBackupInit = 0x2B, kTitleCancel = 0x2F;
constexpr size_t kChunk = 16 * 1024, kTmdMost = 0x1E4 + 512 * 36;

ioctlv vec[2] ATTRIBUTE_ALIGN(32);
u8 data[kChunk > kTmdMost ? kChunk : (kTmdMost + 31) & ~31] ATTRIBUTE_ALIGN(64);
u64 title_arg ATTRIBUTE_ALIGN(32);
u32 number_arg ATTRIBUTE_ALIGN(32);

void set(int i, void* p, u32 len) { vec[i].data = p; vec[i].len = len; }
}  // namespace

bool WiiTitleImport::begin(const Bytes& tmd) {
    static u64 now ATTRIBUTE_ALIGN(32);
    static char name[] ATTRIBUTE_ALIGN(32) = "/dev/es";
    end();
    if (tmd.empty() || tmd.size() > sizeof data) return false;
    // The key the contents are read with goes by who asks: the menu gets the console's own.
    if (ES_GetTitleID(&now) < 0 || now != kMenu) wii_identify_as_menu();
    es_ = IOS_Open(name, 0);
    if (es_ < 0) return false;
    std::memcpy(data, tmd.data(), tmd.size());
    set(0, data, tmd.size());
    begun_ = IOS_Ioctlv(es_, kBackupInit, 1, 0, vec) >= 0;
    if (!begun_) end();
    return begun_;
}

bool WiiTitleImport::open(std::uint64_t title, u32 content) {
    if (!begun_) return false;
    title_arg = title;
    number_arg = content;
    set(0, &title_arg, sizeof title_arg);
    set(1, &number_arg, sizeof number_arg);
    content_ = IOS_Ioctlv(es_, kContentBegin, 2, 0, vec);
    return content_ >= 0;
}

bool WiiTitleImport::write(const u8* from, size_t len) {
    if (content_ < 0 || !len || len > kChunk) return false;
    std::memcpy(data, from, len);
    number_arg = (u32)content_;
    set(0, &number_arg, sizeof number_arg);
    set(1, data, len);
    return IOS_Ioctlv(es_, kContentData, 2, 0, vec) >= 0;
}

bool WiiTitleImport::close() {
    if (content_ < 0) return false;
    number_arg = (u32)content_;
    content_ = -1;
    set(0, &number_arg, sizeof number_arg);
    return IOS_Ioctlv(es_, kContentEnd, 1, 0, vec) >= 0;
}

bool WiiTitleImport::commit() {
    if (!begun_ || content_ >= 0 || IOS_Ioctlv(es_, kTitleDone, 0, 0, vec) < 0) return false;
    begun_ = false;
    return true;
}

// Anything not committed is thrown away by IOS.
void WiiTitleImport::end() {
    if (content_ >= 0) close();
    if (begun_) IOS_Ioctlv(es_, kTitleCancel, 0, 0, vec);
    begun_ = false;
    if (es_ >= 0) IOS_Close(es_);
    es_ = -1;
}

}  // namespace mnw
