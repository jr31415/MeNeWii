#include "report.h"

#include <cstdarg>
#include <cstdio>

namespace mnw {

namespace {
ReportSink sink = nullptr;
}

void set_report_sink(ReportSink s) { sink = s; }

void report(const char* format, ...) {
    if (!sink) return;
    char line[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof line, format, args);
    va_end(args);
    sink(line);
}

}  // namespace mnw
