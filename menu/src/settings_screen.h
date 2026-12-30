// Wii Settings: the console's own pages in the menu's browser, turned and faded as the console turns
// and fades them. Behind the pages, this is the console: what they read is its settings, a press on a field
// of theirs brings up its keyboard, and some of what they ask for brings up its pop-up window.
#pragma once
#include "ap_list.h"
#include "backups.h"
#include "dialog.h"
#include "keyboard.h"
#include "netconfig.h"
#include "parental.h"
#include "pin_window.h"
#include "riivolution.h"
#include "settings_pages.h"
#include "sysconf.h"
#include "web/browser.h"

namespace mnw {

class SettingsScreen : public web::Host {
public:
    SettingsScreen(Shared& s, int& music);            // music: the menu's, which the Sound page stops
    bool open();                                      // the first page; false: the console's files lack something
    // Instead of the settings: Riivolution's mods for this disc, to choose among. Left by Back, or by
    // "Launch", which keeps the choices on the card.
    bool open_mods(const riiv::Disc& disc);
    bool launch() const { return launch_; }
    bool step(bool input);                            // one frame; true once the player has left
    void draw(float light);                           // light: 0 black to 1 as it is
    bool hides_pointer() const;                       // the remote's camera view is up
    bool to_menu() const { return to_menu_; }         // it was left for the Wii Menu, not for Wii Options
    u64 title() const { return title_; }             // ... or for this title of the console's, to be started

    js::Value get(const std::string& name) override;
    void set(const std::string& name, const js::Value& v) override;
    bool refuses(const std::string& path) override;
    void write_back() override;
    void scroll(int way) override { way_ = way; }
    void log(const std::string& what) override;

private:
    bool start_page(std::string& archive, std::string& page);
    bool open_browser(const char* own);               // the first page, or one of MeNeWii's own; null: the first
    bool mods_page(const std::string& name, ListPage& page);
    void mod_pressed(int i);                          // an option of the page's section; -1: Launch; -2: nothing
    void read_console();
    void read_parental();
    std::map<std::string, Bytes> changes();           // what the pages have and the console's file has not
    void save();                                      // writes those to the file
    void ask_with(const std::string& message, int left, int right, int if_left, int if_right);    // a pop-up the page waits on
    void open_wiiconnect();                           // what the page of that name leads to
    void read_agreement();                            // starts the console's title that shows the user agreement
    void withdraw_agreement();
    void switch_wiiconnect();                         // on or off, and what goes with it
    void change_country();                            // with everything that has to be chosen again
    NetConfig network() const;                        // the console's connections, as its file has them now
    void save_network(const NetConfig& n);
    void start_test();                                // of the connection picked
    void step_test();
    void load_spinner();
    Connection connection() const;                    // the one picked, with what has been changed
    Connection& draft();                              // ...to be changed
    bool get_network(const std::string& name, js::Value& v) const;
    bool set_network(const std::string& name, const js::Value& v);
    int take_network(int what);                       // what was typed: the funcResult for it
    void save_parental(bool whole = false);                             // writes Parental Controls, if they may be kept
    void set_parental(const std::string& name, const js::Value& v);      // what a page sets of them
    void set_clock();                                 // writes the date or time a page has set
    int tried(int which, bool right);                 // counts a PIN (0), secret answer (1) or master key (2)
    void set_picture(bool kept);                      // the TV's picture as the pages have it, or as last confirmed
    bool list_page(const std::string& name, ListPage& page);             // one of MeNeWii's own
    void scan_backups();
    void backup_pressed(int i);                       // a row of the backups' list; -1: there are none
    void backup_toggle(int i);                        // on to the menu, or off it
    void tell(const std::string& message);            // a pop-up with nothing to choose
    void reshape();                                   // one frame of changing the TV's shape
    void camera();                                    // one frame of the sensitivity page's camera view
    void draw_camera(float light);
    void ask();                                       // brings up the keyboard for the field pressed
    void take(int what);                              // the page has the console keep what was typed
    void sound(int n);
    void apply_sound_mode();
    void input();
    void turned();                                    // notices a new page
    void show();                                      // the browser's page, if it changed, into now_
    float page_left() const, page_scale() const;      // where the page is on the screen, and how wide its pixels
    float page_x(float screen) const;                 // ... and where on the page a place on the screen is

    Shared& s_;
    int& music_;
    std::map<std::string, js::Value> values_, saved_;            // of the pages' `wii`, and as last written
    std::map<std::string, int> clock_set_;                       // parts of the date or time a page set, until written
    int holding_ = -1;                                           // whose A is still down on what it pressed
    int reshape_ = -1;                                           // frames since another picture was confirmed; -1: none
    bool new_mode_ = false;                                      // ... another resolution or rate, not another shape
    int camera_ = -1;                                            // frames since the camera view's pop-up went; -1: no view
    int done_ = -1;                                              // frames since A ended the view; -1: it has not
    Arc pages_;
    std::unique_ptr<Font> gothic_, pgothic_;
    std::unique_ptr<web::Browser> browser_;
    Tex now_, before_;                                           // the page, and the one it replaces
    u32 loads_ = 0, shown_ = 0;                                  // the browser's pages opened, and the drawing in now_
    int way_ = 0;                                                // how the next page comes: 1 from the right, -1 left, 0 fading
    int turn_ = -1;                                              // frames since a new page was asked for; -1: none coming
    int turning_ = 0;                                            // the way_ of that one
    int hold_ = 0;                                               // frames before the pointer is heeded again
    int se_ = 0;                                                 // the sound a page asked for this frame
    int pointer_ = 0;                                            // whose it is
    bool leaving_ = false;
    u64 title_ = 0;                                  // the user agreement's, once "Yes" has asked for it
    int title_wait_ = 0;                             // frames the page stays on before it is left for it
    enum Withdraw { kNotAsked, kAsked, kWithdrawn }; // "No" to the user agreement, asked again
    Withdraw withdraw_ = kNotAsked;
    Keyboard keyboard_;
    ApList ap_list_;                                             // the networks a search has found
    std::vector<Network> found_;
    bool searching_ = false;
    Dialog dialog_;
    PinWindow pin_window_;                                       // in front of what Parental Controls guards
    bool pin_said_ = false, pin_right_ = false;                  // the pop-up up now is about the PIN just given to it
    int guarded_ = 0;                                            // the request that PIN lets through
    bool country_asked_ = false;                                 // the pop-up up now is about a new country
    std::unique_ptr<Layout> spinner_;                            // the console's little dots for waiting
    Play spin_;
    bool to_menu_ = false;                                       // left for the Wii Menu itself
    enum Test { kNoTest, kRunning, kThrough, kFailed, kPassed };      // how far a connection test has got
    Test test_ = kNoTest;
    int test_frames_ = 0;
    Bytes before_test_;                                          // the file, to go back to if it fails
    std::unique_ptr<Connection> draft_;                          // being edited by hand: not saved yet
    u8 security_before_ = 0;                                     // for backing out of typing a key
    int profile_ = 0;                                            // the connection picked, of three
    bool wire_ = false;                                          // ...which is to be set up as a wired one
    bool told_ = false;                                          // the pop-up up now only says something
    int answers_[2] = {2, 1};                                    // funcResult for the pop-up's left and right buttons
    int asked_ = 0, editing_ = 0;                                // a field by its page's number: just pressed, being typed
    std::map<int, std::string> typed_;                           // what was typed into this page's fields, by number
    std::vector<Backup> backups_;                                // as last looked for
    bool scanned_ = false;
    int backup_asked_ = -1;                                      // the one the pop-up is about
    std::string pin_;                                            // a new PIN, until it has been entered again
    u8 tries_[3] = {};                                           // wrong PINs, secret answers and master keys
    Parental parental_, console_parental_;                       // as the pages have them, and as the console does
    std::map<std::string, int> page_kept_;                       // what a page asked to have back on Cancel
    int board_ = -1;                                             // whose ratings these pages show; -1: the console's own
    bool mods_shown_ = false, launch_ = false, changed_ = false;  // opened for the mods; "Launch"; a choice to be shown
    riiv::Disc disc_;
    riiv::Mods mods_;
    std::vector<std::pair<int, int>> mod_pages_;                 // each page's section and first option
};

}  // namespace mnw
