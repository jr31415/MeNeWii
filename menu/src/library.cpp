#include "library.h"

#include <algorithm>
#include <cstdlib>

#include "screen.h"

namespace mnw {

namespace {
const char* const kFile = "/menewii/menu.txt";
const char* const kSpare = "/menewii/menu.bak";       // written first: one of the two is always whole
const char* const kFirst = "MeNeWii menu 1\n";

bool write_record(Shared& s, const std::string& text) {
    if (!s.card_store || !s.open_card || !s.open_card()) return true;     // no card to keep it on
    for (const char* path : {kSpare, kFile}) {
        if (!s.card_store->create(path)) return false;
        const bool written = s.card_store->write(0, (const u8*)text.data(), text.size());
        if (!s.card_store->close() || !written) return false;
    }
    return true;
}
}  // namespace

std::string Library::text() const {
    std::string t = kFirst;
    if (welcomed_) t += "welcomed\n";
    if (skip_health) t += "skip health\n";
    if (skip_return) t += "skip return\n";
    for (const std::string& key : erased_) t += "erased " + key + "\n";
    for (const Added& a : added_) t += "add " + a.key + fmt(" %d ", a.volume) + a.path + "\n";
    for (size_t i = 0; i < places_.size(); i++)
        if (!places_[i].empty()) t += fmt("place %d ", (int)i) + places_[i] + "\n";
    return t + "end\n";
}

bool Library::parse(const Bytes& file) {
    const std::string t(file.begin(), file.end()), first = kFirst, last = "\nend\n";
    if (t.size() < first.size() + 4 || t.compare(0, first.size(), first) || t.compare(t.size() - last.size(), last.size(), last)) return false;
    places_.clear();
    erased_.clear();
    added_.clear();
    welcomed_ = skip_health = skip_return = false;
    for (size_t at = first.size(), end; (end = t.find('\n', at)) != std::string::npos; at = end + 1) {
        const std::string line = t.substr(at, end - at);
        if (line == "welcomed") welcomed_ = true;
        else if (line == "skip health") skip_health = true;
        else if (line == "skip return") skip_return = true;
        else if (!line.compare(0, 7, "erased ")) erased_.insert(line.substr(7));
        else if (!line.compare(0, 4, "add ")) {
            const size_t space = line.find(' ', 4);
            if (space == std::string::npos || space + 3 > line.size() || line[space + 2] != ' ') continue;
            add(line.substr(4, space - 4), line[space + 1] - '0', line.substr(space + 3));
        } else if (!line.compare(0, 6, "place ")) {
            char* after = nullptr;
            const long i = std::strtol(line.c_str() + 6, &after, 10);
            if (i < 0 || i >= 256 || *after != ' ') continue;
            if ((size_t)i >= places_.size()) places_.resize(i + 1);
            places_[i] = after + 1;
        }
    }
    return true;
}

bool Library::is_added(const std::string& key) const {
    return std::any_of(added_.begin(), added_.end(), [&](const Added& a) { return a.key == key; });
}

void Library::add(const std::string& key, int volume, const std::string& path) {
    remove(key);
    added_.push_back({key, volume, path});
    erased_.erase(key);
}

void Library::remove(const std::string& key) {
    added_.erase(std::remove_if(added_.begin(), added_.end(), [&](const Added& a) { return a.key == key; }), added_.end());
}

void Library::moved(const std::string& key, int volume, const std::string& path) {
    for (Added& a : added_)
        if (a.key == key) { a.volume = volume; a.path = path; }
}

void Library::load(Shared& s) {
    if (loaded_ || !s.open_card) return;
    Nand* card = s.open_card();
    if (!card) return;
    loaded_ = true;
    for (const char* path : {kFile, kSpare}) {
        Bytes b;
        if (card->read(path, b) && parse(b)) return;
    }
    fresh_ = s.card_store != nullptr;
}

std::vector<Channel> Library::channels(Shared& s) {
    std::vector<Channel> all = find_channels(s.nand, s.set.language);
    for (const auto& source : sources)
        for (Channel& c : source->channels(s.nand, s.set.language)) all.push_back(std::move(c));
    if (erased_.empty()) return all;
    // A title no longer on the console is not remembered as erased: should it come back, it shows.
    std::set<std::string> there;
    for (u64 id : list_user_channels(s.nand)) there.insert(title_key(id));
    if (!there.empty())
        for (auto k = erased_.begin(); k != erased_.end();)
            k = !k->compare(0, 6, "title:") && !there.count(*k) ? erased_.erase(k) : std::next(k);
    all.erase(std::remove_if(all.begin(), all.end(), [&](const Channel& c) { return erased_.count(c.key) != 0; }), all.end());
    return all;
}

std::vector<std::string> Library::places(Nand& console, int count) const {
    std::vector<std::string> v = places_;
    v.resize(count);
    if (!places_.empty()) return v;
    Bytes b;                                          // "RIPL", then 16 bytes for each place
    if (!console.read(kMenuRecord, b) || !View(b).tag(0, "RIPL")) return v;
    const View d(b);
    constexpr int kConsolePlaces = 48;                // the Wii Menu's four pages
    for (int i = 0; i < count && i < kConsolePlaces && 0x20 + (size_t)i * 16 <= d.n; i++) {
        const size_t o = 0x10 + i * 16;
        const int type = d.r8(o);                     // 1 the disc drive, 3 a channel
        if (type == 1) v[i] = kDiscKey;
        else if (type == 3) v[i] = title_key(d.r64(o + 8));
    }
    return v;
}

// A place left empty still remembers a channel that is not shown, so that it comes back to it.
void Library::arranged(Nand& console, const std::vector<std::string>& now) {
    const std::vector<std::string> old = places(console, (int)now.size());
    places_ = now;
    for (size_t i = 0; i < now.size(); i++)
        if (now[i].empty() && std::find(now.begin(), now.end(), old[i]) == now.end()) places_[i] = old[i];
}

bool Library::save(Shared& s) const { return write_record(s, text()); }

void Library::save_soon(Shared& s) const {
    Shared* shared = &s;
    const std::string t = text();                     // as it is now
    s.background([shared, t] { write_record(*shared, t); });
}

}  // namespace mnw
