#include "title_export.h"

#include <cstring>

#include "card.h"
#include "report.h"

namespace mnw {

namespace {
constexpr u64 kMenu = 0x0000000100000002ull;
constexpr size_t kChunk = 16 * 1024;
constexpr size_t kTmdMost = 0x1E4 + 512 * 36;
}  // namespace

bool WiiTitleExport::begin(u64 title, const Bytes& tmd) {
    static u8 given[(kTmdMost + 63) & ~63] ATTRIBUTE_ALIGN(64);
    static u64 now ATTRIBUTE_ALIGN(32);
    if (tmd.size() > kTmdMost) return false;
    // The key the contents come under goes by who asks: the menu gets the console's own.
    if (ES_GetTitleID(&now) < 0 || now != kMenu) wii_identify_as_menu();
    const s32 r = ES_ExportTitleInit(title, (signed_blob*)given, tmd.size());
    if (r < 0) { report("export: begin of %08x%08x failed: %d (tmd of %u)", (unsigned)(title >> 32), (unsigned)title, (int)r, (unsigned)tmd.size()); return false; }
    title_ = title;
    begun_ = true;
    if (!std::memcmp(given, tmd.data(), tmd.size())) return true;
    report("export: the console's description of the title is not the file's");
    end();
    return false;
}

bool WiiTitleExport::open(u32 content) {
    if (!begun_) return false;
    fd_ = ES_ExportContentBegin(title_, content);
    if (fd_ < 0) report("export: content %08x cannot be opened: %d", (unsigned)content, (int)fd_);
    return fd_ >= 0;
}

bool WiiTitleExport::read(size_t len, Bytes& out) {
    static u8 buf[kChunk] ATTRIBUTE_ALIGN(64);
    if (fd_ < 0 || !len || len > kChunk) return false;
    const size_t whole = (len + 63) & ~(size_t)63;
    std::memset(buf, 0, whole);
    // libogc takes no length that is not a multiple of 32; what is past the content's end is padding.
    const s32 r = ES_ExportContentData(fd_, buf, (len + 31) & ~(size_t)31);
    if (r < 0) { report("export: reading %u failed: %d", (unsigned)len, (int)r); return false; }
    out.assign(buf, buf + whole);
    return true;
}

bool WiiTitleExport::close() {
    if (fd_ < 0) return false;
    const s32 r = ES_ExportContentEnd(fd_);
    fd_ = -1;
    return r >= 0;
}

void WiiTitleExport::end() {
    if (fd_ >= 0) close();
    if (begun_) ES_ExportTitleDone();
    begun_ = false;
}

}  // namespace mnw
