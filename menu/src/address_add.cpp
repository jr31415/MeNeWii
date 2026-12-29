// The Address Book's "Register": a Wii or "Others", then the card that asks for the number or address,
// the nickname and a Mii in turn, and the friend's card saying it has been added. Watched on the console.
#include <algorithm>
#include <cstdlib>

#include "address_book.h"
#include "mail.h"

namespace mnw {

namespace {
// Each is a frame counted from the press; what it starts shows some frames after. Set so that our
// build's recording matches the menu's.
// After "Register": the dark and no arrows, the two choices, then the bar with only "Back".
constexpr int kDarkens = 1, kChoiceComes = 3, kBarLeaves = 17, kBackReturns = 34, kChoiceUp = 46;
// "Back" from the two: they shrink, then the light, the arrows and the book's own buttons come back.
constexpr int kChoiceGoes = 1, kOnlyBackGoes = 19, kLightens = 20, kArrowsBack = 31, kBookButtons = 36, kBookUp = 50;
// One of the two is pressed: "Back" goes, the two after it, and the card grows.
constexpr int kBackGoes = 1, kBackComes = 13, kTwoGo = 21, kCardGrows = 41, kCardUp = 59;
// "Back" from the card to the two.
constexpr int kCardGoes = 1, kCardBarGoes = 20, kTwoReturn = 18, kTwoBack = 33, kTwoUp = 48;
// A card that shrinks is this far along when first seen.
constexpr float kShrunk = 2;
// From one thing the card asks to another: its words fade, the bar leaves, new words and buttons come.
constexpr int kWordsFade = 2, kSwapBarGoes = 21, kSwapBarComes = 35, kOnlyBackReturns = 34, kSwapDone = 49;
// The last "OK": the card shrinks and the friend's own grows. ("Back" on that one is the reverse.)
constexpr int kAddBarGoes = 21, kFriendGrows = 17, kFriendBar = 35, kFriendUp = 49;
// Its "OK": it shrinks, and a window says the rest.
constexpr int kTellCard = 1, kTells = 17;
// ... and once that has gone, the book as it was.
constexpr int kToldBar = 1, kToldLight = 1, kToldArrows = 11, kToldUp = 29;

// The faces on the console's Miis, a list of a hundred: is there any?
bool has_miis(Nand& nand) {
    Bytes b;
    if (!nand.read("/shared2/menu/FaceLib/RFL_DB.dat", b, 4, 100 * 74) || b.size() != 100 * 74) return false;
    return std::any_of(b.begin(), b.end(), [](u8 c) { return c != 0; });
}
}  // namespace

bool AddressBook::load_add(const Arc& board) {
    try { choice_ = std::unique_ptr<Layout>(new Layout(board, "th_adress_d", s_.files.fonts)); } catch (const Error&) { return false; }
    choice_in_ = choice_->anim("th_adress_d_btn_strt", "G_btn_strt_fnsh");
    choice_out_ = choice_->anim("th_adress_d_btn_fnsh", "G_btn_strt_fnsh");
    static const char* const kOver[3] = {"th_adress_d_btn_in", "th_adress_d_btn_out", "th_adress_d_btn_psh"};
    for (int b = 0; b < 2; b++) for (int k = 0; k < 3; k++) over_[b][k] = choice_->anim(kOver[k], fmt("G_btn_%02d", b));
    static const char* const kPart[4] = {"question", "name", "msg", "mii"};
    static const char* const kGroup[4] = {"G_question_00", "G_name_00", "G_msg_00", "G_mii"};
    for (int i = 0; i < 4; i++) {
        word_in_[i] = name_->anim(std::string("th_adress_c_") + kPart[i] + "_alp_in", kGroup[i]);
        word_out_[i] = name_->anim(std::string("th_adress_c_") + kPart[i] + "_alp_out", kGroup[i]);
        if (!word_in_[i] || !word_out_[i]) return false;
    }
    if (!choice_in_ || !choice_out_) return false;
    for (const auto& b : over_) for (const Anim* a : b) if (!a) return false;
    choice_->set_text("T_btn_name_00", s_.files.text(77));
    choice_->set_text("T_btn_name_01", s_.files.text(70));
    return true;
}

// "Register", with the Internet there.
void AddressBook::start_add() {
    if (friends_.full()) { ask_.open(s_.files.text(80), s_.files.text(46)); enter(kBook); return; }
    choice_over_[0] = choice_over_[1] = false;
    enter(kRegAsk);
}

// What the card asks at this step, and what has been answered.
void AddressBook::write_step() {
    static const u16 kTitle[3] = {49, 50, 85};
    std::string value = step_ == 0 ? entry_ : step_ == 1 ? new_name_ : "";
    if (step_ == 0 && wii_ && !value.empty()) value = wii_number(std::strtoull(value.c_str(), nullptr, 10));
    name_->set_text("T_question_00", s_.files.text(step_ == 0 && !wii_ ? 63 : kTitle[step_]));
    name_->set_text("T_name_00", value);
    name_->set_text("T_msg_00", step_ == 2 || !value.empty() ? "" : s_.files.text(step_ == 1 ? 73 : wii_ ? 71 : 72));
    name_->set_text("T_mii_msg_00", s_.files.text(139));
    if (Pane* p = name_->pane("N_mii_all")) p->show(step_ == 2);
}

// What shows of the card at a step: the question, and the answer, the hint or the Mii.
void AddressBook::parts(int step, bool (&on)[4]) const {
    const bool answered = step == 0 ? !entry_.empty() : step == 1 && !new_name_.empty();
    on[0] = true;
    on[1] = answered;
    on[2] = !answered && step < 2;
    on[3] = step == 2;
}

// The step's parts, there at once.
void AddressBook::show_parts() {
    bool on[4];
    parts(step_, on);
    for (int i = 0; i < 4; i++) {
        const Anim* a = on[i] ? word_in_[i] : word_out_[i];
        word_p_[i].start(a, a->frames - 1, a->frames - 1);
    }
}

// Whether the step is answered, so that there is an "OK".
bool AddressBook::step_done() const { return step_ == 2 || (step_ == 0 ? entry_ok_ : !new_name_.empty()); }

void AddressBook::bar_now() {
    const bool ok = step_done();
    board_.words(s_.files.text(35), ok ? s_.files.text(46) : "");
    if (ok) board_.bar(4313, 4313);
    else board_.bar(4715, 4715);
}

void AddressBook::swap_to(int step) {
    to_ = step;
    enter(kRegSwap);
}

void AddressBook::type_entry() {
    Keyboard::Field f;
    if (step_ == 1) {
        f.text = new_name_;
        f.prompt = s_.files.text(350);
        f.max = 10;
    } else if (wii_) {
        f.text = entry_;
        f.max = 16;
        f.digits = f.number_groups = true;
    } else {
        f.text = entry_;
        f.prompt = s_.files.text(349);
        f.max = 99;
        f.two_lines = f.mail = true;
    }
    s_.play("WIPL_SE_DECIDE");
    keys_.open(f);
    if (keys_.active()) { typed_ = false; refused_ = FriendList::kNone; enter(kRegKeys); }
}

// The keyboard has gone with "OK": the card takes what was typed, and an address is looked at.
void AddressBook::take_entry() {
    typed_ = true;
    if (step_ == 1) new_name_ = keys_.text();
    else {
        entry_ = keys_.text();
        refused_ = entry_.empty() ? FriendList::kNone
                   : wii_ ? friends_.refuses_wii(std::strtoull(entry_.c_str(), nullptr, 10), s_.nand)
                          : friends_.refuses_mail(entry_, s_.nand);
        entry_ok_ = !entry_.empty() && refused_ == FriendList::kNone;
    }
    write_step();
    show_parts();
    bar_now();
}

void AddressBook::step_add(bool input) {
    const std::string back = s_.files.text(35), ok = s_.files.text(46);
    switch (mode_) {
    case kRegAsk:
        if (t_ == kDarkens) { darkening_[0] = 1; board_.arrows(false); }
        if (t_ == kChoiceComes) {
            for (int b = 0; b < 2; b++) { choice_btn_p_[b] = Play(); over_[b][1]->apply((float)(over_[b][1]->frames - 1)); }
            choice_p_.once(choice_in_);
            choice_shown_ = true;
        }
        if (t_ == kBarLeaves) board_.bar(4513, 4528);
        if (t_ == kBackReturns) { board_.words(back, ""); board_.bar(4700, 4715); }
        if (t_ == kChoiceUp) enter(kRegChoose);
        break;
    case kRegChoose:
        for (int b = 0; b < 2; b++) {
            const std::string bound = fmt("B_btn_%02d", b);
            auto at = [&](const Pointer& p) { return choice_->hit(bound, p.x, p.y, s_.proj); };
            const bool on = input && s_.any(at);
            if (on != choice_over_[b]) {
                choice_over_[b] = on;
                choice_btn_p_[b].once(over_[b][on ? 0 : 1]);
                if (on) s_.hover("WIPL_SE_BT_TARGETTING", at);
            }
            if (!on || !s_.pressed(kA, at)) continue;
            s_.play("WIPL_SE_DECIDE");
            choice_btn_p_[b].once(over_[b][2]);
            choice_over_[b] = false;
            wii_ = b == 0;
            step_ = 0;
            entry_.clear();
            new_name_.clear();
            entry_ok_ = false;
            enter(kRegGrow);
            break;
        }
        break;
    case kRegLeave:
        if (t_ == kChoiceGoes) choice_p_.once(choice_out_);
        if (t_ == kOnlyBackGoes) board_.bar(4200, 4213);
        if (t_ == kLightens) darkening_[0] = -1;
        if (t_ == kArrowsBack) { board_.arrows(true); choice_shown_ = false; }
        if (t_ == kBookButtons) { board_.words(back, s_.files.text(41)); board_.bar(4300, 4313); }
        if (t_ == kBookUp) enter(kBook);
        break;
    case kRegGrow:
        if (t_ == kBackGoes) board_.bar(4200, 4213);
        if (t_ == kBackComes) { board_.words(back, ""); board_.bar(4700, 4715); }
        if (t_ == kTwoGo) choice_p_.once(choice_out_);
        if (t_ == kCardGrows) {
            write_step();
            show_parts();
            name_p_.once(name_in_);
            name_shown_ = true;
            choice_shown_ = false;
        }
        if (t_ == kCardUp) enter(kRegCard);
        break;
    case kRegCard: {
        if (ask_.active()) { ask_.step(input); break; }
        auto at = [&](const Pointer& p) { return name_->hit("B_crd_edgi_00", p.x, p.y, s_.proj); };
        if (!input || !s_.pressed(kA, at)) break;
        if (step_ < 2) type_entry();
        // Picking a Mii is still to come: a console without any is told as the menu tells it.
        else if (!has_miis(s_.nand)) { s_.play("WIPL_SE_DECIDE"); ask_.open(s_.files.text(380), ok); }
        break;
    }
    case kRegKeys: {
        const bool gone = keys_.step(input);
        if (!typed_ && keys_.confirmed() && (gone || keys_.going())) take_entry();
        if (!gone) break;
        if (refused_ != FriendList::kNone) {
            const u32 why = refused_ == FriendList::kTaken ? wii_ ? 82 : 83 : !wii_ ? 446 : refused_ == FriendList::kOwn ? 86 : 84;
            ask_.open(s_.files.text(why), ok);
        }
        enter(kRegCard);
        break;
    }
    case kRegSwap: {
        bool on[4];
        if (t_ == kWordsFade) {
            parts(step_, on);
            for (int i = 0; i < 4; i++) if (on[i]) word_p_[i].once(word_out_[i]);
        }
        if (t_ == kSwapBarGoes) {
            if (step_done()) board_.bar(4513, 4528);
            else board_.bar(4200, 4213);
            step_ = to_;
            write_step();
            parts(step_, on);
            for (int i = 0; i < 4; i++) if (on[i]) word_p_[i].once(word_in_[i]);
        }
        if (t_ == (step_done() ? kSwapBarComes : kOnlyBackReturns)) {
            board_.words(back, step_done() ? ok : "");
            if (step_done()) board_.bar(4300, 4313);
            else board_.bar(4700, 4715);
        }
        if (t_ == kSwapDone) enter(kRegCard);
        break;
    }
    case kRegShrink:
        if (t_ == kCardGoes) name_p_.start(name_out_, kShrunk, (float)(name_out_->frames - 1));
        if (t_ == kCardBarGoes) {
            if (step_done()) board_.bar(4513, 4528);
            else board_.bar(4200, 4213);
        }
        if (t_ == kTwoReturn) {
            name_shown_ = false;
            for (int b = 0; b < 2; b++) { choice_btn_p_[b] = Play(); over_[b][1]->apply((float)(over_[b][1]->frames - 1)); }
            choice_p_.once(choice_in_);
            choice_shown_ = true;
        }
        if (t_ == kTwoBack) { board_.words(back, ""); board_.bar(4700, 4715); }
        if (t_ == kTwoUp) enter(kRegChoose);
        break;
    case kRegAdd:
        if (t_ == kCardGoes) name_p_.once(name_out_);
        if (t_ == kAddBarGoes) board_.bar(4513, 4528);
        if (t_ == kFriendGrows) {
            card_->set_text("T_name_00", new_name_);
            card_->set_text("T_frnd_crd_00", wii_ ? wii_number(std::strtoull(entry_.c_str(), nullptr, 10)) : entry_);
            card_->set_text("T_card_msg_00", s_.files.text(68));
            for (int i = 0; i < kButtons; i++) { button_p_[i] = Play(); button_[i][3]->apply((float)(button_[i][3]->frames - 1)); }
            msg_p_ = Play();
            msg_in_->apply((float)(msg_in_->frames - 1));
            card_p_.once(card_in_);
            card_shown_ = true;
        }
        if (t_ == kCardGoes + name_out_->frames) name_shown_ = false;
        if (t_ == kFriendBar) { board_.words(back, ok); board_.bar(4300, 4313); }
        if (t_ == kFriendUp) enter(kRegAdded);
        break;
    case kRegUndo:                                    // "Back": nothing has been written yet
        if (t_ == kCardGoes) card_p_.start(card_out_, kShrunk, (float)(card_out_->frames - 1));
        if (t_ == kSwapBarGoes) board_.bar(4513, 4528);
        if (t_ == kFriendGrows) { name_p_.once(name_in_); name_shown_ = true; }
        if (t_ == kCardGoes + card_out_->frames) card_shown_ = false;
        if (t_ == kFriendBar) { board_.words(back, ok); board_.bar(4300, 4313); }
        if (t_ == kFriendUp) enter(kRegCard);
        break;
    case kRegTold:                                    // "OK": the friend is saved now
        if (t_ == 1) {
            const int place = wii_ ? friends_.add_wii(std::strtoull(entry_.c_str(), nullptr, 10), new_name_, s_) : friends_.add_mail(entry_, new_name_, s_);
            saved_ = place >= 0;
            if (saved_ && !wii_) send_registration(s_, entry_);
        }
        if (t_ == kTellCard) card_p_.start(card_out_, kShrunk, (float)(card_out_->frames - 1));
        if (t_ == kTells) {
            board_.bar(4513, 4528);
            if (saved_) ask_.open(s_.files.text(74), ok);
        }
        if (t_ > kTells && (!saved_ || ask_.step(input) || !ask_.active())) enter(kRegDone);
        break;
    case kRegDone:
        if (t_ == kToldBar) { board_.words(back, s_.files.text(41)); board_.bar(4300, 4313); }
        if (t_ == kToldLight) darkening_[0] = -1;
        if (t_ == kToldArrows) {
            board_.arrows(true);
            card_shown_ = false;
            card_->set_text("T_card_msg_00", s_.files.text(48));   // "Erase this data?" again
            fill();
            rows_rest();
        }
        if (t_ == kToldUp) enter(kBook);
        break;
    default: break;
    }
}

}  // namespace mnw
