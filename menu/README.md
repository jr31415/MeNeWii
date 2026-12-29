# The menu

A replacement for the Wii Menu, to be started by Priiloader in its place. Everything it shows and plays is read, while it runs, from the Wii Menu already installed on the console. No Nintendo files are in this repository or in the built app.

**Unfinished, and only spot-checked on a real Wii.** Do not make it the autoboot on a console you rely on.

## State

| Works | Missing |
|---|---|
| Health and safety notice (checked in 4:3 only) | Updating the system from a disc |
| Four pages of channels and their icons | Forecast and News pictures that their own scripts draw |
| Opening a channel, going back, starting it | Moving channels, Data Management |
| Going on to the next or previous one with the arrows or - and + | What "Wii Menu" in the HOME Menu shows on the way back (the menu starts over without the console's loading screen) |
| HOME Menu: over every screen, with Close, "Wii Menu" and Wii Remote Settings (speaker volume, with its beep and the reconnect chime from the remote's own speaker, and rumble, saved where the console keeps them; Reconnect); compared with the real one in Dolphin (reconnecting, the speaker and the battery bars have not been tried on a real console) | |
| The remote's short buzz on pointing at a button, on and off with the rumble setting, timed as the Wii Menu's program times it (not yet felt on a real console) | |
| SD Card Menu: its button, the empty pages and the arrows, the welcome and help pages, "Nothing is inserted" and the loading box; compared with the real one in Dolphin (finding a card in the slot has not been tried on a real console) | Showing and starting the channels saved on the card |
| Disc Channel: Wii and GameCube discs, shown and started (in Dolphin only so far) | |
| Wii Settings (in part): the pages, the on-screen keyboard and number pad (a USB keyboard types into them too, not yet tried with one); nickname, date and time, sound, screen position, on a Japanese console the nickname in kana too, from a table of them, from romaji or from a kana keypad (compared with the Wii Menu in Dolphin; how some of the keypad's keys carry on past the presses tried there, and what the other fields offer, are guesses); 4:3 or 16:9, progressive scan and a PAL console's 50 or 60 Hz, applied at once behind the screen's fade (the new signal itself has not been tried on a real console); the sensor bar's sensitivity (with the camera view; on the console a new level takes hold once the remote reconnects) Parental Controls set, changed and cleared, and saved where the Wii Menu keeps them, with the PIN then asked for before Internet, WiiConnect24, Country and the other settings it guards, and before starting a channel or a Wii disc rated above the limit or not rated at all, or the News Channel when that is restricted (not yet tried on a real console; the restriction notice the console writes on the News Channel's banner does not show); for a forgotten PIN and secret answer, the confirmation number and the day's master key, with three wrong tries moving on to the next way in, worked out as the Wii Menu's program does it (not compared with the Wii Menu on screen); WiiConnect24 and its own page of switches; changing country, with the console's warning and the same settings reset; Internet: the three connections, choosing and clearing them, setting up a wired one, searching for wireless networks and picking one (only ever seen with Dolphin's one open network: a secured one, and several at once, have not been tried against a console), entering or changing a connection by hand (network name, security and password, IP address, DNS, proxy, MTU), a connection test (it asks Nintendo's test server for its page; not yet tried on a real console), and the MAC address, with a USB LAN adapter's beside it when the link is a wired one (asked of IOS as the Wii Menu asks, seen in Dolphin, which reports such a link; not tried with a real adapter); the user agreements ("Yes" starts the console's own agreement title, tried as far as its first screen: accepting there, and where the console goes afterwards, have not been tried; "No" withdraws the agreement); some other settings saved | The rest of Wii Settings: the Nintendo USB connector and AOSS (each says so), the console's error codes; the keyboard's word suggestions |
| Pointer, name tags, clock and date | |
| Music and sound effects | |
| Wii Options: the screen behind the Wii button, and the way back | |
| Message Board: the way there and back, going from day to day, the calendar the three Create Message cards, and each day's notes and envelopes read from the console; opening a memo, letter or e-mail, scrolling a long one (with the arrows, or by holding B and pulling) and going back; deleting one with the trash button, which takes it out of `cdb.vff` the same way (the file comes out byte for byte as the Wii Menu leaves it, in Dolphin); moving a note about the board with B held and then A, saved where the Wii Menu saves it; writing a memo on the on-screen or a USB keyboard and posting it to the day shown, after which the Wii Menu in Dolphin shows and opens it as its own (not yet written on a real console); Today's Play History: starting a channel or a Wii disc notes it in `play_rec.dat`, and the next start of the menu adds it to that day's white envelope, the record coming out as the Wii Menu writes it but for the time of writing (in Dolphin; the play time a game keeps up has not been seen on a real console); compared with the real one in Dolphin (picking a day in the calendar has not been compared) | The sound of a note being carried (the Wii Menu's was not heard), photos and Miis attached to a letter, replying to one, putting a Mii on a memo, the keyboard's own scroll and hide buttons and its EN and €éα keys, writing a letter, the Address Book |

With Screen Burn-in Reduction on, the picture is dimmed after five minutes in which nothing is pressed or moved, by the message to IOS that the Wii Menu sends (its program was read for this; it has not been seen on a real console, and Dolphin does not show it).

Left out on purpose: Wii System Update and Format Wii System Memory. Their buttons are gone from the third page of settings, which on a Japanese or Korean console goes with them, and after a connection test the menu does not ask about an update.

Wii Settings uses the console's own fonts, a Korean console's included. The only things written to the console's internal memory are its settings file (SYSCONF), when a setting is changed in Wii Settings or in the HOME Menu's Wii Remote Settings, the menu's own save file (`iplsave.bin`: one flag and its checksum, once the SD Card Menu's welcome has been read), the Message Board's store (`cdb.vff`: when a memo is posted, a message is deleted or moved, or something played is added to the history; new records come with their folders and the store's count of records), the play record (`play_rec.dat`: written as a channel or Wii disc is started, and removed once it is on the board), and the network settings file (`/shared2/sys/net/02/config.dat`), which changes when a connection is chosen, cleared, set up, edited by hand or passes its test, and when Parental Controls, WiiConnect24, the country or a withdrawn user agreement changes what WiiConnect24 may do. Changing the country also does what the console does: it clears the address, Parental Controls, the WiiConnect24 switches and the agreement to the user agreement. It does not edit WiiConnect24's download list, which the Wii Menu does. Back up the NAND first: what gets written has been checked closely only in Dolphin. A WEP key typed by hand is the least sure: what the Wii Menu saves for one has not been seen.

## Build

`./build.sh` needs devkitPPC, libogc and ppc-zlib, either in `$DEVKITPRO` or in `../toolchain.nosync/devkitpro`. The result is `dist/apps/menewii`.

## Install

1. Copy `dist/apps` to the root of the SD card.
2. Start **MeNeWii** from the Homebrew Channel (1.1.0 or newer).
3. To start it when the console is switched on: in Priiloader choose Load/Install File, pick MeNeWii, and set autoboot to Installed File. Holding RESET while switching on opens Priiloader again.

## On a Mac

- `./play.sh [us|eu|jp|kr] [wide] [real]` runs it in Dolphin; `wide` sets the console to 16:9, `real` runs the Wii Menu instead, to compare. It expects Dolphin and console folders in `../dolphin.nosync`, which are not part of the repository.
- `tests/capture.py` records the real menu or this one in Dolphin with scripted input. `tests/replay.cpp` draws and plays this one with the inputs of such a recording and compares the two. Recordings stay out of the repository.
- `tests/disc/make.py` builds a Wii and a GameCube test disc with nothing of Nintendo's on them, for recording what the menu does with a disc in the drive.
- Dolphin has no Priiloader, so quitting a channel started there leads to the real Wii Menu.
