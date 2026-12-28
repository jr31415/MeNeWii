# Asset extractor

Runs on the Wii, no PC involved. It reads the installed Wii Menu from the console's internal memory, unpacks everything and writes it to the SD card (or a FAT USB drive) in open formats. Internal memory is only ever opened for reading.

## Use

1. Copy `dist/apps` to the root of a FAT32 SD card.
2. Start **MeNeWii Asset Extractor** from the Homebrew Channel (1.1.0 or newer) and press A.
3. The result is in `sd:/menewii`.

## Output

| Folder / file | Contents |
|---|---|
| `assets/system_menu/<content>/…` | converted files, in the original folder structure |
| `assets/channels/<id>/…` | icon, banner and jingle of each installed channel |
| `raw/…` | the untouched originals (whole contents, plus every unpacked file) |
| `manifest.json` | every file with its format and status, and a summary |
| `log.txt` | progress log |

A converted file keeps its original name plus an extension: `a.tpl` → `a.tpl.png` + `a.tpl.json`.

| Original | Becomes |
|---|---|
| TPL, TEX0 textures | PNG with the exact colours the GPU samples; wrap/filter/mipmap settings in JSON |
| BRLYT layouts | JSON: pane tree, materials with all TEV/blend/alpha settings, texture coordinates, vertex colours, text boxes, windows, groups |
| BRLAN animations | JSON: every curve and keyframe (`[frame, value, slope]`), loop flag, frame range, bound groups, texture swaps |
| BRFNT, BRFNA fonts | glyph sheets as PNG, metrics and character map as JSON |
| BMG messages | JSON; control codes appear as `{hex}` |
| BRSAR sound archive | `sounds.json` (every sound with volume, pitch, priority, …), `sounds/*.wav`, `banks/` (instruments and samples), `sequences/*.json` (all commands) |
| BNS, BRWAV, BRSTM, BWAV | WAV, with loop points where there are any |
| U8, ASH0, LZ77, Yaz0, IMD5, IMET, BRRES, ZIP | unpacked |

WAVs are stored at full level. Multiply by `playback_gain` from `sounds.json` for the loudness the menu uses. Sounds marked `held_until_stopped` (such as dragging a channel) loop until the menu ends them.

Sequenced music is rendered to WAV by a software synthesiser. Looping music contains the intro plus two passes, and the WAV loop points mark the second one. Reverb and filters are not rendered; their settings are in the JSON.

Status values in `manifest.json`: `converted`, `partial` (some of it failed; see its `note`), `copied` (already an open format), `raw_only` (original kept, no converter), `error` (original kept).

## Build

`./build.sh` needs devkitPPC, libogc, libfat-ogc and ppc-zlib, either in `$DEVKITPRO` or in `../toolchain.nosync/devkitpro`. It also builds `build/menewii-extract`, the same code for the desktop, used for tests.

## Test

- `tests/run.sh`: converts a synthetic NAND with a sanitizer build and checks the values.
- `tests/run_dolphin.sh`: the same check with the real Wii binary in Dolphin (macOS).
- `tests/run_dolphin.sh <NAND folder>`: runs the Wii binary against a real NAND and compares it with the desktop build.
