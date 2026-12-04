#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
base=${1:?supply extracted exact R102 source directory}
w=$(mktemp -d);trap 'rm -rf -- "$w"' EXIT
for i in old new; do src=.;if [[ $i == old ]]; then src=$base;fi;g++ -std=c++17 -Wall -Wextra -Werror -pedantic -O2 -ffunction-sections -fdata-sections -I "$src/native-core/include" "$src/native-core/src/intelligent_diagnosis.cpp" validation/r103/advisory_benchmark.cpp -Wl,--gc-sections -ljson-c -pthread -o "$w/$i"; "$w/$i" > "$w/$i.out";done
cmp "$w/old.out" "$w/new.out"; echo "4096 complete native advisory plans identical"
