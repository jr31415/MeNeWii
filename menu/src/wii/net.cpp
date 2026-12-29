#include "net.h"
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

bool through() {
    s32 up = -EAGAIN;
    for (int i = 0; i < 100 && up == -EAGAIN; i++) { up = net_init(); if (up == -EAGAIN) usleep(100 * 1000); }
    if (up < 0) return false;
    const hostent* host = net_gethostbyname(kServer);
    if (!host || !host->h_addr_list || !host->h_addr_list[0]) return false;
    const s32 s = net_socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (s < 0) return false;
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
    return good;
}

void* test(void*) {
    const bool good = through();
    net_deinit();                                     // so that the next test reads the settings anew
    result = good ? 1 : -1;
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
    const bool started_up = WD_Init(AOSSAPScan) >= 0;
    bool good = false;
    if (started_up) {
        ScanParameters how;
        WD_SetDefaultScanParameters(&how);
        good = WD_Scan(&how, records, sizeof records) >= 0;
        WD_Deinit();
    }
    NCD_UnlockWirelessDriver(lock);
    if (good) seen = parse_scan(records, sizeof records);
    scanned = good ? 1 : -1;
    return nullptr;
}

}  // namespace

bool wii_mac_address(u8 mac[6]) {
    u8 got[6] = {};
    if (net_get_mac_address(got) < 0) return false;
    std::memcpy(mac, got, 6);
    return true;
}

void wii_start_net_test() {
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
    if (!result && diff_sec(started, gettime()) >= kGiveUp) return -1;
    return result;
}

void wii_start_scan() {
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
