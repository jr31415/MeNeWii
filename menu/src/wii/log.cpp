#include "log.h"

#include <gccore.h>
#include <ogc/mutex.h>

#include "report.h"

namespace mnw {

namespace {
mutex_t lock = LWP_MUTEX_NULL;
std::string lines;

void keep(const char* line) {
    LWP_MutexLock(lock);
    if (lines.size() < 32 * 1024) lines.append(line).append("\n");
    LWP_MutexUnlock(lock);
}
}  // namespace

void wii_log_start() {
    LWP_MutexInit(&lock, false);
    set_report_sink(keep);
}

std::string wii_log_take() {
    std::string out;
    LWP_MutexLock(lock);
    out.swap(lines);
    LWP_MutexUnlock(lock);
    return out;
}

}  // namespace mnw
