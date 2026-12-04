#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
[[ $EUID != 0 && $# == 1 ]] || { echo 'ordinary user; pass verified native build directory'; exit 2; }
root=$(cd "$(dirname "$0")/../.." && pwd); build=$(realpath "$1"); work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
for unit in device_rates update_journal child_capture actions; do
 extra=(); [[ $unit != actions ]] || extra=(-DSYSPULSE_ACTION_FIXTURE)
 g++ -std=c++17 -O1 -Wall -Wextra -Werror -pedantic -fsanitize=undefined -fno-sanitize-recover=all "${extra[@]}" -I "$root/native-core/include" -I "$root/include" "$root/native-core/src/$unit.cpp" "$root/native-core/tests/test_$unit.cpp" "$build/libsyspulse_native_core.a" -lcrypto -ljson-c -lext2fs -pthread -o "$work/$unit"
 printf '%s: ' "$unit"; "$work/$unit"
done
