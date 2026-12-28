// Desktop front-end for the same core, used for development and tests only.
#include <dirent.h>
#include <sys/stat.h>

#include <cstdlib>

#include "../core/convert.h"

using namespace mnw;

static bool slurp(const std::string& p, Bytes& b) {
    struct stat st;
    if (stat(p.c_str(), &st) || !S_ISREG(st.st_mode)) return false;
    FILE* f = std::fopen(p.c_str(), "rb");
    if (!f) return false;
    b.resize((size_t)st.st_size);
    size_t n = b.empty() ? 0 : std::fread(b.data(), 1, b.size(), f);
    std::fclose(f);
    return n == b.size();
}

struct DirNand : Nand {
    std::string root;
    bool read(const std::string& p, Bytes& b) override { return slurp(root + p, b); }
    std::vector<std::string> list(const std::string& p) override {
        std::vector<std::string> v;
        if (DIR* d = opendir((root + p).c_str())) {
            while (dirent* e = readdir(d)) if (e->d_name[0] != '.') v.push_back(e->d_name);
            closedir(d);
        }
        return v;
    }
};

int main(int argc, char** argv) {
    if (argc < 4 || (std::string(argv[1]) != "nand" && std::string(argv[1]) != "file")) {
        std::fprintf(stderr, "usage: %s nand <nand folder> <out>\n       %s file <input> <out>\n", argv[0], argv[0]);
        return 2;
    }
    auto log = [](const std::string& s) { std::printf("%s\n", s.c_str()); };
    try {
        Sink out(argv[3]);
        Summary s;
        if (std::string(argv[1]) == "nand") {
            DirNand n;
            n.root = argv[2];
            s = extract_all(n, out, true, log);
        } else {
            Bytes b;
            if (!slurp(argv[2], b)) throw Error(std::string("cannot read ") + argv[2]);
            Converter c(out, log);
            std::string name = argv[2];
            c.run(safe_name(name.substr(name.rfind('/') + 1)), View(b));
            write_manifest(out, c, "", s);
        }
        std::printf("converted %d, partial %d, copied %d, raw only %d, errors %d, files written %zu\n", s.converted, s.partial, s.copied, s.raw_only, s.errors, out.files);
        return s.errors || s.missing ? 1 : 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
