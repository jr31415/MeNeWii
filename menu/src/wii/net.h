// The console's network, as far as the Internet settings need it.
#pragma once
#include "../platform.h"

namespace mnw {

bool wii_mac_address(u8 mac[6]);
// A test of the connection that config.dat says is used: it asks Nintendo's test server for its page, as
// the Wii Menu does, on a thread of its own.
void wii_start_net_test();
int wii_poll_net_test();                              // 0 while it runs, 1 once through, -1 if it failed

}  // namespace mnw
