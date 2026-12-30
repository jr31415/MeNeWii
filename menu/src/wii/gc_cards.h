// The Memory Cards in the console's GameCube slots, through libogc's card library.
#pragma once
#include <ogc/mutex.h>

#include "platform.h"

namespace mnw {

class WiiGcCards : public GcCards {
public:
    WiiGcCards();
    State open(int slot) override;
    void close() override;
    bool files(std::vector<Entry>& out, u32& free_blocks) override;
    bool read(const Entry& file, u32 off, u32 len, Bytes& out) override;
    bool create(const Entry& file, const Bytes& data) override;
    bool remove(const Entry& file) override;
    // Whether there is something in each slot; asked about twice a second, and not while a card is open.
    void poll(bool present[2]);

private:
    mutex_t lock_ = LWP_MUTEX_NULL;                   // held while a card is open
    int slot_ = -1, wait_ = 0;
    bool mounted_ = false, held_ = false;
};

}  // namespace mnw
