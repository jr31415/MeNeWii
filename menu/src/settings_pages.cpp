#include "settings_pages.h"

#include <algorithm>

namespace mnw {

namespace {
constexpr int kRows = 4;
const char* const kRowTable = "<table width=\"607\" border=\"0\" cellspacing=\"0\" cellpadding=\"0\">";
const char* const kUnderTable = "<table width=\"607\" height=\"95\"";
const char* const kRowPicture = "background=\"../../COMMON/BTN/Btn_List03.gif\"";

using File = std::function<bool(const std::string&, Bytes&)>;

std::string slot_id(int k) { return "List0" + std::to_string(k + 1); }

// An element from where its tag begins to the end of `close`; false if it is not there.
bool element(const std::string& s, const std::string& start, const char* close, size_t& a, size_t& b) {
    a = s.find(start);
    if (a == std::string::npos) return false;
    b = s.find(close, a);
    if (b == std::string::npos) return false;
    b += std::strlen(close);
    return true;
}

std::string attribute(const std::string& tag, const std::string& name) {
    const size_t a = tag.find(name + "=\"");
    if (a == std::string::npos) return "";
    const size_t from = a + name.size() + 2, to = tag.find('"', from);
    return to == std::string::npos ? "" : tag.substr(from, to - from);
}

void set_attribute(std::string& tag, const std::string& name, const std::string& value) {
    const size_t a = tag.find(" " + name + "=\"");
    if (a == std::string::npos) { tag.insert(tag.find(' '), " " + name + "=\"" + value + "\""); return; }
    const size_t from = a + name.size() + 3, to = tag.find('"', from);
    if (to != std::string::npos) tag.replace(from, to - from, value);
}

std::string escaped(const std::string& s) {
    std::string out;
    for (const char c : s)
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out += c;
    return out;
}

// The tables of the rows, in order.
std::vector<std::pair<size_t, size_t>> row_tables(const std::string& s) {
    std::vector<std::pair<size_t, size_t>> out;
    for (size_t a = s.find(kRowTable); a != std::string::npos;) {
        const size_t b = s.find("</table>", a);
        if (b == std::string::npos) break;
        out.push_back({a, b + 8});
        a = s.find(kRowTable, b);
    }
    return out;
}

// What a row says: between the tag with the button's picture and its end.
bool label_of(const std::string& table, size_t& a, size_t& b) {
    const size_t picture = table.find(kRowPicture);
    if (picture == std::string::npos) return false;
    a = table.find('>', picture);
    if (a == std::string::npos) return false;
    a++;
    b = table.find("</th>", a);
    return b != std::string::npos;
}

struct Entry { std::string href, onclick, label; };       // label: as the page has it

void entries_of(const std::string& s, std::vector<Entry>& out) {
    const auto tables = row_tables(s);
    for (int k = 0; k < kRows; k++) {
        size_t a, b;
        if (!element(s, "<a id=\"" + slot_id(k) + "\"", "</a>", a, b)) continue;
        const std::string link = s.substr(a, b - a);
        Entry e{attribute(link, "href"), attribute(link, "onclick"), ""};
        // This menu offers no system update and no formatting of the memory.
        if (link.find("setParentalDialogUpdate_index03") != std::string::npos || link.find("setParentalDialog_index03") != std::string::npos) continue;
        if (k < (int)tables.size()) {
            const std::string table = s.substr(tables[k].first, tables[k].second - tables[k].first);
            size_t from, to;
            if (label_of(table, from, to)) e.label = table.substr(from, to - from);
        }
        out.push_back(e);
    }
}

// The page `s` with these in its four places. `frame` is a page that has all four, to take what is
// missing from.
void fill(std::string& s, const std::string& frame, const std::vector<Entry>& rows) {
    // The rows' tables first, all anew from the frame's, so that a page with two rows can have four.
    const auto tables = row_tables(s), model = row_tables(frame);
    if ((int)model.size() < kRows) return;
    std::string made;
    for (int k = 0; k < kRows; k++) {
        std::string table = frame.substr(model[k].first, model[k].second - model[k].first);
        size_t a, b;
        if (label_of(table, a, b)) table.replace(a, b - a, k < (int)rows.size() ? rows[k].label : "");
        if (k >= (int)rows.size()) {
            const size_t picture = table.find(kRowPicture);
            if (picture != std::string::npos) table.erase(picture, std::strlen(kRowPicture));
        }
        made += table + "\n";
    }
    size_t from = tables.empty() ? s.find(kUnderTable) : tables.front().first;
    const size_t to = tables.empty() ? from : tables.back().second;
    if (from == std::string::npos) return;
    s.replace(from, to - from, made);
    // The buttons over them.
    for (int k = 0; k < kRows; k++) {
        const std::string start = "<a id=\"" + slot_id(k) + "\"";
        size_t a, b;
        const bool there = element(s, start, "</a>", a, b);
        if (k >= (int)rows.size()) {
            if (there) s.erase(a, b - a);
            if (element(s, "<div id=\"" + slot_id(k) + "Check\"", "</div>", a, b)) {     // and the mark laid over it
                const size_t in = s.find('>', a) + 1;
                s.erase(in, b - 6 - in);
            }
            continue;
        }
        std::string link;
        size_t x, y;
        if (there) link = s.substr(a, b - a);
        else if (element(frame, start, "</a>", x, y)) link = frame.substr(x, y - x);
        else continue;
        const size_t open = link.find('>');
        std::string tag = link.substr(0, open + 1);
        set_attribute(tag, "href", rows[k].href);
        set_attribute(tag, "onclick", rows[k].onclick);
        link.replace(0, open + 1, tag);
        if (there) s.replace(a, b - a, link);
        else s.insert(s.find(kRowTable), link + "\n");
    }
}

bool text_of(const File& file, const std::string& path, std::string& out) {
    Bytes b;
    if (!file(path, b)) return false;
    out.assign(b.begin(), b.end());
    return true;
}

// The list of settings, over three pages.
bool index_page(const std::string& folder, int n, const File& file, const std::string& own_title, std::string& out) {
    std::string pages[3];
    for (int i = 0; i < 3; i++)
        if (!text_of(file, folder + "index0" + std::to_string(i + 1) + ".html", pages[i])) return false;
    std::vector<Entry> all{{"mnw.html", "_commonSetSE(3)", escaped(own_title)}};
    for (const std::string& p : pages) entries_of(p, all);
    std::vector<Entry> rows;
    for (size_t i = (size_t)(n - 1) * kRows; i < all.size() && (int)rows.size() < kRows; i++) rows.push_back(all[i]);
    out = pages[n - 1];
    fill(out, pages[0], rows);
    return true;
}

// Takes out an element with this id, its tag being `name`, if it is there. `nested`: how many of the
// same are inside it.
void drop(std::string& s, const std::string& name, const std::string& id, int nested) {
    const size_t mark = s.find("id=\"" + id + "\"");
    if (mark == std::string::npos) return;
    const size_t a = s.rfind("<" + name, mark);
    const std::string close = "</" + name + ">";
    size_t b = mark;
    for (int i = 0; i <= nested && b != std::string::npos; i++) b = s.find(close, i ? b + 1 : b);
    if (a != std::string::npos && b != std::string::npos) s.erase(a, b + close.size() - a);
}

void retarget(std::string& s, const std::string& id, const std::string& href, const std::string& onclick) {
    const size_t a = s.find("<a id=\"" + id + "\"");
    if (a == std::string::npos) return;
    const size_t open = s.find('>', a);
    std::string tag = s.substr(a, open + 1 - a);
    set_attribute(tag, "href", href);
    if (!onclick.empty()) set_attribute(tag, "onclick", onclick);
    s.replace(a, open + 1 - a, tag);
}

bool own_page(const std::string& folder, const ListPage& page, const File& file, std::string& out) {
    std::string frame;
    // The second page of the list has both arrows.
    if (!text_of(file, folder + "index02.html", out) || !text_of(file, folder + "index01.html", frame)) return false;
    std::vector<Entry> rows;
    for (const ListPage::Row& r : page.rows)
        rows.push_back({r.href.empty() ? "javaScript:void(0)" : r.href, r.onclick.empty() ? "_commonSetSE(3)" : r.onclick, escaped(r.label)});
    fill(out, frame, rows);
    const size_t title = out.find("id=\"BnrName\">");
    if (title != std::string::npos) {
        const size_t a = title + 13, b = out.find("</div>", a);
        if (b != std::string::npos) out.replace(a, b - a, escaped(page.title));
    }
    for (const char* icon : {"Page01Icon", "Page02Icon", "Page03Icon"}) drop(out, "div", icon, 1);
    if (page.left.empty()) drop(out, "a", "Lbtn", 0);
    else retarget(out, "Lbtn", page.left, "_commonLeftScroll()");
    if (page.right.empty()) drop(out, "a", "Rbtn", 0);
    else retarget(out, "Rbtn", page.right, "_commonRightScroll()");
    retarget(out, "UnderL", page.back, "_commonSetSE(4)");
    // The console's page sets itself up in a script at its end; ours only has - and + to see to,
    // which turn the pages as the arrows do.
    const size_t script = out.rfind("<script>");
    if (script != std::string::npos) {
        const size_t end = out.find("</script>", script);
        if (end != std::string::npos) {
            std::string keys = "<script>\nfunction mnwKey()\n{\n";
            if (!page.right.empty()) keys += "if (event.keyCode == 39) { location.href = \"" + page.right + "\"; _commonRightScroll(); }\n";
            if (!page.left.empty()) keys += "if (event.keyCode == 37) { location.href = \"" + page.left + "\"; _commonLeftScroll(); }\n";
            keys += "}\nwindow.document.onkeydown = mnwKey;\n</script>";
            out.replace(script, end + 9 - script, keys);
        }
    }
    return true;
}

void replace_all(std::string& s, const std::string& what, const std::string& with) {
    for (size_t at = 0; (at = s.find(what, at)) != std::string::npos; at += with.size()) s.replace(at, what.size(), with);
}
}  // namespace

bool settings_page(const std::string& path, Bytes& out, const File& file, const std::string& own_title, const std::function<bool(const std::string&, ListPage&)>& ours) {
    const size_t slash = path.rfind('/');
    const std::string folder = path.substr(0, slash + 1), name = path.substr(slash + 1);
    std::string s;
    if (!name.compare(0, 3, "mnw") && ends_with(name, ".html")) {
        ListPage page;
        if (!ours(name, page) || !own_page(folder, page, file, s)) return false;
    } else if (name.size() == 12 && !name.compare(0, 6, "index0") && name[6] >= '1' && name[6] <= '3' && ends_with(name, ".html")) {
        if (!index_page(folder, name[6] - '0', file, own_title, s) && !text_of(file, path, s)) return false;
    } else {
        if (!file(path, out)) return false;
        // Two entries are now a page further on, and their Back buttons have to know it.
        const std::string l = lower(path);
        const bool sound = l.find("/sound/") != std::string::npos, connect = l.find("/wiiconnect24/") != std::string::npos;
        if ((sound || connect) && ends_with(l, ".html")) {
            s.assign(out.begin(), out.end());
            replace_all(s, sound ? "../index01.html" : "../index02.html", sound ? "../index02.html" : "../index03.html");
            out.assign(s.begin(), s.end());
        }
        return true;
    }
    out.assign(s.begin(), s.end());
    return true;
}

}  // namespace mnw
