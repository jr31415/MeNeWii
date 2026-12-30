#include "riivolution.h"

#include <algorithm>
#include <cstdlib>
#include <map>

#include "util.h"

namespace mnw {
namespace riiv {

namespace {
const char* const kFolder = "/riivolution";
constexpr std::uint64_t kMostXml = 512 * 1024;
constexpr int kDeepest = 32;

// As much of XML as these files use: elements and their attributes.
struct Node {
    std::string tag;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<Node> children;

    const std::string* find(const char* name) const {
        for (const auto& a : attributes) if (a.first == name) return &a.second;
        return nullptr;
    }
    std::string value(const char* name) const { const std::string* v = find(name); return v ? *v : ""; }
};

bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

std::string unescaped(const std::string& s) {
    static const std::pair<const char*, char> kNamed[] = {{"amp;", '&'}, {"lt;", '<'}, {"gt;", '>'}, {"quot;", '"'}, {"apos;", '\''}};
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '&') { out += s[i]; continue; }
        const size_t end = s.find(';', i);
        if (end != std::string::npos && end - i <= 8 && s[i + 1] == '#') {
            const bool hex = s[i + 2] == 'x';
            const long c = std::strtol(s.c_str() + i + (hex ? 3 : 2), nullptr, hex ? 16 : 10);
            if (c > 0 && c < 0x110000) { put_utf8(out, (u32)c); i = end; continue; }
        }
        bool named = false;
        for (const auto& n : kNamed)
            if (!named && !s.compare(i + 1, std::strlen(n.first), n.first)) { out += n.second; i += std::strlen(n.first); named = true; }
        if (!named) out += '&';                       // left as it was typed
    }
    return out;
}

// False: the text breaks off, or its elements do not close in order.
bool parse(const std::string& s, Node& root) {
    std::vector<Node*> open{&root};
    size_t i = 0;
    auto skip_to = [&](const char* mark) {
        const size_t at = s.find(mark, i);
        if (at == std::string::npos) return false;
        i = at + std::strlen(mark);
        return true;
    };
    while ((i = s.find('<', i)) != std::string::npos) {
        if (!s.compare(i, 4, "<!--")) { if (!skip_to("-->")) return false; continue; }
        if (!s.compare(i, 9, "<![CDATA[")) { if (!skip_to("]]>")) return false; continue; }
        if (!s.compare(i, 2, "<?")) { if (!skip_to("?>")) return false; continue; }
        if (!s.compare(i, 2, "<!")) { if (!skip_to(">")) return false; continue; }
        const bool closing = !s.compare(i, 2, "</");
        i += closing ? 2 : 1;
        const size_t name = i;
        while (i < s.size() && !space(s[i]) && s[i] != '>' && s[i] != '/') i++;
        const std::string tag = s.substr(name, i - name);
        if (tag.empty()) return false;
        if (closing) {
            if (!skip_to(">") || open.size() < 2 || open.back()->tag != tag) return false;
            open.pop_back();
            continue;
        }
        Node node;
        node.tag = tag;
        bool empty = false;
        for (;;) {
            while (i < s.size() && space(s[i])) i++;
            if (i >= s.size()) return false;
            if (s[i] == '>') { i++; break; }
            if (s[i] == '/') { empty = true; i++; continue; }
            const size_t from = i;
            while (i < s.size() && !space(s[i]) && s[i] != '=' && s[i] != '>' && s[i] != '/') i++;
            const std::string key = s.substr(from, i - from);
            while (i < s.size() && space(s[i])) i++;
            if (i >= s.size() || s[i] != '=') { if (key.empty()) i++; continue; }
            i++;
            while (i < s.size() && space(s[i])) i++;
            if (i >= s.size() || (s[i] != '"' && s[i] != '\'')) return false;
            const size_t end = s.find(s[i], i + 1);
            if (end == std::string::npos) return false;
            node.attributes.push_back({key, unescaped(s.substr(i + 1, end - i - 1))});
            i = end + 1;
        }
        open.back()->children.push_back(std::move(node));
        // Only the last child of an element is ever open, so adding to its parent leaves these in place.
        if (!empty) {
            if ((int)open.size() > kDeepest) return false;
            open.push_back(&open.back()->children.back());
        }
    }
    return open.size() == 1;
}

bool read_xml(Volume& card, const std::string& path, Node& root) {
    std::uint64_t size = 0;
    Bytes data;
    if (!card.size(path, size) || !size || size > kMostXml || !card.read(path, 0, (u32)size, data)) return false;
    return parse(std::string(data.begin(), data.end()), root);
}

const Node* child(const Node& n, const char* tag) {
    for (const Node& c : n.children) if (c.tag == tag) return &c;
    return nullptr;
}

int number(const std::string& s) { return (int)std::strtol(s.c_str(), nullptr, 0); }     // decimal, or 0x...

// Whether a file's <id> lets this disc through. A file without one is for every disc.
bool meant_for(const Node& wiidisc, const Disc& disc) {
    const Node* id = child(wiidisc, "id");
    if (!id) return true;
    if (disc.id.size() < 6) return false;
    const std::string game = id->value("game"), developer = id->value("developer");
    if (!game.empty() && disc.id.compare(0, std::min<size_t>(game.size(), 6), game)) return false;
    if (!developer.empty() && disc.id.compare(4, 2, developer)) return false;
    if (id->find("disc") && number(id->value("disc")) != disc.number) return false;
    if (id->find("version") && number(id->value("version")) != disc.version) return false;
    bool regions = false, ours = false;
    for (const Node& r : id->children)
        if (r.tag == "region") {
            regions = true;
            const std::string type = r.value("type");
            ours = ours || (!type.empty() && type[0] == disc.id[3]);
        }
    return !regions || ours;
}

void params_of(const Node& n, Params& into) {
    for (const Node& c : n.children)
        if (c.tag == "param") into[c.value("name")] = c.value("value");
}

// One file's <options>: its sections, with its macros' copies made.
std::vector<Section> sections_of(const Node& options, const std::string& file) {
    std::vector<Section> out;
    for (const Node& s : options.children) {
        if (s.tag != "section") continue;
        Section section;
        section.name = s.value("name");
        section.id = s.find("id") ? s.value("id") : section.name;
        for (const Node& o : s.children) {
            if (o.tag != "option") continue;
            Option option;
            option.name = o.value("name");
            option.id = o.find("id") ? o.value("id") : section.id + option.name;
            option.file = file;
            option.chosen = number(o.value("default"));
            Params of_option;
            params_of(o, of_option);
            for (const Node& c : o.children) {
                if (c.tag != "choice") continue;
                Params of_choice = of_option;
                params_of(c, of_choice);
                std::vector<Use> uses;
                for (const Node& p : c.children) {
                    if (p.tag != "patch") continue;
                    Use use{file, p.value("id"), of_choice};
                    params_of(p, use.params);
                    uses.push_back(std::move(use));
                }
                option.choices.push_back(c.value("name"));
                option.uses.push_back(std::move(uses));
            }
            std::vector<Option> copies;
            for (const Node& m : options.children) {
                if (m.tag != "macro" || m.value("id") != option.id) continue;
                Option copy = option;
                copy.name = m.value("name");
                copy.id += copy.name;
                for (auto& uses : copy.uses)
                    for (Use& use : uses) params_of(m, use.params);
                copies.push_back(std::move(copy));
            }
            if (copies.empty()) copies.push_back(std::move(option));
            for (Option& made : copies) section.options.push_back(std::move(made));
        }
        out.push_back(std::move(section));
    }
    return out;
}

// A path under a folder, or from the card's root if it says so; "." and ".." worked out.
std::string under(const std::string& base, const std::string& path) {
    const std::string whole = !path.empty() && path[0] == '/' ? path : base + "/" + path;
    std::vector<std::string> parts;
    for (size_t i = 0; i <= whole.size();) {
        size_t end = whole.find('/', i);
        if (end == std::string::npos) end = whole.size();
        const std::string part = whole.substr(i, end - i);
        i = end + 1;
        if (part == "..") { if (!parts.empty()) parts.pop_back(); }
        else if (!part.empty() && part != ".") parts.push_back(part);
    }
    std::string out;
    for (const std::string& part : parts) out += "/" + part;
    return out;
}

bool flag(const Node& n, const char* name, bool otherwise) {
    const std::string* v = n.find(name);
    return v ? *v == "true" || *v == "yes" || *v == "1" : otherwise;
}
u32 amount(const Node& n, const char* name) { return (u32)std::strtoul(n.value(name).c_str(), nullptr, 0); }

Bytes hex(const std::string& s) {
    Bytes out;
    size_t i = s.compare(0, 2, "0x") && s.compare(0, 2, "0X") ? 0 : 2;
    auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
    for (; i + 1 < s.size(); i += 2) {
        const int high = digit(s[i]), low = digit(s[i + 1]);
        if (high < 0 || low < 0) break;
        out.push_back((u8)(high << 4 | low));
    }
    return out;
}

Patch patch_of(const Node& p, const std::string& base) {
    Patch patch;
    patch.root = p.find("root") ? under(base, p.value("root")) : base;
    for (const Node& c : p.children) {
        if (c.tag == "file") {
            FileChange f;
            f.disc = c.value("disc");
            f.external = c.value("external");
            f.resize = flag(c, "resize", true);
            f.create = flag(c, "create", false);
            f.offset = amount(c, "offset");
            f.file_offset = amount(c, "fileoffset");
            f.length = amount(c, "length");
            patch.files.push_back(std::move(f));
        } else if (c.tag == "folder") {
            FolderChange f;
            f.disc = c.value("disc");
            f.external = c.value("external");
            f.resize = flag(c, "resize", true);
            f.create = flag(c, "create", false);
            f.recursive = flag(c, "recursive", true);
            f.length = amount(c, "length");
            patch.folders.push_back(std::move(f));
        } else if (c.tag == "memory") {
            MemoryChange m;
            m.address = amount(c, "offset");
            m.align = amount(c, "align");
            m.search = flag(c, "search", false);
            m.ocarina = flag(c, "ocarina", false);
            m.value_file = c.value("valuefile");
            m.value = hex(c.value("value"));
            m.original = hex(c.value("original"));
            patch.memory.push_back(std::move(m));
        } else if (c.tag == "savegame") patch.saves = true;
    }
    return patch;
}

// Sections of one name are one, and so are options of one id: the later file's choices come after,
// and the first one's default stays.
void merge(std::vector<Section>& into, std::vector<Section> more) {
    for (Section& s : more) {
        auto section = std::find_if(into.begin(), into.end(), [&](const Section& o) { return o.id == s.id; });
        if (section == into.end()) { into.push_back({s.id, s.name, {}}); section = into.end() - 1; }
        for (Option& o : s.options) {
            const auto option = std::find_if(section->options.begin(), section->options.end(), [&](const Option& p) { return p.id == o.id; });
            if (option == section->options.end()) section->options.push_back(std::move(o));
            else {
                option->choices.insert(option->choices.end(), o.choices.begin(), o.choices.end());
                option->uses.insert(option->uses.end(), o.uses.begin(), o.uses.end());
            }
        }
    }
}

std::string config_path(const Disc& disc) { return "/riivolution/config/" + disc.id.substr(0, 4) + ".xml"; }

bool put(CardStore& card, const std::string& path, const std::string& text) {
    if (!card.create(path)) return false;
    const bool written = card.write(0, (const u8*)text.data(), text.size());
    return card.close() && written;
}

std::string escaped(const std::string& s) {
    std::string out;
    for (const char c : s)
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else out += c;
    return out;
}
}  // namespace

Mods read(Volume& card, const Disc& disc) {
    Mods mods;
    for (const Volume::Entry& e : card.entries(kFolder)) {
        if (e.folder || e.name.empty() || e.name[0] == '.' || !ends_with(lower(e.name), ".xml")) continue;
        Node root;
        if (!read_xml(card, std::string(kFolder) + "/" + e.name, root)) { mods.unread++; continue; }
        const Node* wiidisc = child(root, "wiidisc");
        if (!wiidisc || (wiidisc->find("version") && number(wiidisc->value("version")) != 1) || !meant_for(*wiidisc, disc)) continue;
        const std::string base = wiidisc->find("root") ? under(kFolder, wiidisc->value("root")) : kFolder;
        for (const Node& c : wiidisc->children)
            if (c.tag == "options") merge(mods.sections, sections_of(c, e.name));
            else if (c.tag == "patch") mods.patches[e.name][c.value("id")] = patch_of(c, base);
    }
    mods.sections.erase(std::remove_if(mods.sections.begin(), mods.sections.end(), [](const Section& s) { return s.options.empty(); }), mods.sections.end());

    Node kept;
    const Node* config = disc.id.size() >= 4 && read_xml(card, config_path(disc), kept) ? child(kept, "riivolution") : nullptr;
    for (Section& s : mods.sections)
        for (Option& o : s.options) {
            if (config)
                for (const Node& c : config->children)
                    if (c.tag == "option" && c.value("id") == o.id) {
                        const int n = number(c.value("default"));
                        if (n >= 0 && n <= (int)o.choices.size()) o.chosen = n;
                    }
            if (o.chosen < 0 || o.chosen > (int)o.choices.size()) o.chosen = 0;
        }
    return mods;
}

bool save(CardStore& card, const Disc& disc, const Mods& mods) {
    if (disc.id.size() < 4) return false;
    std::string xml = "<riivolution version=\"2\">\n";
    for (const Section& s : mods.sections)
        for (const Option& o : s.options) xml += "\t<option id=\"" + escaped(o.id) + "\" default=\"" + std::to_string(o.chosen) + "\"/>\n";
    xml += "</riivolution>\n";
    return put(card, config_path(disc), xml);
}

namespace {

constexpr int kDeepestFolder = 16;
constexpr int kMostFiles = 20000;

std::string filled(const std::string& s, const Params& params) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        if (!s.compare(i, 2, "{$")) {
            const size_t end = s.find('}', i);
            if (end != std::string::npos) {
                const auto found = params.find(s.substr(i + 2, end - i - 2));
                if (found != params.end()) out += found->second;
                i = end + 1;
                continue;
            }
        }
        out += s[i++];
    }
    return out;
}

void add32(Bytes& to, u32 v) {
    u8 b[4];
    patch::set32(b, v);
    to.insert(to.end(), b, b + 4);
}
void pad(Bytes& to) { while (to.size() % 4) to.push_back(0); }

struct Builder {
    Volume& card;
    const Sectors& sectors;
    Plan& out;
    Bytes files, memory;

    void file(const std::string& disc, const std::string& path, bool resize, bool create, u32 offset, u32 file_offset, u32 length) {
        std::uint64_t size = 0;
        std::vector<patch::Run> runs;
        if (out.files >= kMostFiles) { out.problem = "The mods change too many files."; return; }
        if (!card.size(path, size)) { out.missing++; return; }
        if (size > 0xF0000000u || (size && !sectors(path, runs))) { out.problem = "A mod's file could not be followed on the SD card: " + path; return; }
        if (!length) length = size > file_offset ? (u32)size - file_offset : 0;
        add32(files, 32 + (u32)runs.size() * 8 + ((u32)(disc.size() + 3) & ~3u));
        add32(files, (resize ? patch::kResize : 0) | (create ? patch::kCreate : 0));
        add32(files, offset);
        add32(files, length);
        add32(files, file_offset);
        add32(files, (u32)size);
        add32(files, (u32)runs.size());
        add32(files, (u32)disc.size());
        for (const patch::Run& r : runs) { add32(files, r.sector); add32(files, r.count); }
        files.insert(files.end(), disc.begin(), disc.end());
        pad(files);
        out.files++;
    }

    // Every file of a folder of the card, over the disc's folder of the same shape, or (no disc
    // folder) over whichever file has its name.
    void folder(const FolderChange& f, const std::string& disc, const std::string& from, int depth) {
        for (const Volume::Entry& e : card.entries(from)) {
            if (e.name.empty() || e.name[0] == '.') continue;
            const std::string to = disc.empty() ? "" : disc + (disc.back() == '/' ? "" : "/") + e.name;
            if (e.folder) {
                if (f.recursive && depth < kDeepestFolder) folder(f, to, from + "/" + e.name, depth + 1);
            } else file(to.empty() ? e.name : to, from + "/" + e.name, f.resize, f.create, 0, 0, f.length);
            if (!out.problem.empty()) return;
        }
    }

    void use(const Patch& p, const Params& params) {
        out.saves = out.saves || p.saves;
        auto on_card = [&](const std::string& external) { return under(p.root, filled(external, params)); };
        for (const FileChange& f : p.files)
            file(filled(f.disc, params), on_card(f.external), f.resize, f.create, f.offset, f.file_offset, f.length);
        for (const FolderChange& f : p.folders) {
            std::string disc = filled(f.disc, params);
            if (!disc.empty() && disc[0] != '/') disc = "/" + disc;
            folder(f, disc, on_card(f.external), 0);
        }
        for (const MemoryChange& m : p.memory) {
            if (m.ocarina) { out.codes = true; continue; }
            Bytes value = m.value;
            if (!m.value_file.empty()) {
                const std::string path = on_card(m.value_file);
                std::uint64_t size = 0;
                if (!card.size(path, size) || !size || size > 0x10000 || !card.read(path, 0, (u32)size, value)) { out.missing++; continue; }
            }
            if (value.empty() || (m.search ? m.original.empty() : !m.address)) continue;
            add32(memory, 24 + (u32)((value.size() + m.original.size() + 3) & ~3u));
            add32(memory, m.search ? patch::kSearch : 0);
            add32(memory, m.address);
            add32(memory, m.align);
            add32(memory, (u32)value.size());
            add32(memory, (u32)m.original.size());
            memory.insert(memory.end(), value.begin(), value.end());
            memory.insert(memory.end(), m.original.begin(), m.original.end());
            pad(memory);
            out.memory++;
        }
    }
};

}  // namespace

Plan plan(Volume& card, const Sectors& sectors, const Disc& disc, const Mods& mods, const std::string& console) {
    Plan out;
    if (disc.id.size() < 6) return out;
    Builder build{card, sectors, out, {}, {}};
    bool chosen = false;
    for (const Section& s : mods.sections)
        for (const Option& o : s.options) {
            if (o.chosen < 1 || o.chosen > (int)o.uses.size()) continue;
            for (const Use& use : o.uses[o.chosen - 1]) {
                const auto file = mods.patches.find(use.file);
                if (file == mods.patches.end()) continue;
                const auto found = file->second.find(use.patch);
                if (found == file->second.end()) continue;
                chosen = true;
                Params params = use.params;
                params["__gameid"] = disc.id.substr(0, 3);
                params["__region"] = disc.id.substr(3, 1);
                params["__maker"] = disc.id.substr(4, 2);
                params["__ngid"] = console;
                build.use(found->second, params);
                if (!out.problem.empty()) return out;
            }
        }
    if (!out.files && !out.memory) {
        if (chosen) out.problem = out.codes ? "These mods need code injection, which MeNeWii cannot do." : "None of the chosen mods' files are on the SD card.";
        return out;
    }
    const size_t length = 16 + build.files.size() + build.memory.size();
    if (length > patch::kOrderMost) { out.problem = "The mods change too many files."; return out; }
    add32(out.order, patch::kOrderMagic);
    add32(out.order, (u32)length);
    add32(out.order, (u32)out.files);
    add32(out.order, (u32)out.memory);
    out.order.insert(out.order.end(), build.files.begin(), build.files.end());
    out.order.insert(out.order.end(), build.memory.begin(), build.memory.end());
    return out;
}

}  // namespace riiv
}  // namespace mnw
