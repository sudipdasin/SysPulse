#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d);trap 'rm -rf -- "$work"' EXIT
g++ -std=c++17 -Wall -Wextra -Werror -pedantic -O1 -ffunction-sections -fdata-sections -I native-core/include native-core/src/intelligent_diagnosis.cpp validation/r101-recovery/envelope_probe.cpp -Wl,--gc-sections -ljson-c -pthread -o "$work/probe"
node validation/r101-recovery/cross-contract.mjs "$work/probe"
