// The Forecast and News Channels' banners, when there is nothing to show: each says why, in words
// its own layout holds. On the console a program of the channel decides which; what it looks at,
// and in what order, was read from those programs. The weather and the headlines themselves are
// drawn by those programs, and are not drawn here: the banner is left as it is.
#pragma once
#include <string>

#include "layout.h"
#include "platform.h"

namespace mnw {

// Which of the banner's texts ("textT0", ...) applies, or -1: another channel, or there is something
// to show. minutes: universal time, since 2000.
int channel_notice(Nand& nand, u64 title, int language, u32 minutes);
// Puts it on the channel's banner, to fade in as the banner begins.
void show_notice(Picture& banner, u64 title, int text);

}  // namespace mnw
