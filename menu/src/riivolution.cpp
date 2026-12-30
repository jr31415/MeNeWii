#include "riivolution.h"

#include <algorithm>
#include <cstdlib>
#include <map>

#include "util.h"

namespace mnw {
namespace riiv {

namespace {
const char* const kFolder = "/riivolution";           // where RiftWii looks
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
            option.chosen = number(o.value("default"));
            for (const Node& c : o.children)
                if (c.tag == "choice") option.choices.push_back(c.value("name"));
            std::vector<Option> copies;
            for (const Node& m : options.children) {
                if (m.tag != "macro" || m.value("id") != option.id) continue;
                Option copy = option;
                copy.name = m.value("name");
                copy.id += copy.name;
                copies.push_back(std::move(copy));
            }
            if (copies.empty()) copies.push_back(std::move(option));
            for (Option& made : copies) {
                made.parts = {{file, section.name, made.name, made.choices.size()}};
                section.options.push_back(std::move(made));
            }
        }
        out.push_back(std::move(section));
    }
    return out;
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
                option->parts.insert(option->parts.end(), o.parts.begin(), o.parts.end());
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

// A field of RiftWii's file: tabs and ends of lines are what part them.
std::string field(std::string s) {
    for (char& c : s) if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    return s;
}

// RiftWii's: a line for each file that has options, on or off, and one for each option in it with the
// name of its choice, or nothing.
std::string rift_choices(const Mods& mods) {
    std::map<std::string, bool> on;
    std::string lines;
    for (const Section& s : mods.sections)
        for (const Option& o : s.options) {
            size_t from = 1;                              // the number of this part's first choice
            for (const Part& p : o.parts) {
                const bool here = o.chosen >= (int)from && o.chosen < (int)(from + p.choices);
                on[p.file] = on[p.file] || here;
                lines += field(p.file) + "\t" + field(p.section) + "/" + field(p.option) + "\t" + (here ? field(o.choices[o.chosen - 1]) : "") + "\n";
                from += p.choices;
            }
        }
    std::string files;
    for (const auto& f : on) files += field(f.first) + "\t" + (f.second ? "on" : "off") + "\n";
    return files + lines;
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
        for (const Node& options : wiidisc->children)
            if (options.tag == "options") merge(mods.sections, sections_of(options, e.name));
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
    return put(card, config_path(disc), xml) && put(card, std::string("/riftwii/choices/") + kRiftChoices, rift_choices(mods));
}

}  // namespace riiv
}  // namespace mnw
