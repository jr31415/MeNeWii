// Installing a title on the console through IOS, from a card's copy of it (TitleImport).
#pragma once
#include <gccore.h>

#include "../platform.h"

namespace mnw {

class WiiTitleImport : public TitleImport {
public:
    bool begin(const Bytes& tmd) override;
    bool open(std::uint64_t title, u32 content) override;
    bool write(const u8* data, size_t len) override;
    bool close() override;
    bool commit() override;
    void end() override;

private:
    s32 es_ = -1;                                     // IOS keeps an import with the handle that began it
    s32 content_ = -1;
    bool begun_ = false;
};

}  // namespace mnw
