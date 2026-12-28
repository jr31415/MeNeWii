#pragma once
#include <functional>
#include "json.h"
namespace mnw {

// Where NAND files come from: ISFS on the console, a folder on a computer.
struct Nand {
    virtual ~Nand() {}
    virtual bool read(const std::string& path, Bytes& out) = 0;
    virtual std::vector<std::string> list(const std::string& path) = 0;
};

using Log = std::function<void(const std::string&)>;

struct Record {
    std::string path, format, status, note;           // status: converted | partial | copied | raw_only | error
    size_t size;
};

class Converter {
public:
    Converter(Sink& out, Log log) : out_(out), log_(std::move(log)) {}
    // Unpacks recursively. Originals go to raw/<path>, converted files to assets/<path>.*
    void run(const std::string& path, View d, int depth = 0, const std::string& packing = "");
    std::vector<Record> records;
private:
    void u8_archive(const std::string& path, View d, int depth);
    void bres(const std::string& path, View d, int depth);
    void zip(const std::string& path, View d, int depth);
    void add(const std::string& path, const std::string& f, const char* st, size_t n, const std::string& note = "") { records.push_back({path, f, st, note, n}); }
    Sink& out_;
    Log log_;
};

struct Summary { int converted = 0, partial = 0, copied = 0, raw_only = 0, errors = 0, contents = 0, missing = 0, bad_hash = 0; std::string version; };
Summary extract_all(Nand& nand, Sink& out, bool channels, Log log);
void write_manifest(Sink& out, const Converter& c, const std::string& head, Summary& s);
std::string menu_version_name(int v);
}
