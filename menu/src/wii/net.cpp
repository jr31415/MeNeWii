#include "net.h"

#include "report.h"
#include <gccore.h>
#include <network.h>
#include <ogc/lwp_watchdog.h>
extern "C" {
#include <ogc/wd.h>                               // has no guard of its own for C++
}
#include <unistd.h>
#include <cerrno>
#include <cstring>

namespace mnw {
namespace {

constexpr int kGiveUp = 60;                           // seconds, should a call never come back
const char* const kServer = "conntest.nintendowifi.net";

lwp_t thread = LWP_THREAD_NULL;
volatile int result = -1;                             // 0 while the thread is at work
u64 started = 0;

s32 ask(const char* device, s32 number, s32 in, s32 out, ioctlv* v);

// Why the network did not come up, asked of IOS as the console's own library asks: the state of the
// link, then what its network stack says is wrong with the settings (option 0x1003).
int why_down() {
    alignas(32) static u32 status[8], what[8] = {0xFFFE, 0x1003}, length[8];
    alignas(32) static s32 error[8];
    alignas(32) static ioctlv v[3];
    std::memset(status, 0, sizeof status);
    v[0] = {status, sizeof status};
    if (ask("/dev/net/ncd/manage", 7, 0, 1, v) >= 0 && !status[0]) {
        if (status[1] == 1) return -121;              // still trying to connect
        if (status[1] == 2) return -45;               // there is no link to make
    }
    std::memset(error, 0, sizeof error);
    length[0] = 4;
    v[0] = {what, 8};
    v[1] = {error, 4};
    v[2] = {length, 4};
    return ask("/dev/net/ip/top", 0x1C, 1, 2, v) >= 0 && error[0] < 0 && error[0] > -30000 ? error[0] : -1;
}

int through() {
    s32 up = -EAGAIN;
    report("net: test begins");
    const u64 from = gettime();
    for (int i = 0; i < 100 && up == -EAGAIN; i++) { up = net_init(); if (up == -EAGAIN) usleep(100 * 1000); }
    report("net: up %d after %u ms", (int)up, (unsigned)diff_msec(from, gettime()));
    if (up < 0) { const int why = why_down(); report("net: why down %d", why); return why; }
    const hostent* host = net_gethostbyname(kServer);
    if (!host || !host->h_addr_list || !host->h_addr_list[0]) { report("net: the test server's name was not found"); return -52100; }
    const s32 s = net_socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (s < 0) { report("net: no socket: %d", (int)s); return -52200; }
    sockaddr_in to;
    std::memset(&to, 0, sizeof to);
    to.sin_len = 8;
    to.sin_family = AF_INET;
    to.sin_port = htons(80);
    std::memcpy(&to.sin_addr, host->h_addr_list[0], 4);
    bool good = false;
    static const char kAsk[] = "GET / HTTP/1.0\r\nHost: conntest.nintendowifi.net\r\n\r\n";
    if (net_connect(s, (sockaddr*)&to, 8) >= 0 && net_send(s, kAsk, sizeof kAsk - 1, 0) == (s32)sizeof kAsk - 1) {
        char answer[16] = {};
        int got = 0;
        while (got < 12) { const s32 n = net_recv(s, answer + got, 12 - got, 0); if (n <= 0) break; got += n; }
        good = got == 12 && !std::memcmp(answer, "HTTP/1.", 7) && !std::memcmp(answer + 9, "200", 3);
    }
    net_close(s);
    report("net: the test server %s", good ? "answered" : "did not answer");
    return good ? 1 : -52200;
}

void* test(void*) {
    const int how = through();
    net_deinit();                                     // so that the next test reads the settings anew
    result = how;
    return nullptr;
}

lwp_t scanner = LWP_THREAD_NULL;
volatile int scanned = -1;                            // 0 while the thread is at work
std::vector<Network> seen;                            // the thread's until scanned says it is done

void* scan(void*) {
    alignas(32) static u8 records[4096];
    std::memset(records, 0, sizeof records);
    // The driver is asked for, used and given back. (libogc's WD_ScanOnce keeps it if it cannot start.)
    const s32 lock = NCD_LockWirelessDriver();
    const s32 init = WD_Init(AOSSAPScan);
    const bool started_up = init >= 0;
    report("net: scan: lock %d, start %d", (int)lock, (int)init);
    bool good = false;
    if (started_up) {
        ScanParameters how;
        WD_SetDefaultScanParameters(&how);
        const s32 r = WD_Scan(&how, records, sizeof records);
        good = r >= 0;
        report("net: scan: %d", (int)r);
        WD_Deinit();
    }
    NCD_UnlockWirelessDriver(lock);
    if (good) seen = parse_scan(records, sizeof records);
    report("net: scan found %u", (unsigned)seen.size());
    scanned = good ? 1 : -1;
    return nullptr;
}

// A USB LAN adapter's address, asked for as the Wii Menu asks: IOS's network settings say whether the
// link is a wired one (3), and the network stack then has its interface's address (option 0x1004).
lwp_t looker = LWP_THREAD_NULL;
volatile bool looked = false, lan_found = false;
u8 lan[6];

// One call with 32-byte aligned buffers to a device opened for it.
s32 ask(const char* device, s32 number, s32 in, s32 out, ioctlv* v) {
    alignas(32) static char name[32];
    std::strncpy(name, device, sizeof name - 1);
    const s32 fd = IOS_Open(name, 0);
    if (fd < 0) return fd;
    const s32 r = IOS_Ioctlv(fd, number, in, out, v);
    IOS_Close(fd);
    return r;
}

bool wired_link() {
    alignas(32) static u32 status[8];
    alignas(32) static ioctlv v[1];
    std::memset(status, 0, sizeof status);
    v[0] = {status, sizeof status};
    return ask("/dev/net/ncd/manage", 7, 0, 1, v) >= 0 && status[1] == 3;
}

void* look(void*) {
    alignas(32) static u32 what[8] = {0xFFFE, 0x1004}, length[8];
    alignas(32) static u8 got[32];
    alignas(32) static ioctlv v[3];
    bool found = false;
    if (wired_link()) {
        s32 up = -EAGAIN;                             // the interface has an address once the network is up
        for (int i = 0; i < 100 && up == -EAGAIN; i++) { up = net_init(); if (up == -EAGAIN) usleep(100 * 1000); }
        if (up >= 0) {
            length[0] = 6;
            v[0] = {what, 8};
            v[1] = {got, 6};
            v[2] = {length, 4};
            found = ask("/dev/net/ip/top", 0x1C, 1, 2, v) >= 0;
            net_deinit();
        }
    }
    if (found) std::memcpy(lan, got, 6);
    lan_found = found;
    looked = true;
    return nullptr;
}

}  // namespace

void wii_finish_look_for_lan() {
    if (looker != LWP_THREAD_NULL) LWP_JoinThread(looker, nullptr);
    looker = LWP_THREAD_NULL;
}

void wii_look_for_lan() {
    if (looker != LWP_THREAD_NULL && !looked) return;
    wii_finish_look_for_lan();
    if ((thread != LWP_THREAD_NULL && !result) || (scanner != LWP_THREAD_NULL && !scanned)) return;    // the network is in use
    looked = false;
    if (LWP_CreateThread(&looker, look, nullptr, nullptr, 32 * 1024, 40) < 0) looker = LWP_THREAD_NULL;
}

bool wii_lan_address(u8 mac[6]) {
    if (!lan_found) return false;
    std::memcpy(mac, lan, 6);
    return true;
}

bool wii_mac_address(u8 mac[6]) {
    u8 got[6] = {};
    if (net_get_mac_address(got) < 0) return false;
    std::memcpy(mac, got, 6);
    return true;
}

void wii_start_net_test() {
    wii_finish_look_for_lan();
    started = gettime();
    if (thread != LWP_THREAD_NULL) {
        if (!result) return;                          // the last one is still at it: its answer will do
        LWP_JoinThread(thread, nullptr);
        thread = LWP_THREAD_NULL;
    }
    result = 0;
    if (LWP_CreateThread(&thread, test, nullptr, nullptr, 32 * 1024, 40) < 0) { thread = LWP_THREAD_NULL; result = -1; }
}

int wii_poll_net_test() {
    if (!result && diff_sec(started, gettime()) >= kGiveUp) {
        static u64 said = 0;
        if (said != started) report("net: the test has not come back in %d seconds", kGiveUp), said = started;
        return -1;
    }
    return result;
}

void wii_start_scan() {
    wii_finish_look_for_lan();
    if (scanner != LWP_THREAD_NULL) {
        if (!scanned) return;                         // the last one is still at it: its answer will do
        LWP_JoinThread(scanner, nullptr);
        scanner = LWP_THREAD_NULL;
    }
    scanned = 0;
    seen.clear();
    if (LWP_CreateThread(&scanner, scan, nullptr, nullptr, 32 * 1024, 40) < 0) { scanner = LWP_THREAD_NULL; scanned = -1; }
}

int wii_poll_scan(std::vector<Network>& found) {
    if (scanned > 0) found = seen;
    return scanned;
}

}  // namespace mnw
