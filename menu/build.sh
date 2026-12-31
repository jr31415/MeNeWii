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
for f in src/*.cpp src/web/*.cpp src/wii/*.cpp "$CORE"/{util,compress,image,audio,synth,brsar,seq}.cpp; do
  [[ $f == *gfx_soft.cpp ]] && continue
  o="build/$(basename "$(dirname "$f")")_$(basename "${f%.cpp}").o"; objs+=("$o")
  for h in "$f" src/*.h src/web/*.h src/wii/*.h src/boot/*.h "$CORE"/*.h build.sh; do [[ ! -e $h || $o -nt $h ]] || { todo+=("$f" "$o"); break; }; done
done
# The program that starts a Wii game. It is linked where the Wii Menu itself runs, so that a game
# can load over the rest of memory, and is carried inside the menu.
if [[ ! -e build/booter_dol.o || -n $(find src/boot src/wii/di.h build.sh -newer build/booter_dol.o) ]]; then
    # The part of the mod patcher that stays in memory with a game: built by itself and carried in the
    # booter as bytes. Built for two addresses, to see that it names none of its own (src/boot/resident.h).
    for one in resident:0x80002000 resident_b:0x81234560; do
        powerpc-eabi-g++ -DGEKKO -DHW_RVL -Os -Wall -Wextra -mcpu=750 -meabi -msoft-float -mno-sdata -G 0 -mmultiple \
            -ffreestanding -fno-exceptions -fno-rtti -fno-tree-loop-distribute-patterns -fno-jump-tables -fno-asynchronous-unwind-tables \
            -I"$DEVKITPRO/libogc/include" -nostdlib -Wl,--defsym=BUILT_AT=${one#*:} -T src/boot/resident.ld src/boot/resident.cpp -o build/${one%:*}.elf -lgcc
        powerpc-eabi-objcopy -O binary build/${one%:*}.elf build/${one%:*}.bin
    done
    cmp -s build/resident.bin build/resident_b.bin || { echo "error: the part that stays depends on where it is put"; rm -f build/booter_dol.o; exit 1; }
    (cd build && { bin2s -a 32 -H resident_bin.h resident.bin; echo; } > resident_bin.S)
    powerpc-eabi-gcc "${mach[@]}" -c build/resident_bin.S -o build/resident_bin.o
    powerpc-eabi-g++ "${flags[@]}" -Isrc/wii -Ibuild -fno-exceptions -fno-rtti src/boot/{booter,patcher,patch_disc}.cpp build/resident_bin.o \
        "${mach[@]}" -Wl,--section-start,.init=0x81330000 -L"$DEVKITPRO/libogc/lib/wii" -logc -lm -o build/booter.elf
    elf2dol build/booter.elf build/booter.dol
    (cd build && { bin2s -a 32 booter.dol; echo; } > booter_dol.S)
    powerpc-eabi-gcc "${mach[@]}" -c build/booter_dol.S -o build/booter_dol.o
fi
objs+=(build/booter_dol.o)
(( ${#todo[@]} )) && printf '%s\0' "${todo[@]}" | xargs -0 -n 2 -P "$jobs" bash -c 'src="${@: -2:1}"; obj="${@: -1}"; "${@:1:$#-2}" -c "$src" -o "$obj"' _ powerpc-eabi-g++ "${flags[@]}"
powerpc-eabi-g++ "${objs[@]}" "${mach[@]}" -L"$DEVKITPRO/libogc/lib/wii" -L"$DEVKITPRO/portlibs/ppc/lib" -lwiiuse -lbte -lwiikeyboard -lfat -lz -logc -lm -o build/boot.elf
elf2dol build/boot.elf build/boot.dol
mkdir -p dist/apps/menewii
cp build/boot.dol hbc/meta.xml ../icon.png dist/apps/menewii/       # the icon the Homebrew Channel shows
cp ../LICENSE ../THIRD_PARTY.md ../licenses/GPL-3.0.txt dist/apps/menewii/
echo "built menu/dist/apps/menewii"
