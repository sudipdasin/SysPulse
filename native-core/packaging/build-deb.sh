#!/bin/bash
set -euo pipefail
[[ $EUID -ne 0 ]] || { echo "Build and validate as an ordinary account" >&2; exit 2; }
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
# Development source is not a new release. Never overwrite/reissue an old version.
: "${SYSPULSE_PACKAGE_VERSION:?Assign an explicit reviewed package version before packaging}"
[[ $# == 1 ]] || { echo 'Specify a new explicit output filename'; exit 1; }
[[ "$SYSPULSE_PACKAGE_VERSION" =~ ^(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})~native\.r[1-9][0-9]{0,5}\+preview[1-9][0-9]{0,5}$ ]] || { echo 'Invalid package version'; exit 1; }
dpkg --validate-version "$SYSPULSE_PACKAGE_VERSION"
dpkg --compare-versions "$SYSPULSE_PACKAGE_VERSION" gt '3.0.0~native.r59+preview1' || { echo 'Version must exceed the existing R59 preview1 package'; exit 1; }
output=$1
output=$(realpath -m -- "$output")
[[ ! -e "$output" && ! -e "$output.sha256" ]] || { echo "Refusing to overwrite an existing artifact"; exit 1; }
[[ $(dpkg --print-architecture) == amd64 ]] || { echo 'amd64 required'; exit 1; }
work=$(mktemp -d); trap 'rm -rf -- "$work"' EXIT
# The preview recipe uses the existing pinned gateway by default. Local-only
# engineering builds can explicitly set SYSPULSE_SYNTHESIS_URL to an empty value.
# This is not live-provider qualification or production publication approval.
gateway=${SYSPULSE_SYNTHESIS_URL-https://syspulse-ai-intelligence-r88.sudipdasin.workers.dev/api/synthesize}
# Select the distribution shared libcurl; never silently use a static SDK library.
[[ -f /usr/lib/x86_64-linux-gnu/libcurl.so && -f /usr/include/x86_64-linux-gnu/curl/curl.h ]] || { echo 'Distribution shared libcurl development files required' >&2; exit 1; }
cmake -S "$root" -B "$work/build" -DSYSPULSE_SYNTHESIS_URL="$gateway" -DCURL_NO_CURL_CMAKE=ON -DCURL_LIBRARY_RELEASE=/usr/lib/x86_64-linux-gnu/libcurl.so -DCURL_LIBRARY=/usr/lib/x86_64-linux-gnu/libcurl.so -DCURL_INCLUDE_DIR=/usr/include/x86_64-linux-gnu -DPython3_EXECUTABLE=/usr/bin/python3 -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release -DSYSPULSE_BUILD_VERSION="$SYSPULSE_PACKAGE_VERSION" -DCMAKE_CXX_FLAGS='-Wall -Wextra -Wpedantic -Werror' -DCMAKE_EXE_LINKER_FLAGS='-static-libstdc++ -static-libgcc'
cmake --build "$work/build" -j2
# Verify the runtime flag in the executable, not only the CMake command line.
provider_status=$("$work/build/syspulse-inspect" --ai-provider-status)
if [[ -n "$gateway" ]]; then
    grep -Fxq 'Cloudflare advisory and synthesis: configured (pinned endpoint)' <<< "$provider_status" || { echo 'Pinned AI gateway absent from executable'; exit 1; }
else
    grep -Fxq 'Cloudflare advisory and synthesis: not configured in this build' <<< "$provider_status" || { echo 'Unexpected online gateway in local-only build'; exit 1; }
fi
ctest --test-dir "$work/build" --show-only=json-v1 > "$work/registry.json"
ctest --test-dir "$work/build" --output-on-failure --no-tests=error --output-junit "$work/results.xml"
/usr/bin/python3 "$root/../tools/ci/native-package-test-report.py" "$work/registry.json" "$work/results.xml" "$SYSPULSE_PACKAGE_VERSION" > "$work/build-report.txt"
testlist=$(ctest --test-dir "$work/build" -N)
for suite in native-installed-maintenance native-application-manager native-knowledge native-child-capture native-task-navigation native-dashboard-x11 native-gui-layout native-diagnostic-learning native-admin-session native-update-check native-update-transaction native-update-helper-invalid native-update-schedule native-recovery-baseline native-mount-health native-storage-recovery native-update-journal native-update-payload native-maintenance-insights native-routine-actions native-appearance native-performance-detail native-legacy-preferences native-release-admission native-gui-scale native-gui-utf8 native-gui-edit native-gui-visual-edit native-gui-monitor native-gui-clipboard native-archive-admission native-kernel-evidence native-archive-faults native-hardware-evidence native-resource-evidence native-device-health native-smart-evidence native-smart-differential native-smart-live native-health-report-cli native-intelligent-diagnosis native-adaptive-ai native-hybrid-intelligence native-hybrid-offline-cli native-ai-archive-review native-upstream-libraries native-system-audit native-diagnosis-cli native-whole-system native-autonomous-repair native-recovery-evidence native-boot-staging native-initramfs-recovery native-driver-index-recovery native-repair-review; do
    grep -Eq "Test +#[0-9]+: ${suite}$" <<< "$testlist" || { echo "Required test missing: $suite"; exit 1; }
done
cp -a "$root/packaging/template" "$work/package"
install -m644 "$work/build-report.txt" "$work/package/usr/share/doc/syspulse-native-preview/BUILD-TESTS.txt"
# The source workspace may inherit setgid from a shared directory.
# Debian control and data directories must have ordinary package permissions.
find "$work/package" -type d -exec chmod 00755 {} +
chmod 00755 "$work/package/DEBIAN"
sed -i "s/^Version:.*/Version: $SYSPULSE_PACKAGE_VERSION/" "$work/package/DEBIAN/control"
mkdir -p "$work/package/usr/bin"
chmod 0755 "$work/package/usr/bin"
for pair in 'syspulse-dashboard-x11 syspulse-native-preview' 'syspulse-inspect syspulse-native-inspect' 'syspulse-sample syspulse-native-sample' 'syspulse-native-memory-helper syspulse-native-memory-helper' 'syspulse-native-package-helper syspulse-native-package-helper' 'syspulse-native-admin-session syspulse-native-admin-session' 'syspulse-native-update-helper syspulse-native-update-helper' 'syspulse-native-setup syspulse-native-setup'; do
    read -r bin dest <<< "$pair"
    install -m755 "$work/build/$bin" "$work/package/usr/bin/$dest"
    strip --strip-unneeded "$work/package/usr/bin/$dest"
    readelf -h "$work/package/usr/bin/$dest" >/dev/null
    ceiling=$(objdump -T "$work/package/usr/bin/$dest" | grep -o 'GLIBC_[0-9.]*' | sort -Vu | tail -1)
    dpkg --compare-versions "${ceiling#GLIBC_}" le 2.38 || { echo "Incompatible GLIBC symbol $ceiling"; exit 1; }
done
sed -i 's/^Installed-Size:.*/Installed-Size: '"$(du -sk "$work/package/usr" | cut -f1)"'/' "$work/package/DEBIAN/control"
(cd "$work/package"; find usr -type f -print0 | sort -z | xargs -0 md5sum > DEBIAN/md5sums)
# Package metadata has canonical public permissions even with a restrictive build umask.
chmod 0644 "$work/package/DEBIAN/control" "$work/package/DEBIAN/md5sums"
# Verify the exact complete archive before exposing the output; do not reissue.
dpkg-deb --root-owner-group --build "$work/package" "$work/candidate.deb"
digest=$(sha256sum "$work/candidate.deb" | cut -d' ' -f1)
"$work/build/syspulse-inspect" --verify-native-package "$work/candidate.deb" "$SYSPULSE_PACKAGE_VERSION" "$digest"
# Stage beside the requested output, so hard-link publication is atomic and cannot
# overwrite a concurrent existing path. Output and checksum are engineering files.
stage=$(mktemp -d -- "$(dirname "$output")/.syspulse-package-XXXXXX")
trap 'rm -rf -- "$work" "$stage"' EXIT
cp -- "$work/candidate.deb" "$stage/candidate.deb"
[[ $(sha256sum "$stage/candidate.deb" | cut -d' ' -f1) == "$digest" ]]
printf '%s  %s\n' "$digest" "$(basename "$output")" > "$stage/checksum"
ln -- "$stage/candidate.deb" "$output"
ln -- "$stage/checksum" "$output.sha256"
