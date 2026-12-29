#include "dom.h"

#include <cctype>

namespace mnw {
namespace web {

namespace {
std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) a++;
    while (b > a && std::isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

std::string entities(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        const size_t e = s[i] == '&' ? s.find(';', i + 1) : std::string::npos;
        if (e == std::string::npos || e - i > 8) { out += s[i]; continue; }
        const std::string n = s.substr(i + 1, e - i - 1);
        if (n == "nbsp") put_utf8(out, 0xA0);
        else if (n == "amp") out += '&';
        else if (n == "lt") out += '<';
        else if (n == "gt") out += '>';
        else if (n == "quot") out += '"';
        else if (n == "apos") out += '\'';
        else if (n == "copy") put_utf8(out, 0xA9);
        else if (n == "reg") put_utf8(out, 0xAE);
        else if (n.size() > 1 && n[0] == '#') put_utf8(out, (u32)std::strtoul(n.c_str() + (n[1] == 'x' ? 2 : 1), nullptr, n[1] == 'x' ? 16 : 10));
        else { out += s[i]; continue; }
        i = e;
    }
    return out;
}

bool is_void(const std::string& t) {
    for (const char* v : {"area", "base", "br", "col", "embed", "frame", "hr", "img", "input", "link", "meta", "param"}) if (t == v) return true;
    return false;
}

// "background-image" for the script's backgroundImage.
std::string css_name(const std::string& n) {
    std::string out;
    for (char c : n) {
        if (std::isupper((unsigned char)c)) { out += '-'; out += (char)std::tolower((unsigned char)c); }
        else out += c;
    }
    return out;
}

// element.style
struct Style : js::Obj {
    Element* e = nullptr;
    js::Value get(const std::string& name) override {
        auto f = e->style.find(css_name(name));
        return f == e->style.end() ? js::Value("") : js::Value(f->second);
    }
    void set(const std::string& name, const js::Value& v) override {
        std::string s = v.string();
        const std::string n = css_name(name);
        if (v.type == js::Value::kNumber && (n == "left" || n == "top" || n == "width" || n == "height")) s += "px";
        if (n == "background-image") s = "url(/" + e->doc->url(s, e->doc->path) + ")";     // from the page, not from a sheet
        if (e->style[n] != s) { e->style[n] = s; e->doc->changed = true; }
    }
};
}  // namespace

std::string resolve(const std::string& from, const std::string& to) {
    std::string path = to.empty() || to[0] != '/' ? from.substr(0, from.rfind('/') + 1) + to : to.substr(1);
    std::vector<std::string> parts;
    size_t a = 0;
    while (a <= path.size()) {
        size_t b = path.find('/', a);
        if (b == std::string::npos) b = path.size();
        const std::string p = path.substr(a, b - a);
        if (p == "..") { if (!parts.empty()) parts.pop_back(); }
        else if (!p.empty() && p != ".") parts.push_back(p);
        a = b + 1;
    }
    std::string out;
    for (const std::string& p : parts) out += (out.empty() ? "" : "/") + p;
    return lower(out);
}

js::Value Element::get(const std::string& name) {
    if (name == "style") {
        auto f = props.find(name);
        if (f != props.end()) return f->second;
        Style* s = doc->js.make<Style>();
        s->e = this;
        return props[name] = s;
    }
    if (name == "innerHTML") {
        std::string s;
        for (Element* k : kids) s += k->text;
        return s;
    }
    if (name == "value" && field()) return typed();
    if (name == "src" || name == "name" || name == "id" || name == "href" || name == "value" || name == "width" || name == "height") return value(name.c_str());
    const auto own = props.find(name);
    if (own != props.end()) return own->second;
    if (tag == "form") {                                              // its fields, by name
        js::Value found;
        doc->find(this, [&](Element* k) { if (k != this && (k->value("name") == name || k->id() == name)) { found = js::Value(k); return true; } return false; });
        return found;
    }
    return Obj::get(name);
}

// A text area starts out holding what stands between its tags.
std::string Element::typed() const {
    if (tag != "textarea" || has("value")) return value("value");
    std::string s;
    for (const Element* k : kids) s += k->text;
    return s;
}

void Element::set(const std::string& name, const js::Value& v) {
    if (name == "innerHTML") { doc->set_inner(this, v.string()); return; }
    if (name == "src" || name == "value" || name == "href" || name == "name") {
        const std::string s = v.string();
        if (attr[name] != s) { attr[name] = s; doc->changed = true; }
        return;
    }
    Obj::set(name, v);
}

Element* Document::make(const std::string& tag, Element* parent) {
    Element* e = js.make<Element>();
    e->tag = tag;
    e->doc = this;
    e->parent = parent;
    if (parent) parent->kids.push_back(e);
    return e;
}

// A file of the pages as text, without the mark some of them begin with.
static std::string text_of(const Bytes& b) {
    const size_t skip = b.size() >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF ? 3 : 0;
    return std::string(b.begin() + (std::ptrdiff_t)skip, b.end());
}

Document::Document(js::Interpreter& j, Load l, const std::string& p) : js(j), load(std::move(l)), path(lower(p)) {
    Bytes b;
    if (!load(path, b)) throw Error("there is no page " + path);
    root = make("#root", nullptr);
    parse(text_of(b), root);
    find(root, [&](Element* e) { if (e->tag == "body" || e->tag == "frameset") { body = e; return true; } return false; });
    if (!body) body = root;
    // Sheets and scripts, in the order the page names them.
    find(root, [&](Element* e) {
        if (e->tag == "link" && lower(e->value("rel")) == "stylesheet") {
            const std::string f = resolve(path, e->value("href"));
            Bytes s;
            if (load(f, s)) sheet(text_of(s), f, 0);
        } else if (e->tag == "style") {
            for (Element* k : e->kids) sheet(k->text, path, 0);
        } else if (e->tag == "script") {
            if (e->has("src")) {
                const std::string f = resolve(path, e->value("src"));
                Bytes s;
                if (load(f, s)) scripts.push_back({text_of(s), f});
            }
            for (Element* k : e->kids) scripts.push_back({k->text, path});
        }
        return false;
    });
}

void Document::parse(const std::string& s, Element* into) {
    Element* at = into;
    size_t i = 0;
    const size_t n = s.size();
    auto text = [&](size_t a, size_t b) {
        if (b <= a || at->tag == "#root" || at->tag == "html" || at->tag == "head" || at->tag == "frameset") return;
        make("", at)->text = entities(s.substr(a, b - a));
    };
    // Closes elements down to the nearest one of the given kinds.
    auto up_to = [&](std::initializer_list<const char*> kinds) {
        for (Element* e = at; e != into; e = e->parent)
            for (const char* k : kinds) if (e->tag == k) return e;
        return (Element*)nullptr;
    };
    while (i < n) {
        const size_t lt = s.find('<', i);
        text(i, lt == std::string::npos ? n : lt);
        if (lt == std::string::npos) break;
        if (s.compare(lt, 4, "<!--") == 0) { const size_t e = s.find("-->", lt + 4); i = e == std::string::npos ? n : e + 3; continue; }
        if (lt + 1 < n && (s[lt + 1] == '!' || s[lt + 1] == '?')) { const size_t e = s.find('>', lt); i = e == std::string::npos ? n : e + 1; continue; }
        const bool closing = lt + 1 < n && s[lt + 1] == '/';
        size_t p = lt + (closing ? 2 : 1);
        if (p >= n || !std::isalpha((unsigned char)s[p])) { text(lt, lt + 1); i = lt + 1; continue; }
        size_t q = p;
        while (q < n && (std::isalnum((unsigned char)s[q]) || s[q] == ':')) q++;
        const std::string tag = lower(s.substr(p, q - p));
        std::map<std::string, std::string> attr;
        bool self = false;
        while (q < n && s[q] != '>') {
            if (std::isspace((unsigned char)s[q])) { q++; continue; }
            if (s[q] == '/') { self = true; q++; continue; }
            size_t a = q;
            while (q < n && s[q] != '=' && s[q] != '>' && !std::isspace((unsigned char)s[q]) && !(s[q] == '/' && q + 1 < n && s[q + 1] == '>')) q++;
            if (q == a) { q++; continue; }
            const std::string key = lower(s.substr(a, q - a));
            while (q < n && std::isspace((unsigned char)s[q])) q++;
            std::string val;
            if (q < n && s[q] == '=') {
                q++;
                while (q < n && std::isspace((unsigned char)s[q])) q++;
                if (q < n && (s[q] == '"' || s[q] == '\'')) {
                    const size_t e = s.find(s[q], q + 1);
                    val = s.substr(q + 1, e == std::string::npos ? std::string::npos : e - q - 1);
                    q = e == std::string::npos ? n : e + 1;
                } else {
                    a = q;
                    while (q < n && s[q] != '>' && !std::isspace((unsigned char)s[q])) q++;
                    val = s.substr(a, q - a);
                }
            }
            attr[key] = entities(val);
        }
        i = q < n ? q + 1 : n;
        if (closing) {
            for (Element* e = at; e != into; e = e->parent) if (e->tag == tag) { at = e->parent; break; }
            continue;
        }
        // Rows and cells end where the next one begins.
        if (tag == "tr") { if (Element* e = up_to({"table", "tr"})) if (e->tag == "tr") at = e->parent; }
        else if (tag == "td" || tag == "th") { if (Element* e = up_to({"tr", "td", "th"})) if (e->tag != "tr") at = e->parent; }
        else if (tag == "p") { if (at->tag == "p") at = at->parent; }
        Element* e = make(tag, at);
        e->attr = std::move(attr);
        if (e->has("style")) declarations(e->value("style"), e->style, path);
        if (tag == "script" || tag == "style") {
            if (self) continue;
            size_t end = i;
            while ((end = s.find("</", end)) != std::string::npos && lower(s.substr(end + 2, tag.size())) != tag) end += 2;
            if (end == std::string::npos) end = n;
            const std::string body_text = s.substr(i, end - i);
            if (!trim(body_text).empty()) make("", e)->text = body_text;
            const size_t gt = s.find('>', end);
            i = gt == std::string::npos ? n : gt + 1;
            continue;
        }
        if (!self && !is_void(tag)) at = e;
    }
}

void Document::declarations(const std::string& s, std::map<std::string, std::string>& into, const std::string& file) const {
    size_t a = 0;
    while (a < s.size()) {
        size_t b = a;
        for (char quote = 0; b < s.size() && (quote || s[b] != ';'); b++) if (s[b] == '"' || s[b] == '\'') quote = quote == s[b] ? 0 : quote ? quote : s[b];
        const std::string d = s.substr(a, b - a);
        a = b + 1;
        const size_t c = d.find(':');
        if (c == std::string::npos) continue;
        const std::string name = lower(trim(d.substr(0, c)));
        std::string v = trim(d.substr(c + 1));
        if (name == "background-image" && v != "none") v = "url(/" + url(v, file) + ")";
        if (name == "margin" || name == "padding") {                             // one to four lengths: top right bottom left
            std::vector<std::string> p;
            for (size_t x = 0; x < v.size();) {
                size_t y = v.find_first_of(" \t", x);
                if (y == std::string::npos) y = v.size();
                if (y > x) p.push_back(v.substr(x, y - x));
                x = y + 1;
            }
            if (p.empty()) continue;
            const char* const kSide[] = {"-top", "-right", "-bottom", "-left"};
            for (int k = 0; k < 4; k++) into[name + kSide[k]] = p[k < (int)p.size() ? k : k == 3 && p.size() > 1 ? 1 : 0];
        } else into[name] = v;
    }
}

std::string Document::url(const std::string& v, const std::string& base) const {
    const size_t a = v.find("url(");
    if (a == std::string::npos) return "";
    const size_t b = v.rfind(')');
    std::string p = trim(v.substr(a + 4, b == std::string::npos || b < a + 4 ? std::string::npos : b - a - 4));
    if (p.size() > 1 && (p[0] == '"' || p[0] == '\'')) p = p.substr(1, p.size() - 2);
    return resolve(base, p);
}

void Document::sheet(const std::string& css, const std::string& file, int depth) {
    std::string s;
    for (size_t i = 0; i < css.size();) {             // without the comments
        if (css.compare(i, 2, "/*") == 0) { const size_t e = css.find("*/", i + 2); i = e == std::string::npos ? css.size() : e + 2; }
        else if (css.compare(i, 4, "<!--") == 0) i += 4;
        else if (css.compare(i, 3, "-->") == 0) i += 3;
        else s += css[i++];
    }
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && std::isspace((unsigned char)s[i])) i++;
        if (i >= s.size()) break;
        if (s[i] == '@') {
            const size_t e = s.find_first_of(";{", i);
            const std::string at = s.substr(i, e == std::string::npos ? std::string::npos : e - i);
            if (at.compare(0, 7, "@import") == 0 && depth < 4) {
                std::string f = at.find("url(") != std::string::npos ? url(at, file) : "";
                if (f.empty()) { const size_t q = at.find_first_of("\"'"); if (q != std::string::npos) f = resolve(file, at.substr(q + 1, at.rfind(at[q]) - q - 1)); }
                Bytes b;
                if (load(f, b)) sheet(text_of(b), f, depth + 1);
            }
            if (e != std::string::npos && s[e] == '{') { const size_t c = s.find('}', e); i = c == std::string::npos ? s.size() : c + 1; }
            else i = e == std::string::npos ? s.size() : e + 1;
            continue;
        }
        const size_t open = s.find('{', i);
        if (open == std::string::npos) break;
        const size_t close = s.find('}', open);
        const std::string selectors = s.substr(i, open - i), body_text = s.substr(open + 1, close == std::string::npos ? std::string::npos : close - open - 1);
        i = close == std::string::npos ? s.size() : close + 1;
        Rule rule;
        declarations(body_text, rule.decls, file);
        for (size_t a = 0; a <= selectors.size();) {
            size_t b = selectors.find(',', a);
            if (b == std::string::npos) b = selectors.size();
            const std::string sel = trim(selectors.substr(a, b - a));
            a = b + 1;
            if (sel.empty() || sel.find_first_of(" \t\n>[") != std::string::npos) continue;           // none of the pages nests them
            Rule r = rule;
            size_t p = 0;
            auto word = [&] { const size_t from = p; while (p < sel.size() && sel[p] != '#' && sel[p] != '.' && sel[p] != ':') p++; return sel.substr(from, p - from); };
            r.tag = lower(word());
            if (r.tag == "*") r.tag.clear();
            while (p < sel.size()) {
                const char kind = sel[p++];
                if (kind == '#') { r.id = word(); r.weight += 100; }
                else if (kind == '.') { r.cls = word(); r.weight += 10; }
                else { r.pseudo = lower(word()); r.weight += 10; }
            }
            if (!r.tag.empty()) r.weight += 1;
            r.order = order_++;
            rules.push_back(std::move(r));
        }
    }
}

void Document::find(Element* from, const std::function<bool(Element*)>& f) const {
    std::vector<Element*> stack{from};
    while (!stack.empty()) {
        Element* e = stack.back();
        stack.pop_back();
        if (f(e)) return;
        for (size_t i = e->kids.size(); i-- > 0;) stack.push_back(e->kids[i]);
    }
}

Element* Document::by_id(const std::string& id) const {
    Element* found = nullptr;
    find(root, [&](Element* e) { if (e->value("id") == id) { found = e; return true; } return false; });
    if (!found) find(root, [&](Element* e) { if (e->value("name") == id) { found = e; return true; } return false; });
    return found;
}

void Document::set_inner(Element* e, const std::string& html) {
    std::string now;
    for (Element* k : e->kids) now += k->text;
    if (now == html && e->kids.size() <= 1) return;
    e->kids.clear();
    parse(html, e);
    changed = true;
}

}  // namespace web
}  // namespace mnw
