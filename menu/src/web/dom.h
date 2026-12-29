// A page as the console's pages are written: its elements, which scripts change, and its style sheets.
#pragma once
#include "js.h"

namespace mnw {
namespace web {

using Load = std::function<bool(const std::string& path, Bytes& out)>;   // a file of the pages, by its path in their archive

// "fix/us/eng/index01.html" + "../../style_sheet/List.css" -> "fix/style_sheet/list.css" (names are matched without case).
std::string resolve(const std::string& from, const std::string& to);

struct Document;

struct Element : js::Obj {
    std::string tag;                                  // "" for a piece of text
    std::string text;
    std::map<std::string, std::string> attr;          // names in lower case
    std::map<std::string, std::string> style;         // its own: the style attribute, and what scripts set
    std::vector<Element*> kids;
    Element* parent = nullptr;
    Document* doc = nullptr;

    std::string id() const { return value("id"); }
    std::string value(const char* name) const { auto f = attr.find(name); return f == attr.end() ? "" : f->second; }
    bool has(const char* name) const { return attr.count(name) != 0; }
    bool field() const { return tag == "input" || tag == "textarea"; }       // something to type in
    std::string typed() const;                        // what is in a field
    js::Value get(const std::string& name) override;
    void set(const std::string& name, const js::Value& v) override;
};

struct Rule {
    std::string tag, id, cls, pseudo;                 // of the element matched; empty: any
    int weight = 0, order = 0;
    std::map<std::string, std::string> decls;
};

struct Document {
    Document(js::Interpreter& js, Load load, const std::string& path);    // reads and parses; throws Error
    js::Interpreter& js;
    Load load;
    std::string path;
    Element* root = nullptr;                          // holds <html>
    Element* body = nullptr;                          // or the frameset
    std::vector<Rule> rules;
    struct Script { std::string source, file; };
    std::vector<Script> scripts;                      // in the order to be run
    bool changed = true;                              // the picture needs drawing again

    Element* by_id(const std::string& id_or_name) const;          // as document.all does
    void find(Element* from, const std::function<bool(Element*)>& f) const;   // every element, until f says so
    void set_inner(Element* e, const std::string& html);
    std::string url(const std::string& css_value, const std::string& base) const;    // the path in url(...), or ""

private:
    Element* make(const std::string& tag, Element* parent);
    void parse(const std::string& html, Element* into);
    void sheet(const std::string& css, const std::string& file, int depth);
    void declarations(const std::string& s, std::map<std::string, std::string>& into, const std::string& file) const;
    friend struct Element;
    int order_ = 0;
};

}  // namespace web
}  // namespace mnw
