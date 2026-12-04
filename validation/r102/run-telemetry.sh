#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
w=$(mktemp -d); trap 'rm -rf "$w"' EXIT
f=(-std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror -ffunction-sections -fdata-sections -I native-core/include)
g++ "${f[@]}" -DparseMountHealth=oldParseMountHealth -DcollectMountHealth=oldCollectMountHealth -DmountHealthReport=oldMountHealthReport -c validation/r102/mount_health.cpp -o "$w/m.o"
g++ "${f[@]}" -DdeviceRates=oldDeviceRates -DcaptureDevices=oldCaptureDevices -c validation/r102/device_rates.cpp -o "$w/d.o"
g++ "${f[@]}" native-core/src/{mount_health,device_rates,inspection}.cpp validation/r102/telemetry_benchmark.cpp "$w/m.o" "$w/d.o" -Wl,--gc-sections -o "$w/test"
"$w/test"
