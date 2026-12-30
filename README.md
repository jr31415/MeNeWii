# MeNeWii

A Wii Menu replacement that looks and behaves like the original, with extra features.

- [`menu/`](menu/README.md): the menu itself, a homebrew app for Priiloader to start in place of the Wii Menu. In progress.
- [`extractor/`](extractor/README.md): Wii homebrew app that pulls every asset out of the console's own Wii Menu. **No Nintendo files are, or may be, committed to this repository.**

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
- **Coming back to the menu:** that the Wii Menu's loading screen is built into its program, and when it is shown, was read in [wii-ipl](https://github.com/koopthekoopa/wii-ipl) (its `BackMenu` and `BS2`); that Priiloader clears the console's note of a return before it starts a program was read in [Priiloader](https://github.com/DacoTaco/priiloader)'s source. None of either's code is used here.
- **Photos on letters:** the format of the pictures a Wii attaches (ODH) was read from the Wii Menu's own decoder, found by the names [wii-ipl](https://github.com/koopthekoopa/wii-ipl) gives its functions; the decoder here was written for this project. It decodes the way [libjpeg](https://www.ijg.org/) does (quality scaling, the fast inverse DCT, the color conversion): this software is based in part on the work of the Independent JPEG Group. E-mailed JPEG photos are read and turned into these pictures by code written for this project, sized and compressed as [wii-ipl](https://github.com/koopthekoopa/wii-ipl) and the menu's own encoder do.
- **Testing:** [Dolphin](https://dolphin-emu.org/).
