#!/bin/bash
# Builds the synthetic NAND, converts it with a sanitizer build, and checks the output.
set -uo pipefail
cd "$(dirname "$0")/.."
export PYTHONDONTWRITEBYTECODE=1
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
CXXSAN="-fsanitize=address,undefined"; mkdir -p build/san
pids=()
for f in src/core/*.cpp src/host/main.cpp; do c++ -std=c++17 -O1 -g $CXXSAN -c "$f" -o "build/san/$(basename "$f").o" & pids+=($!); done
python3 tests/fixtures.py "$t/nand" || exit 1
for p in "${pids[@]}"; do wait "$p" || exit 1; done
c++ $CXXSAN build/san/*.o -lz -o build/menewii-extract-san || exit 1
build/menewii-extract-san nand "$t/nand" "$t/out" > "$t/log" 2>&1; rc=$?     # 1 = expected: one fixture is corrupt on purpose
if grep -E "Sanitizer|runtime error" "$t/log"; then exit 1; fi
[[ $rc -le 1 ]] || { tail -5 "$t/log"; exit 1; }
python3 tests/check.py "$t/out"
