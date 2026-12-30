// The console's network, as far as the Internet settings need it.
#pragma once
#include "../netconfig.h"

namespace mnw {

bool wii_mac_address(u8 mac[6]);
// A USB LAN adapter's address: looked for on a thread of its own, then there if the link is wired.
void wii_look_for_lan();
void wii_finish_look_for_lan();
bool wii_lan_address(u8 mac[6]);
// A test of the connection that config.dat says is used: it asks Nintendo's test server for its page, as
// the Wii Menu does, on a thread of its own.
void wii_start_net_test();
// 0 while it runs, 1 once through; if it failed, how, as network_error_code() takes it.
int wii_poll_net_test();
// A search for wireless networks, also on a thread of its own.
void wii_start_scan();
int wii_poll_scan(std::vector<Network>& found);       // 0 while it runs, 1 with what it found, -1 if it could not look

}  // namespace mnw
