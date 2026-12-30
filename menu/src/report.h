#pragma once
// Lines for the log a console build keeps on the SD card (menewii/log.txt), to find out what goes
// wrong on a real console. Without somewhere to put them they are dropped.
namespace mnw {

using ReportSink = void (*)(const char* line);
void set_report_sink(ReportSink sink);
void report(const char* format, ...) __attribute__((format(printf, 1, 2)));

}  // namespace mnw
