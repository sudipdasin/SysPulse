#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Read-only admission probe, optional disposable-image test execution as normal user.
# No package installation, mounting, snapshot creation or physical disk writes.
# --root-test executes only named disposable offline tree/chroot fixtures.
set -u
export LC_ALL=C
mode=${1:---check}
if [[ $mode != --check && $mode != --test && $mode != --root-test ]] || [[ $mode == --check && $# -gt 1 ]] || [[ $mode != --check && $# != 2 ]]; then
  printf 'Usage: %s [--check | --test CMAKE_BUILD_DIR | --root-test CMAKE_BUILD_DIR]\n' "$0" >&2; exit 2
fi
missing=0
probe() {
  local p=$1
  if [[ -x $p ]]; then printf 'PRESENT %s\n' "$p"; else printf 'MISSING %s\n' "$p"; missing=$((missing+1)); fi
}
printf 'SysPulse R80 recovery-lab admission (no host system mutations)\n'
printf 'Kernel: '; uname -r
printf 'Architecture: '; uname -m
printf 'Ordinary-user tests: '; if [[ $EUID == 0 ]]; then printf 'not available as root\n'; else printf 'available\n'; fi
for p in /usr/bin/timeshift /usr/sbin/e2fsck /usr/sbin/mke2fs /usr/sbin/debugfs /usr/bin/grub-mkstandalone /usr/bin/grub-script-check /usr/bin/qemu-system-x86_64 /usr/bin/rsync /usr/bin/python3 /usr/bin/cmake /usr/bin/ctest /usr/sbin/mkinitramfs /usr/bin/lsinitramfs /usr/bin/mformat /usr/bin/mmd /usr/bin/mcopy /usr/bin/grub-file /usr/bin/unmkinitramfs /usr/bin/cc /usr/bin/readelf /usr/sbin/sfdisk; do probe "$p"; done
if [[ -d /usr/lib/grub/x86_64-efi && -r /usr/lib/grub/x86_64-efi/modinfo.sh ]]; then printf 'PRESENT GRUB x86_64-efi modules\n'; else printf 'MISSING GRUB x86_64-efi modules\n'; missing=$((missing+1)); fi
if [[ -r /usr/share/OVMF/OVMF_CODE_4M.fd && -r /usr/share/OVMF/OVMF_VARS_4M.fd ]] || [[ -r /usr/share/OVMF/OVMF_CODE.fd && -r /usr/share/OVMF/OVMF_VARS.fd ]]; then printf 'PRESENT OVMF firmware pair\n'; else printf 'MISSING OVMF firmware pair\n'; missing=$((missing+1)); fi
if [[ -c /dev/loop-control ]]; then printf 'PRESENT loop-control (not opened)\n'; else printf 'MISSING loop-control (physical capture not qualified)\n'; fi
if [[ -n ${DISPLAY:-} && -n ${DBUS_SESSION_BUS_ADDRESS:-} ]]; then printf 'Desktop environment variables present (not PolicyKit proof)\n'; else printf 'Desktop session not established\n'; fi
printf 'Required tool groups missing: %d\n' "$missing"
printf 'This probe does not qualify Landlock, Timeshift creation/restoration, physical hardware or real firmware boot.\n'
if [[ $mode == --check ]]; then ((missing==0)) && exit 0; exit 4; fi
if [[ $mode == --test && $EUID == 0 ]]; then printf 'REFUSED: run disposable-image tests as ordinary user, not root.\n' >&2; exit 2; fi
if [[ $mode == --root-test && $EUID != 0 ]]; then printf 'REFUSED: root-context fixtures require an isolated administrator lab.\n' >&2; exit 2; fi
build=$2
if [[ ! -f $build/CTestTestfile.cmake || ! -x $build/syspulse-inspect ]]; then printf 'REFUSED: provide an existing reviewed native-core CMake build.\n' >&2; exit 2; fi
# Run each explicit test separately and require an actual pass, not CTest's
# normal successful exit status when all tests are skipped.
failed=0
if [[ $mode == --root-test ]]; then
  tests=(native-real-offline-tree native-real-offline-rollback native-real-offline-rollback-interrupt native-real-restored-userspace native-block-capture native-block-restore-fixture)
else
  tests=(native-real-ext-repair native-real-grub-efi native-real-uefi-boot native-real-offline-driver native-real-image-backup native-private-image-cli native-backup-media native-block-capture native-block-restore-fixture)
fi
for test in "${tests[@]}"; do
  printf '\n=== %s ===\n' "$test"
  output=$(ctest --test-dir "$build" -R "^${test}$" --no-tests=error --output-on-failure 2>&1); rc=$?
  printf '%s\n' "$output"
  if ((rc!=0)) || ! grep -Eq '1/1 Test #[[:space:]]*[0-9]+:.*Passed' <<<"$output" || grep -Eq 'Skipped|Not Run|No tests were found' <<<"$output"; then failed=$((failed+1)); fi
done
printf '\nUnqualified selected tests: %d\n' "$failed"
if ((failed)); then exit 4; fi
if [[ $mode == --test ]] && ((missing)); then exit 4; fi
printf 'Selected tests passed. Missing tool groups remain unqualified; actual Timeshift restore, physical block capture/restore, firmware boot, real desktop authorization and signed online update require separate acceptance evidence.\n'
