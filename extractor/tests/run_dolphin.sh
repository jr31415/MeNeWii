#!/bin/bash
# Boots the Wii build in Dolphin and checks what lands on the emulated SD card.
#   run_dolphin.sh                 synthetic NAND, checked value by value
#   run_dolphin.sh <NAND folder>   real NAND (a Dolphin "Wii" folder); output must match the desktop build
# Works on a temporary profile and a copy of the NAND. macOS only.
# DOLPHIN=<binary> overrides the emulator, KEEP=<folder> keeps the output (must not exist yet).
set -uo pipefail
nand=; if [[ $# -gt 0 ]]; then nand="$(cd "$1" && pwd)" || exit 2; fi
cd "$(dirname "$0")/.."
export PYTHONDONTWRITEBYTECODE=1
D="${DOLPHIN:-$PWD/../dolphin.nosync/Dolphin.app/Contents/MacOS/Dolphin}"
[[ -x $D ]] || D=/Applications/Dolphin.app/Contents/MacOS/Dolphin
if [[ -n ${KEEP:-} && -e $KEEP ]]; then echo "$KEEP already exists"; exit 2; fi
if [[ -z ${SKIP_BUILD:-} ]]; then ./build.sh all > /dev/null && ./build.sh wii --autostart > /dev/null || exit 1; fi
t="$(mktemp -d "${TMPDIR:-/tmp}/menewii.XXXXXX")" || exit 1
pid=
cleanup() { [[ -n $pid ]] && kill "$pid" 2>/dev/null; rm -rf "${t:?}"; }
trap cleanup EXIT
mkdir -p "$t/user/Config" "$t/user/Load/WiiSDSync" "$t/mnt"
if [[ -n $nand ]]; then cp -Rc "$nand" "$t/user/Wii" || exit 1; else python3 tests/fixtures.py "$t/user/Wii" || exit 1; fi
cat > "$t/user/Config/Dolphin.ini" <<I
[Analytics]
PermissionAsked = True
Enabled = False
[AutoUpdate]
UpdateTrack =
[Core]
WiiSDCard = True
WiiSDCardAllowWrites = True
WiiSDCardEnableFolderSync = True
WiiSDCardFilesize = 2147483648
EmulationSpeed = 0
[Interface]
UsePanicHandlers = False
ConfirmStop = False
[DSP]
Backend = No Audio Output
I
if [[ -n $nand ]]; then build/menewii-extract nand "$t/user/Wii" "$t/host" > "$t/host.log" 2>&1 & hostpid=$!; fi
"$D" -u "$t/user" -b -v Null -e "$PWD/build/autostart.dol" > "$t/dolphin.log" 2>&1 & pid=$!
img="$t/user/Load/WiiSD.raw"; mounted=
mount_img() { hdiutil attach -readonly -nobrowse -imagekey diskimage-class=CRawDiskImage -mountpoint "$t/mnt" "$img" > /dev/null 2>&1; }
for i in $(seq 1 "${TIMEOUT:-300}"); do
  sleep 1
  kill -0 "$pid" 2>/dev/null || break
  # the app unmounts the card when it is finished; look for the last line of its log
  if (( i % 5 == 0 )) && mount_img; then
    grep -q '^END' "$t/mnt/menewii/log.txt" 2>/dev/null && { mounted=1; break; }
    hdiutil detach "$t/mnt" > /dev/null 2>&1
  fi
done
echo "emulated run: ${i}s"
kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null; pid=
[[ -n $mounted ]] || mount_img || { tail -20 "$t/dolphin.log"; exit 1; }
cp -R "$t/mnt/menewii" "$t/out"; hdiutil detach "$t/mnt" > /dev/null 2>&1
tail -8 "$t/out/log.txt"
[[ -f $t/out/manifest.json ]] || exit 1
if [[ -n $nand ]]; then wait "$hostpid"; python3 tests/compare.py "$t/host" "$t/out"; else python3 tests/check.py "$t/out"; fi
rc=$?
[[ -n ${KEEP:-} ]] && cp -R "$t/out" "$KEEP"
exit $rc
