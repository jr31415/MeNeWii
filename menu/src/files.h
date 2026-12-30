// The Wii Menu's own files: layouts, fonts, texts and sounds, read from the console at run time.
#pragma once
#include "layout.h"
#include "platform.h"

namespace mnw {

class MenuFiles {
public:
    MenuFiles(Nand& n, int language);                 // throws Error if there is no usable Wii Menu
    void set_language(int language);                  // the texts, and the folder local() reads from
    Bytes face_parts();                               // RFL_Res.dat, what Miis' faces are made of; empty if not found
    bool has(const std::string& path) const;          // paths are lower case: "layout/common/chansel.ash"
    Bytes file(const std::string& path);              // unpacked
    Arc arc(const std::string& path);                 // shared while anything uses it
    Arc layout(const std::string& name) { return arc("layout/common/" + lower(name) + ".ash"); }
    Arc local(const std::string& name);               // from the language's own folder
    std::string text(u32 n) const;                    // message n in the console's language, UTF-8
    std::shared_ptr<SysFont> font(const std::string& name);
    FontSource fonts;                                 // the same, for layouts
    const char* lang() const { return lang_; }
private:
    Nand& nand_;
    std::string path_;                                // the content file that holds everything
    std::map<std::string, std::pair<u32, u32>> table_;
    std::map<std::string, std::weak_ptr<Archive>> open_;
    std::map<std::string, std::shared_ptr<SysFont>> fonts_;
    std::vector<std::string> text_;
    const char* lang_ = "eng";
};

}  // namespace mnw
