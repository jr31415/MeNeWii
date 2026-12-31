// What MeNeWii changes in the console's settings pages before the browser sees them. Its own entry
// goes first in the list, and every other one moves down a place; the pages that offer to update the
// console or to format its memory lose those rows. Its own pages are made from a page of the
// console's list, so they look and move like the rest.
#pragma once
#include <functional>

#include "util.h"

namespace mnw {

// A list page of MeNeWii's own.
struct ListPage {
    struct Row { std::string label, href, onclick; };  // href and onclick "" : stays; does nothing
    std::string title;
    std::vector<Row> rows;                            // four at most
    std::string left, right, back;                    // pages; no arrow where ""
};

// The page of this name: the console's, changed, or one of MeNeWii's, which `ours` describes.
// `file` reads one of the console's; `own_title` is what MeNeWii's entry in the list says. False: there is
// no such page.
bool settings_page(const std::string& path, Bytes& out, const std::function<bool(const std::string&, Bytes&)>& file, const std::string& own_title,
                   const std::function<bool(const std::string& name, ListPage& page)>& ours);

}  // namespace mnw
