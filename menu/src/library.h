// The menu's own record of its channels, kept on the SD card in /menewii/menu.txt: where each one is
// on the grid, which have been erased from the menu, whether the SD Card Menu's welcome has been seen,
// and MeNeWii's own settings. Arranging and erasing change only this: the console's memory, and the Wii Menu's own record
// there, are only read. Without a card, what is changed lasts until the menu is left.
#pragma once
#include <set>

#include "titles.h"

namespace mnw {

struct Shared;

// Channels that are not installed on the console: where disc backups and added channels are to come
// in. Each has a key that begins with a name of the source's own ("wad:...") and is the same from one
// start to the next, carries its file's bytes in `data`, and is not startable unless something can
// start it.
struct ChannelSource {
    virtual ~ChannelSource() {}
    virtual std::vector<Channel> channels(Nand& console, int language) = 0;
};

class Library {
public:
    std::vector<std::shared_ptr<ChannelSource>> sources;
    // What has been added to the menu from a card or a drive (backups.h), in the order it was.
    struct Added { std::string key; int volume; std::string path; };
    const std::vector<Added>& added() const { return added_; }
    bool is_added(const std::string& key) const;
    void add(const std::string& key, int volume, const std::string& path);
    void remove(const std::string& key);
    void moved(const std::string& key, int volume, const std::string& path);      // the same one, elsewhere

    // Folders of channels: each has a place on the menu under folder_key(), and places of its own.
    struct Folder { int id = 0; std::string name; std::vector<std::string> places; int color = 0; };     // colour: an index into kFolderColors (channel_art.h)
    const std::vector<Folder>& folders() const { return folders_; }
    Folder* folder(int id);
    int add_folder(const std::string& name);          // the new one's number
    void remove_folder(int id);
    static std::string folder_key(int id) { return "folder:" + std::to_string(id); }

    void load(Shared& s);                             // reads the record, once there is a card to read it from
    bool loaded() const { return loaded_; }
    // True, once, when there is a card with no record on it yet: the grid as it first comes out is then
    // to be written there, and from then on the Wii Menu's own record is not gone by.
    bool take_fresh() { const bool f = fresh_; fresh_ = false; return f; }
    // Everything with a place on the menu: the installed channels and the sources', less those erased.
    std::vector<Channel> channels(Shared& s);
    // The key each place of the grid was last given: the record's, and until something is arranged,
    // the Wii Menu's.
    std::vector<std::string> places(Nand& console, int count) const;
    void arranged(Nand& console, const std::vector<std::string>& now);     // the grid as it is after a move
    bool erased(u64 id) const { return erased_.count(title_key(id)) != 0; }
    void erase(u64 id) { erased_.insert(title_key(id)); }     // off the menu
    void restore(u64 id) { erased_.erase(title_key(id)); }    // back on it
    bool skip_health = false, skip_return = false;    // MeNeWii's settings: what of the menu's coming up is left out
    bool welcomed() const { return welcomed_; }
    void welcome() { welcomed_ = true; }
    bool save(Shared& s) const;                       // false: there is a card and it could not be written
    void save_soon(Shared& s) const;                  // ... beside the picture

private:
    std::string text() const;
    bool parse(const Bytes& file);
    std::vector<std::string> places_;                 // empty: nothing has been arranged
    std::set<std::string> erased_;
    std::vector<Added> added_;
    std::vector<Folder> folders_;
    bool welcomed_ = false, loaded_ = false, fresh_ = false;
};

}  // namespace mnw
