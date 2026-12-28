#!/bin/bash
# Starts MeNeWii on this Mac, in the copy of Dolphin in dolphin.nosync.
#   menu/play.sh [us|eu|jp|kr] [wide] [real]     "wide": 16:9; "real": that console's own Wii Menu, to compare
# The mouse is the Wii Remote: left button A, right button B, E and Q turn the pages, Return is HOME.
set -euo pipefail
cd "$(dirname "$0")/.."
region=us what=mine wide=0
for a in "$@"; do case "$a" in us|eu|jp|kr) region=$a;; real) what=real;; wide) wide=1;; *) sed -n '2,4p' "$0"; exit 1;; esac; done
case $region in us) from=kor;; eu) from=usa;; jp) from=jpn;; kr) from=eur;; esac       # folder names from the first install
src="dolphin.nosync/profiles/$from" user="$PWD/dolphin.nosync/play/$region" dol="$PWD/menu/dist/apps/menewii/boot.dol"
[[ $what == real || -f $dol ]] || menu/build.sh
if [[ ! -d $user/Wii ]]; then                         # a copy of its own, so that nothing else changes
  mkdir -p "$user/Config"
  cp -Rc "$src/Wii" "$user/Wii"
  cp "$src/Config/WiimoteNew.ini" "$user/Config/"
  printf '%s\n' '[Analytics]' 'PermissionAsked = True' 'Enabled = False' '[AutoUpdate]' 'UpdateTrack = ' '[Core]' 'WiimoteEnableSpeaker = False' \
    '[Interface]' 'ConfirmStop = False' 'CursorVisibility = 0' '[Display]' 'RenderWindowWidth = 1280' 'RenderWindowHeight = 960' > "$user/Config/Dolphin.ini"
fi
python3 menu/tests/sysconf.py "$user/Wii" IPL.CD=1 IPL.CD2=1 IPL.AR=$wide >/dev/null     # skips the first-time setup
if [[ $what == real ]]; then go=(-n 0000000100000002); else go=(-e "$dol"); fi
open -n -a "$PWD/dolphin.nosync/Dolphin.app" --args -u "$user" -b "${go[@]}"
