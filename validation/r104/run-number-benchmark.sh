#!/bin/bash
set -euo pipefail
[[ $# == 3 ]] || { echo 'usage: run-number-benchmark.sh R103-tree R103-build R104-build'; exit 2; }
root=$(cd "$(dirname "$0")/../.." && pwd)
old=$(realpath "$1"); oldbuild=$(realpath "$2"); newbuild=$(realpath "$3"); tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
for pair in old new; do
 if [[ $pair == old ]]; then src=$old; build=$oldbuild; else src=$root; build=$newbuild; fi
 g++ -O2 -std=c++17 -Wall -Wextra -Werror -pedantic -I "$src/native-core/include" -I "$src/include" "-DDEVICE_SOURCE=\"$src/native-core/src/device_rates.cpp\"" "$root/validation/r104/device_number_bench.cpp" "$build/libsyspulse_native_core.a" -pthread -o "$tmp/$pair"
 "$tmp/$pair" --vectors > "$tmp/$pair.vectors"
done
cmp "$tmp/old.vectors" "$tmp/new.vectors"
printf 'Exact parser comparisons: %s, mismatches: 0\n' "$(wc -l < "$tmp/new.vectors")"
printf 'R103: '; "$tmp/old"
printf 'R104: '; "$tmp/new"
