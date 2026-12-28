#!/bin/bash
# Builds the Wii app: menu/dist/apps/menewii (copy dist/apps to the SD card).
# A plain script rather than devkitPro's makefiles: those cannot handle spaces in the path.
set -euo pipefail
cd "$(dirname "$0")"
dkp="$PWD/../toolchain.nosync/devkitpro"
[[ -d $dkp ]] && export DEVKITPRO="$dkp"
: "${DEVKITPRO:?install devkitPro (wii-dev, ppc-zlib) or put it in toolchain.nosync/devkitpro}"
export PATH="$DEVKITPRO/devkitPPC/bin:$DEVKITPRO/tools/bin:$PATH"
CORE=../extractor/src/core
mach=(-mrvl -mcpu=750 -meabi -mhard-float)
flags=(-DGEKKO "${mach[@]}" -std=gnu++17 -O2 -ffast-math -Wall -Wextra -Isrc -I"$CORE" -I"$DEVKITPRO/libogc/include" -I"$DEVKITPRO/portlibs/ppc/include")
jobs=$(( $(getconf _NPROCESSORS_ONLN) / 2 )); (( jobs > 0 )) || jobs=1
mkdir -p build
objs=() todo=()
for f in src/*.cpp src/wii/*.cpp "$CORE"/{util,compress,image,audio,synth,brsar,seq}.cpp; do
  [[ $f == *gfx_soft.cpp ]] && continue
  o="build/$(basename "$(dirname "$f")")_$(basename "${f%.cpp}").o"; objs+=("$o")
  for h in "$f" src/*.h src/wii/*.h "$CORE"/*.h build.sh; do [[ ! -e $h || $o -nt $h ]] || { todo+=("$f" "$o"); break; }; done
done
(( ${#todo[@]} )) && printf '%s\0' "${todo[@]}" | xargs -0 -n 2 -P "$jobs" bash -c 'src="${@: -2:1}"; obj="${@: -1}"; "${@:1:$#-2}" -c "$src" -o "$obj"' _ powerpc-eabi-g++ "${flags[@]}"
powerpc-eabi-g++ "${objs[@]}" "${mach[@]}" -L"$DEVKITPRO/libogc/lib/wii" -L"$DEVKITPRO/portlibs/ppc/lib" -lwiiuse -lbte -lz -logc -lm -o build/boot.elf
elf2dol build/boot.elf build/boot.dol
mkdir -p dist/apps/menewii
cp build/boot.dol hbc/meta.xml dist/apps/menewii/
echo "built menu/dist/apps/menewii"
