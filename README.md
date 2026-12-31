# MeNeWii

A Wii Menu replacement that looks and behaves like the original, with extra features, such as folders, adding backups directly to the menu, and more.

<p>
  <img src="screenshots/01-menu.png" width="49%" alt="The menu, with game backups and folders">
  <img src="screenshots/02-folder.png" width="49%" alt="An open folder">
  <img src="screenshots/13-mods.png" width="49%" alt="Choosing a Riivolution mod from the Disc Channel">
  <img src="screenshots/09-copying.png" width="49%" alt="Copying a disc">
</p>

> **Warning.** MeNeWii writes to the Wii's internal memory, as the Wii Menu does (settings, the Message Board, friends and mail). A fault could damage that data, or stop the console starting properly. Make a NAND backup with BootMii first, and keep Priiloader installed: holding Reset while switching on opens it. There is no warranty; you use it at your own risk. See [when it writes](#when-menewii-writes-to-the-wiis-memory).

## Install

You need:

- **A Wii with the [Homebrew Channel](https://wii.hacks.guide/)** (1.1.0 or newer), made against Wii Menu 4.3; older versions are untried. vWii compatibility untested.
- **A NAND backup**, made with BootMii ([guide](https://wii.hacks.guide/nand-backup)). Do this first.
- **An SD card** (FAT32). It stays in the console: MeNeWii keeps its own settings on it.
- **[Priiloader](https://github.com/DacoTaco/priiloader/releases)**, if the Wii is to start into MeNeWii.
- **[Nintendont](https://github.com/FIX94/Nintendont)**, required to play GameCube games from the SD card or a USB drive (see below).
- **[d2x cIOS](https://wii.hacks.guide/cios)**, required to play game backups and Virtual Console and WiiWare `.wad` files.

Nothing has to be dumped from your Wii: MeNeWii reads the Wii Menu already on it, so leave that installed.

### 1. Put MeNeWii on the SD card

1. Download the MeNeWii zip from [Releases](https://github.com/jr31415/MeNeWii/releases) (or [build it](menu/README.md#build)) and unzip it.
2. Copy its `apps/menewii` folder into the `apps` folder on the SD card. You should end up with `apps/menewii/boot.dol`, with `meta.xml` and `icon.png` beside it.

### 2. Install Priiloader

If you do not have it yet:

1. Download Priiloader and copy its installer's folder into `apps/` on the SD card.
2. Start the installer from the Homebrew Channel and press **+** (or **A**) to install.
3. Turn the Wii off. **Hold RESET while turning it on**: Priiloader's menu should appear. This is also how you get back if anything goes wrong, so make sure it works before going on.

### 3. Start the Wii into MeNeWii

In Priiloader's menu:

1. Choose **Load/Install File**, pick **MeNeWii** in the list and press **A** to install it. (Pressing **1** only runs it once.)
2. Choose **Settings** and set, with left and right:
   - **Autoboot:** `Installed File`
   - **Return to:** `Installed File`, so that leaving a game comes back to MeNeWii
3. Choose **save settings**, then **Exit Menu**.
4. Turn the Wii off and on. It should start into MeNeWii.

**After updating MeNeWii**, copy the new files to the card and do **Load/Install File** again: Priiloader runs its own copy, kept in the console.

### Getting the normal Wii Menu back

- **Once:** Wii Settings > MeNeWii Settings > second page > **Return to stock menu**.
- **Once, if MeNeWii will not start:** hold RESET while turning the Wii on, and choose **System Menu**.
- **For good:** in Priiloader's Settings set **Autoboot** and **Return to** to `System Menu`, and save.

### GameCube games

**Nintendont must be installed to play GameCube games** from the SD card or a USB drive. It is not included.

1. Download [Nintendont](https://github.com/FIX94/Nintendont) and put it in `apps/nintendont/` on the SD card (or the USB drive), so that there is an `apps/nintendont/boot.dol`.
2. Put the games (`.iso`, `.gcm` or `.ciso`) in `games/` on a FAT32 card or drive.
3. In Wii Settings > MeNeWii Settings > GameCube Games, add them to the menu.

A GameCube disc in the drive starts without Nintendont.

## When MeNeWii writes to the Wii's memory

Most of the time it does not. Looking through channels, moving them, making folders, adding or removing games, choosing mods and copying discs write nothing to the Wii's internal memory: what MeNeWii keeps of its own is on the SD card.

It does write in these cases:

- **Starting something, or switching off.** When a game or app is started, or the Wii is turned off or restarted, the console's settings file is saved again, usually with nothing changed. The Wii Remote library does this, as in much homebrew.
- **Starting a Wii game or channel** (disc, backup or `.wad`) also adds it to the play history on the Message Board, as the real Wii Menu does. GameCube games and homebrew apps are not added.
- **New mail.** If you use WiiConnect24, messages that arrive are moved onto the Message Board.
- **Changes you make:** settings (Wii Settings and the HOME Menu's Wii Remote Settings), the Message Board (writing, sending, moving, deleting) and the Address Book.
- **Installing it.** Priiloader keeps its copy of MeNeWii in the Wii's memory.

MeNeWii does not install games or channels, and moving or removing a channel only changes a file on the SD card. A game you play still saves its own data as usual.

## What this is and what this isn't

**It is:**

- A replacement for the Wii Menu: a homebrew app that Priiloader starts in its place.
- Written from scratch to look, move and sound like the original, using the graphics, sounds and fonts of the Wii Menu already on your console.

**It is not:**

- A decompilation or recompilation of the Wii Menu. None of the menu's code is in it, though studying the real one is how it learned to behave the same (see [Credits](#credits)).
- A theme or patch for the Wii Menu. The real menu is left installed and unchanged, and is still needed.
- A custom IOS. None is included: disc backups and Virtual Console and WiiWare `.wad` files need [d2x](https://wii.hacks.guide/cios), which you install yourself.
- Able to do everything the Wii Menu does. Use the real one (see [Getting the normal Wii Menu back](#getting-the-normal-wii-menu-back)) to copy, move or erase save data, to copy or move channels, to set up the internet, or to update or format the Wii.
- A way to get games. None are included or linked to, and backups are only for games you own.
- Made or endorsed by Nintendo.

## Not tested, not guaranteed to work

Any of these may work, partly work or not work at all:

- **vWii** (on a Wii U).
- **Custom themes.** MeNeWii takes its look from the Wii Menu's files, so a themed menu may look wrong or stop it starting.
- **Wii Menu versions other than 4.3.**
- **PAL, Japanese and Korean consoles**, including 50 Hz. These have had at most emulator testing.
- **Wii Mini**, which has no SD card slot.
- **Classic Controllers and USB keyboards.**
- **Friends and mail.** Adding friends and sending and receiving messages have only been checked in an emulator, never over a network.
- **Parental Controls.**
- **Game backups that need a USB loader's game-specific patches.** MeNeWii has none.
- **Mods other than Newer Super Mario Bros. Wii.** Ocarina codes are not supported. Nor is Riivolution's separate save (`<savegame>`): a mod that relies on it uses the game's normal save instead, so back that up first. Newer is not affected, as it gives its save a name of its own.

[The menu's README](menu/README.md#state) says in detail what has been checked, and how. If you try one of these, please open an issue and say how it went.

## What is in this repository

- [`menu/`](menu/README.md): the menu itself, a homebrew app for Priiloader to start in place of the Wii Menu. In progress.
- [`extractor/`](extractor/README.md): Wii homebrew app that pulls every asset out of the console's own Wii Menu. A development tool: **you do not need it, or any dumped files, to build or use MeNeWii** (the menu shares some of its source, in `extractor/src/core`). **No Nintendo files are, or may be, committed to this repository.**

## License

The code in this repository is public domain ([the Unlicense](LICENSE)): use it, change it, learn from it and share it, with or without credit. The built app also contains libraries with their own licenses, one of them GPL, so a build is shared under the GPL: see [THIRD_PARTY.md](THIRD_PARTY.md). Nothing here gives any right to Nintendo's names or files. Wii is a trademark of Nintendo.

## Credits

No code from other projects is copied into this repository. It does stand on other people's work:

- **Libraries it is built with:** [devkitPPC and libogc](https://github.com/devkitPro) (with wiiuse and wiikeyboard) and [zlib](https://zlib.net/).
- **File formats:** the formats of the console's files (archives, compression, textures, layouts and animations, sound archives, settings and save files) were worked out over many years by the Wii homebrew community, much of it written down on [WiiBrew](https://wiibrew.org/). The readers and writers here were written for this project.
- **Message Board records:** the layout of what `cdb.vff` holds comes from [WiiBrew](https://wiibrew.org/wiki/WiiVFF), from [hbc-reborn](https://github.com/Monsterray/hbc-reborn) by Monsterray (its `docs/mboard` notes and `sdk/mboard`), [riiwind](https://github.com/DeekyJay/riiwind) by DeekyJay, [mailboxbomb](https://github.com/giantpune/mailboxbomb) by giantpune and [DailWiiLog](https://github.com/loopyoof/DailWiiLog) by loopyoof, checked against what the Wii Menu itself shows.
- **What the Wii Menu does with a memo and with what was played:** read in [wii-ipl](https://github.com/koopthekoopa/wii-ipl) by koopthekoopa and its contributors, a decompilation of the Wii Menu; none of its code is used here.
- **The Address Book's file:** the layout of the console's friend list (`nwc24fl.bin`) comes from the same [wii-ipl](https://github.com/koopthekoopa/wii-ipl) project (its `NWC24FriendList`), checked against what the Wii Menu itself writes.
- **Adding a friend:** the checks on a Wii number and on an e-mail address follow `NWC24CheckUserId` and `NWC24CheckPublicMailAddr` as [wii-ipl](https://github.com/koopthekoopa/wii-ipl) has them; the tables for undoing a Wii number's scrambling are worked out from [Dolphin](https://dolphin-emu.org/)'s `NWC24MakeUserID`, which builds one.
- **Sending a letter:** what the Wii Menu puts in WiiConnect24's outbox and in Today's Play History when a letter is sent (its `LetterWriter` and `PlayTimeLog`), and who an opened one can be answered to (its `BoardObject` and `FocusObject`), was read in [wii-ipl](https://github.com/koopthekoopa/wii-ipl), checked against what the Wii Menu itself writes.
- **Received mail:** how the Wii Menu moves WiiConnect24's inbox to the Message Board (which messages it takes, what the record holds, how a message leaves the inbox, what makes a Mii valid) comes from the same [wii-ipl](https://github.com/koopthekoopa/wii-ipl) project, checked against the Wii Menu itself.
- **Mii faces:** how a face is put together from the console's own parts (Nintendo's RVLFaceLib: the parts file, the colors, where each feature goes, the camera and the light) was read in the same [wii-ipl](https://github.com/koopthekoopa/wii-ipl) project; the renderer here was written for this project. How the window of Miis behaves (its `FaceSelect`) and what goes with a message that has one were read there too.
- **Channels on an SD card:** how the Wii Menu saves a channel to a card and lists what is there (its `NandSDWorker`) was read in the same [wii-ipl](https://github.com/koopthekoopa/wii-ipl) project, checked against the Wii Menu itself.
- **Word suggestions:** the words come from Zi Corporation's eZiText engine inside the Wii Menu program on the console, run where it lies; nothing of it is in this repository. How the menu calls it, and how its bar and language window behave (its `tiZiString`, `tiCandidateBox` and `tiPredictLang`), were read in [wii-ipl](https://github.com/koopthekoopa/wii-ipl) and in the menu's program.
- **Classic Controller:** which of its buttons the Wii Menu takes, and how its left stick moves a pointer (its `controller::Classic`), were read in [wii-ipl](https://github.com/koopthekoopa/wii-ipl) and in the menu's program; none of wii-ipl's code is used here.
- **Power and Reset:** what the Wii Menu does when they are pressed (its `ResetHandler`, and EGG's `ColorFader`) was read in [wii-ipl](https://github.com/koopthekoopa/wii-ipl); none of its code is used here.
- **Coming back to the menu:** that the Wii Menu's loading screen is built into its program, and when it is shown, was read in [wii-ipl](https://github.com/koopthekoopa/wii-ipl) (its `BackMenu` and `BS2`); that Priiloader clears the console's note of a return before it starts a program was read in [Priiloader](https://github.com/DacoTaco/priiloader)'s source, as were the word and the places in memory by which it is asked to start the console's own menu. None of either's code is used here.
- **Data Management:** which titles count as having save data or as installed channels, what their banner files hold, how blocks are counted and how the screens follow one another were read in [wii-ipl](https://github.com/koopthekoopa/wii-ipl) (its `Memory`, `SavedataEdit`, `ChannelEdit`, `NandSDWorker`, `SettingSelect` and `iplESMisc`), and checked against the Wii Menu itself.
- **Installing a channel from a card:** that the Wii Menu does it with IOS's backup import, and what it checks first, was read in [wii-ipl](https://github.com/koopthekoopa/wii-ipl) (its `NandSDWorker`); what IOS does with each request, and what it does not check, in [Dolphin](https://dolphin-emu.org/)'s ES. None of either's code is used here.
- **Signing a save:** that a program must identify itself before the console signs for it is as homebrew save managers do; the place in the running IOS that stops a program identifying itself is the one named by libruntimeiospatch (`runtimeiospatch.c`, GPL-2.0, by Joseph Jordan, damysteryman, Christopher Bratusek, DarkMatterCore, megazig and FIX94). Only those four bytes are taken from it.
- **Photos on letters:** the format of the pictures a Wii attaches (ODH) was read from the Wii Menu's own decoder, found by the names [wii-ipl](https://github.com/koopthekoopa/wii-ipl) gives its functions; the decoder here was written for this project. It decodes the way [libjpeg](https://www.ijg.org/) does (quality scaling, the fast inverse DCT, the color conversion): this software is based in part on the work of the Independent JPEG Group. E-mailed JPEG photos are read and turned into these pictures by code written for this project, sized and compressed as [wii-ipl](https://github.com/koopthekoopa/wii-ipl) and the menu's own encoder do.
- **The Forecast and News Channels' banners:** what they say when there is nothing to show, and what decides it, was read from those channels' own banner programs on the console; how the Wii Menu runs them, and how it keeps universal time, in [wii-ipl](https://github.com/koopthekoopa/wii-ipl). None of either's code is used here.
- **Connection test error codes:** how the Wii Menu numbers a failed test and picks its message was read in [wii-ipl](https://github.com/koopthekoopa/wii-ipl) and in the menu's program; none of wii-ipl's code is used here.
- **Backups:** the layouts of Wii disc images and WAD files, and where the console keeps its common key, are as the Wii homebrew community has them on [WiiBrew](https://wiibrew.org/) (among others its [OTP](https://wiibrew.org/wiki/Hardware/OTP) page); the WBFS format is that of libwbfs, by Kwiirk and others. The readers here, and the AES decryption (FIPS 197), were written for this project; none of their code is used.
- **Starting disc backups:** what [d2x-cios](https://github.com/wiidev/d2x-cios) (Waninkoko, WiiGator, oggzee, davebaol and others) is asked, how it says what it is and takes the list of where a game lies, and the order a loader does this in, were read in its source and in [USB Loader GX](https://github.com/wiidev/usbloadergx) (Cyan, Dimok and others). None of either's code is used here, and no cIOS is included.
- **Riivolution's mods:** the format of the XML files, which of them apply to a disc, how their options go together, where the choices are kept and what each kind of patch does were learned from the source of [Riivolution](https://github.com/AerialX/rawksd), by AerialX and others, so that mods behave as they do there. The patcher that applies them was written for this project; none of Riivolution's code is used.
- **The SD card while a game runs:** the requests to IOS's `/dev/sdio/slot0`, and what d2x offers in its place, are as [d2x-cios](https://github.com/wiidev/d2x-cios) (`cios-lib/sdio.c`, by Waninkoko and the d2x developers) and [libogc](https://github.com/devkitPro/libogc) make and answer them; the code here was written for this project.
- **Virtual Console and WiiWare WADs:** how [d2x-cios](https://github.com/wiidev/d2x-cios) is told to serve a folder of the card as the console's memory, what that folder holds, and how a channel is started from it were read in d2x's source and in [USB Loader GX](https://github.com/wiidev/usbloadergx). None of either's code is used here.
- **Copying discs:** how the drive is told to read any part of a disc, through its registers, is as [CleanRip](https://github.com/emukidid/cleanrip) (emu_kidid, GPL-2.0) does it, read in its source; the code here was written for this project.
- **GameCube games:** how [Nintendont](https://github.com/FIX94/Nintendont) (FIX94 and its other authors, GPL-2.0) is started with a game and its settings, where it keeps its virtual Memory Cards, and which disc images it takes (the CISO format included) were read in its source. None of its code is used here, and it is not included.
- **Drives:** the NTFS, ext and FAT readers were written for this project from the formats as publicly documented; NTFS was checked against macOS's own reading of the [Digital Corpora](https://digitalcorpora.org/) test disk `nps-2009-ntfs1`, ext against [e2fsprogs](https://e2fsprogs.sourceforge.net/).
- **Testing:** [Dolphin](https://dolphin-emu.org/).
