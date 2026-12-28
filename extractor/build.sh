#!/bin/bash
# Usage: build.sh [wii|host|all] [--autostart]
# A plain script rather than devkitPro's makefiles: those cannot handle spaces in the path.
# Files are compiled in parallel, and only when they or a header changed.
set -euo pipefail
cd "$(dirname "$0")"
what="${1:-all}"
CORE=(src/core/*.cpp)
JOBS=$(( $(getconf _NPROCESSORS_ONLN) / 2 )); (( JOBS > 0 )) || JOBS=1

# compile <object dir> <compiler + flags...> -- <sources...>; sets OBJS
compile() {
  local dir="$1"; shift
  local cmd=() todo=() f o h
  while [[ $1 != -- ]]; do cmd+=("$1"); shift; done; shift
  mkdir -p "$dir"
  OBJS=()
  for f in "$@"; do
    o="$dir/$(basename "$(dirname "$f")")_$(basename "${f%.cpp}").o"; OBJS+=("$o")
    local stale=0
    for h in "$f" src/core/*.h build.sh; do [[ $o -nt $h ]] || stale=1; done
    (( stale )) && todo+=("$f" "$o")
  done
  (( ${#todo[@]} )) || return 0
  printf '%s\0' "${todo[@]}" | xargs -0 -n 2 -P "$JOBS" bash -c 'src="${@: -2:1}"; obj="${@: -1}"; "${@:1:$#-2}" -c "$src" -o "$obj"' _ "${cmd[@]}"
}

if [[ $what == host || $what == all ]]; then
  compile build/host c++ -std=c++17 -O2 -Wall -Wextra -- "${CORE[@]}" src/host/main.cpp
  c++ "${OBJS[@]}" -lz -o build/menewii-extract
  echo "built build/menewii-extract"
fi

if [[ $what == wii || $what == all ]]; then
  local_dkp="$PWD/../toolchain.nosync/devkitpro"
  [[ -d $local_dkp ]] && export DEVKITPRO="$local_dkp"
  : "${DEVKITPRO:?install devkitPro (wii-dev, ppc-zlib) or put it in toolchain.nosync/devkitpro}"
  export PATH="$DEVKITPRO/devkitPPC/bin:$DEVKITPRO/tools/bin:$PATH"
  mach=(-mrvl -mcpu=750 -meabi -mhard-float)
  flags=(-DGEKKO "${mach[@]}" -std=gnu++17 -O2 -Wall -Wextra -I"$DEVKITPRO/libogc/include" -I"$DEVKITPRO/portlibs/ppc/include")
  compile build/wii powerpc-eabi-g++ "${flags[@]}" -- "${CORE[@]}"
  core=("${OBJS[@]}")
  name=boot; dir=build/wii-boot
  if [[ ${2:-} == --autostart ]]; then name=autostart; dir=build/wii-autostart; flags+=(-DMENEWII_AUTOSTART -Wno-unused-function); fi
  compile "$dir" powerpc-eabi-g++ "${flags[@]}" -- src/wii/main.cpp
  powerpc-eabi-g++ "${core[@]}" "${OBJS[@]}" "${mach[@]}" -L"$DEVKITPRO/libogc/lib/wii" -L"$DEVKITPRO/portlibs/ppc/lib" \
    -lwiiuse -lbte -lfat -lz -logc -lm -o "build/$name.elf"
  elf2dol "build/$name.elf" "build/$name.dol"
  if [[ $name == boot ]]; then
    app=dist/apps/menewii-extractor; mkdir -p "$app"
    cp build/boot.dol hbc/meta.xml "$app/"
    echo "built dist/apps/menewii-extractor  (copy dist/apps to the SD card)"
  else echo "built build/$name.dol"; fi
fi
