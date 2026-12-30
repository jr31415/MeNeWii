// IOS's export of an installed title, for the copy a card keeps: the Wii Menu's own way, which gives
// the contents encrypted with a key of this console's. Reading only.
#pragma once
#include <ogc/es.h>

#include "../platform.h"

namespace mnw {

class WiiTitleExport : public TitleExport {
public:
    bool begin(u64 title, const Bytes& tmd) override;
    bool open(u32 content) override;
    bool read(size_t len, Bytes& out) override;
    bool close() override;
    void end() override;

private:
    u64 title_ = 0;
    s32 fd_ = -1;
    bool begun_ = false;
};

}  // namespace mnw
