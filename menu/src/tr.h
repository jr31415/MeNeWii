// MeNeWii's own words, in each of the console's languages. (The Wii Menu's words are read from the
// console; these are for what it has none of.)
#pragma once
#include <string>

namespace mnw {

enum class Tr {
    kSettingsTitle, kGameBackups, kWadChannels, kGameCubeGames, kHomebrew, kHealthScreen, kReturnAnimation, kShow, kSkip, kStockMenu, kAskStockMenu,
    kNoGames, kNoWads, kNoGameCube, kNoApps, kMissing, kDamaged, kHelpGames, kHelpGameCube, kHelpApps,
    kFileDamaged, kTakeOffDamaged, kTakeOffMissing, kTakeOff, kPutOn, kYes, kNo, kNoKey, kUnreadable,
    kNeedsD2x, kNotStartable, kNeedsNintendont, kNotKept,
    kPanelTitle, kLaunchPatchesButton, kLaunchPatches, kPage, kModsUnreadable, kNoPatches, kLaunch, kBack, kChoicesNotSaved,
    kCopyDiscButton, kCopyDisc, kSdCard, kUsbDrive, kCopying, kKeepDisc, kCancel, kCopied, kDiscUnreadable, kRestartForDisc, kNoWiiCopy, kNoRoom, kNotWritten,
    kNoSdCard, kNoUsbDrive, kReplaceCopy, kMinutesLeft,
    kFolder, kNewFolder, kRename, kDeleteFolder, kConfirmDelete, kEmptyFolder,
    kCount
};

// In `language`, as the console's settings number them: 0 Japanese, 1 English, 2 German, 3 French,
// 4 Spanish, 5 Italian, 6 Dutch, 7 Chinese (simplified), 8 Chinese (traditional), 9 Korean.
const char* tr(Tr what, int language);
// ... with `%d` filled in, in order.
std::string tr(Tr what, int language, int a, int b = 0);

}  // namespace mnw
