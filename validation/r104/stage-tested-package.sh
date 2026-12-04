#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Internal evaluation only. Does not install, sign or publish.
set -euo pipefail
[[ $EUID -ne 0 && $# == 2 ]] || { echo 'ordinary user; usage: stage-tested-package.sh verified-build new-output.deb'; exit 2; }
root=$(cd "$(dirname "$0")/../.." && pwd); build=$(realpath "$1"); output=$(realpath -m "$2"); version=3.0.0~native.r104+preview1
[[ ! -e "$output" && ! -e "$output.sha256" && $(dpkg --print-architecture) == amd64 ]]
grep -Fx "SYSPULSE_BUILD_VERSION:STRING=$version" "$build/CMakeCache.txt"
(cd "$build"; sha256sum -c "$root/validation/r104/native-binaries.sha256")
work=$(mktemp -d); trap 'rm -rf -- "$work"' EXIT
cp -a "$root/native-core/packaging/template" "$work/package"; find "$work/package" -type d -exec chmod 0755 {} +
sed -i "s/^Version:.*/Version: $version/" "$work/package/DEBIAN/control"; mkdir -p "$work/package/usr/bin"; chmod 0755 "$work/package/usr/bin"
for pair in 'syspulse-dashboard-x11 syspulse-native-preview' 'syspulse-inspect syspulse-native-inspect' 'syspulse-sample syspulse-native-sample' 'syspulse-native-memory-helper syspulse-native-memory-helper' 'syspulse-native-package-helper syspulse-native-package-helper' 'syspulse-native-admin-session syspulse-native-admin-session' 'syspulse-native-update-helper syspulse-native-update-helper'; do
 read -r bin dest <<< "$pair"; install -m755 "$build/$bin" "$work/package/usr/bin/$dest"; strip --strip-unneeded "$work/package/usr/bin/$dest"
 ceiling=$(objdump -T "$work/package/usr/bin/$dest" | grep -o 'GLIBC_[0-9.]*' | sort -Vu | tail -1); dpkg --compare-versions "${ceiling#GLIBC_}" le 2.38; echo "$dest $ceiling"
 if readelf -d "$work/package/usr/bin/$dest" | grep -Eq 'NEEDED.*lib(std[c][+][+]|gcc_s)'; then echo 'Unexpected dynamic C++ runtime'; exit 1; fi
done
sed -i 's/^Installed-Size:.*/Installed-Size: '"$(du -sk "$work/package/usr" | cut -f1)"'/' "$work/package/DEBIAN/control"
(cd "$work/package"; find usr -type f -print0 | sort -z | xargs -0 md5sum > DEBIAN/md5sums); chmod 0644 "$work/package/DEBIAN/control" "$work/package/DEBIAN/md5sums"
dpkg-deb --root-owner-group --build "$work/package" "$work/candidate.deb"; digest=$(sha256sum "$work/candidate.deb" | cut -d' ' -f1)
"$build/syspulse-inspect" --verify-native-package "$work/candidate.deb" "$version" "$digest"
stage=$(mktemp -d -- "$(dirname "$output")/.syspulse-package-XXXXXX"); trap 'rm -rf -- "$work" "$stage"' EXIT
cp -- "$work/candidate.deb" "$stage/candidate.deb"; [[ $(sha256sum "$stage/candidate.deb" | cut -d' ' -f1) == "$digest" ]]; printf '%s  %s\n' "$digest" "$(basename "$output")" > "$stage/checksum"
ln -- "$stage/candidate.deb" "$output"; ln -- "$stage/checksum" "$output.sha256"
dpkg-deb -f "$output" Package Version Architecture; sha256sum "$output"
