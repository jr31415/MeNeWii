// The whole menu: the channels, the screens and the way from one to the other.
#pragma once
#include "back_screen.h"
#include "board_screen.h"
#include "channel_screen.h"
#include "dialog.h"
#include "keyboard.h"
#include "health.h"
#include "home_menu.h"
#include "main_screen.h"
#include "options_screen.h"
#include "sd_screen.h"
#include "settings_screen.h"

namespace mnw {

class Menu {
public:
    // health: begin with the health and safety notice, or, when something that was started has just
    // handed back, with the Wii Menu's loading screen in its place.
    explicit Menu(Shared& s, bool health = true);
    void load();                                      // the channels and screens; may run beside step() and draw()
    void step();                                      // a 60th of a second: acts on the inputs and moves everything on
    int frame();                                      // one frame of the TV: the steps its length calls for, and how many
    void draw();                                      // the picture, pointers and all
    void shut_down() { shutting_ = true; }            // the power or Reset button was pressed
    bool shut() const { return shut_ >= 22; }         // ... and the picture has faded out
    Leave leave = Leave::kNone;                       // set when the menu is done
    u64 title = 0;                                    // the channel to start, when leaving for one
    Library::Added backup{"", 0, ""};                 // ... or the disc backup
    std::unique_ptr<Sounds> sounds;
    std::vector<Slot> slots;                          // the places on screen: the menu's, or an open folder's
    std::unique_ptr<MainScreen> main;
    std::unique_ptr<ChannelScreen> channel;
private:
    enum Screen { kGrid, kOptions, kSettings, kSd, kBoard, kAway };    // the channels (and one opened over them); Wii Options; Wii Settings; the SD Card Menu; the Message Board; a title
    struct ReadDisc {                                 // what the menu has made of the disc in the drive
        DiscInfo::State state = DiscInfo::kEmpty;
        std::shared_ptr<Channel> ch;                  // a Wii game's banner
        std::shared_ptr<Picture> icon;
        std::array<u8, 16> ratings{};
        std::atomic<bool> done{false};
    };
    void watch_disc();
    void reword();                                    // the settings left the console in another language
    void refill();                                    // the channels' places, anew
    void reshape();                                   // ... or changed the TV's shape
    void watch_idle();
    void home_step();                                 // the HOME Menu is up: all else stands still
    void restart();                                   // the menu again, as after "Wii Menu" there
    void show_loading();                              // puts up the loading screen, if the console has one
    void go(Screen to, int black);                    // fades out, stays black that long, then fades in
    void draw_screen();                               // all but what lies over everything
    void grid_step(bool input);
    void note_start(const Slot& what);                // writes the play record
    void make_folder(int place);
    // Puts a folder's places on screen, in its window; cycling: reached with "+" or "-".
    void open_folder(int number, bool cycling = false);
    void next_along(int dir);                         // from a folder reached that way to what is beside it
    bool folder_window_step(bool input);              // the folder's settings and naming; true while they are up
    void unfold();                                    // the menu's own places on screen again, at once
    void rename_folder(const std::string& name);      // the open one
    void recolor_folder(int color);
    void delete_folder(int place);                    // what was in it goes back among the others

    std::vector<Slot> root_;                          // while a folder is open: the menu's places
    std::unique_ptr<GameSettings> options_of_folder_; // behind a folder's cogwheel
    std::unique_ptr<Keyboard> naming_;
    std::unique_ptr<Dialog> ask_;                     // "Create a folder here?"
    int asked_ = 0;                                   // ... about that place

    Shared& s_;
    std::shared_ptr<ReadDisc> read_;
    DiscInfo::State disc_ = DiscInfo::kEmpty;         // as last seen
    std::string disc_id_;
    std::unique_ptr<HealthScreen> health_;
    std::unique_ptr<BackScreen> back_;                // the loading screen, while it is up
    std::unique_ptr<Cursors> cursors_;
    std::unique_ptr<HomeMenu> home_;
    bool restarting_ = false;
    bool had_card_ = false, late_card_ = false;       // an SD card was seen; its record is yet to be taken up
    int card_heard_ = -1;                             // whether one was in when last listened for; -1: not asked yet
    float mail_ms_ = 60000;                           // since the inbox was last looked at
    bool arrived_ = false;                            // mail came in that the board has not been opened since
    float arrival_ms_ = 0;                            // since the envelope last pulsed for it
    bool looked_ = false, again_ = false;             // has the inbox been looked at; one more pulse, sooner
    int counted_day_ = 0;                             // the day whose messages the envelope button numbers; 0: count anew
    std::unique_ptr<OptionsScreen> options_;
    std::unique_ptr<SettingsScreen> settings_;
    std::unique_ptr<SdScreen> sd_;
    std::unique_ptr<BoardScreen> board_;
    Screen screen_ = kGrid, next_ = kGrid;
    bool switching_ = false;                          // on the way from screen_ to next_
    int wait_ = 0;                                    // frames of black still to come
    bool ready_ = false;                              // the screen being gone to has been loaded
    bool dark_ = false;                               // the black picture is up
    int language_ = 1;                                // of the menu's words
    bool wide_ = false;                               // the shape the screens were built for
    Fade fade_;
    int black_ = 0, before_ = 0;                      // frames since the notice went away; since the music began
    int music_ = 0;
    float due_ = 0;                                   // steps, and parts of one, not yet taken
    bool shutting_ = false;
    int shut_ = 0;                                    // frames of the TV since the fade of shutting down began
    float idle_ms_ = 0;                               // since anyone last touched anything
    bool dimmed_ = false;
    float rest_x_[kPads] = {}, rest_y_[kPads] = {}, rest_roll_[kPads] = {};   // where a pointer last moved from
    volatile bool loaded_ = false;
};

}  // namespace mnw
