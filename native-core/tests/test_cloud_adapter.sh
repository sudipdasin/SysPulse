#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Offline tests of the exact embedded helper with disposable signer and synthetic rclone executable.
set -euo pipefail
[[ $UID != 0 ]] || exit 77
for command in gpg zip unzip flock curl; do command -v "$command" >/dev/null || exit 77; done
work=$(mktemp -d); chmod 700 "$work"; trap 'rm -rf -- "$work"' EXIT
# Extract only the function definitions (production invocation remains fixed).
sed '1d;/^main "\$@"$/,$d' "$1" > "$work/helper.sh"
source "$work/helper.sh"
root=$work/adapter; mkdir -m700 "$root" "$work/fixture" "$work/gpg"
checks=0
check(){ local label=$1; shift; if "$@"; then checks=$((checks+1)); printf 'PASS %s\n' "$label"; else printf 'FAIL %s\n' "$label"; exit 1; fi; }
reject(){ if "$@"; then return 1; else return 0; fi; }
check 'strict stable version grammar' version_ok 1.76.0
check 'reject prerelease' reject version_ok 1.76.0-beta
check 'reject path traversal version' reject version_ok '../../1.76.0'
check 'reject ambiguous leading zeros' reject version_ok 1.076.0
check 'empty state permitted' load_state
check 'no active slot initially' test "$active" = none
check 'malformed activation fixture created' bash -c 'printf "bad\n" > "$1/active"' _ "$root"
check 'malformed state cannot load' reject load_state
rm "$root/active"
gpg --homedir "$work/gpg" --batch --pinentry-mode loopback --passphrase '' --quick-gen-key 'SysPulse fixture <fixture@example.invalid>' ed25519 sign 0 >/dev/null 2>&1
SIGNERS=$(gpg --homedir "$work/gpg" --with-colons --list-keys 2>/dev/null | awk -F: '$1=="fpr"{print $10;exit}')
gpg --homedir "$work/gpg" --armor --export "$SIGNERS" > "$work/fixture/KEYS"
make_release(){
    local v=$1 broken=${2:-no} dir=$work/fixture/rclone-v$1-linux-amd64 archive=rclone-v$1-linux-amd64.zip
    mkdir "$dir"
    cat > "$dir/rclone" <<BIN
#!/bin/bash
set -euo pipefail
[[ \$1 == --config && \$3 == --ask-password=false ]] || exit 2
config=\$2; shift 3
case \$1 in
 version) echo 'rclone v$v';;
 config) case \$2 in providers) printf '%s\\n' '[{"Name":"drive"},{"Name":"onedrive"},{"Name":"box"},{"Name":"pcloud"},{"Name":"dropbox"}]';; create) [[ \${RCLONE_CONFIG_PASS:-} == $(printf '%064d' 0) ]] && grep -q '^RCLONE_ENCRYPT_V0:' "\$config";; *) exit 2;; esac;;
 listremotes) [[ \${RCLONE_CONFIG_PASS:-} == $(printf '%064d' 0) ]]; echo 'spfixture: local';;
 copyto) if [[ $broken == yes ]]; then exit 4; fi; cp -- "\$2" "\$3";;
 cat) cat -- "\$2";;
 *) exit 2;;
esac
BIN
    chmod 500 "$dir/rclone"
    (cd "$work/fixture" && zip -q "$archive" "$(basename "$dir")/rclone" && sha256sum "$archive" > plain)
    gpg --homedir "$work/gpg" --batch --yes --pinentry-mode loopback --passphrase '' --digest-algo SHA256 --armor --output "$work/fixture/SHA256SUMS" --clearsign "$work/fixture/plain" >/dev/null 2>&1
    echo "rclone v$v" > "$work/fixture/version.txt"
}
make_release 1.76.0
fetch(){ local src=${1##*/}; cp -- "$work/fixture/$src" "$2"; }
check 'valid signature yields only signed plaintext' verify_manifest "$work/gpg" "$work/fixture/SHA256SUMS" "$work/verified" "$work/status" "$SIGNERS"
check 'verified hash matches exact archive' test "$(manifest_hash rclone-v1.76.0-linux-amd64.zip "$work/verified")" = "$(cut -d' ' -f1 "$work/fixture/plain")"
check 'wrong signer refused' reject verify_manifest "$work/gpg" "$work/fixture/SHA256SUMS" "$work/wrong" "$work/wrongstatus" 0000000000000000000000000000000000000000
{ printf '%064d  rclone-v1.76.0-linux-amd64.zip\n' 0; cat "$work/fixture/SHA256SUMS"; } > "$work/prefix"
check 'unsigned checksum prefix refused' reject verify_manifest "$work/gpg" "$work/prefix" "$work/preplain" "$work/prestatus" "$SIGNERS"
sed 's/linux-amd64/linux-arm64/' "$work/fixture/SHA256SUMS" > "$work/changed"
check 'tampered signed manifest refused' reject verify_manifest "$work/gpg" "$work/changed" "$work/changedplain" "$work/changedstatus" "$SIGNERS"
cat "$work/verified" "$work/verified" > "$work/duplicate"
check 'ambiguous signed checksum entries refused' reject manifest_hash rclone-v1.76.0-linux-amd64.zip "$work/duplicate"
check 'signed wrong filename refused' reject manifest_hash rclone-v1.76.0-linux-arm64.zip "$work/verified"
# Each update is a separate process in production; emulate cleanup/locking boundary with subshell.
update_once(){ (update_adapter); }
check 'first signed candidate passes staging and smoke qualification' update_once
check 'activation state loaded' load_state
check 'first candidate active' test "$active:$previous:$highest" = '1.76.0:none:1.76.0'
check 'active binary digest verified' slot_ok 1.76.0
check 'same release is a no-op' update_once
check 'workspace staging cleaned after update' test "$(find "$root" -maxdepth 1 -name '.stage.*' | wc -l)" = 0
make_release 1.77.0 yes
check 'failed transport smoke refuses promotion' reject update_once
check 'state remains readable after failed smoke' load_state
check 'old adapter still active after failed smoke' test "$active" = 1.76.0
make_release 1.78.0
cp "$work/fixture/rclone-v1.78.0-linux-amd64.zip" "$work/saved.zip"
printf tamper >> "$work/fixture/rclone-v1.78.0-linux-amd64.zip"
check 'tampered archive refused before execution' reject update_once
mv "$work/saved.zip" "$work/fixture/rclone-v1.78.0-linux-amd64.zip"
check 'next signed candidate atomically activated' update_once
check 'new state loaded' load_state
check 'previous slot retained' test "$active:$previous:$highest" = '1.78.0:1.76.0:1.78.0'
check 'previous slot valid' slot_ok 1.76.0
check 'explicit rollback succeeds' rollback_adapter
check 'rollback retains high water' load_state
check 'rollback active version correct' test "$active:$previous:$highest" = '1.76.0:1.78.0:1.78.0'
check 'rolled back candidate cannot auto-reactivate' update_once
check 'rollback stays active' load_state
check 'same high-water release did not reactivate' test "$active" = 1.76.0
printf 'rclone v1.75.1\n' > "$work/fixture/version.txt"
check 'known vulnerable version refused' reject update_once
chmod 700 "$root/v1.76.0/rclone"
printf changed >> "$root/v1.76.0/rclone"
chmod 500 "$root/v1.76.0/rclone"
check 'modified active executable refused' reject slot_ok 1.76.0
check 'rollback can recover from corrupted current slot' rollback_adapter
check 'recovered state load' load_state
check 'healthy alternate active' test "$active" = 1.78.0
check 'corrupt previous cannot be selected' reject rollback_adapter
mkdir -m700 "$work/units"
check 'timer unit safely created' install_unit "$work/units/test.timer" 'fixture'
check 'exact existing unit accepted' install_unit "$work/units/test.timer" 'fixture'
check 'conflicting unit refused without overwrite' reject install_unit "$work/units/test.timer" 'different'
ln -s "$work/units/test.timer" "$work/units/link.timer"
check 'symlink unit refused' reject install_unit "$work/units/link.timer" 'fixture'
# Validate actual compiled CLI without installed packages or network; shell fixture is separate.
if [[ $# == 2 ]]; then
    mkdir -m700 "$work/home"
    check 'native CLI dispatches embedded status' env HOME="$work/home" "$2" --cloud-adapter status
    check 'native rejects unknown maintenance action' reject env HOME="$work/home" "$2" --cloud-adapter unsafe
    check 'native rejects mutation without consent' reject env HOME="$work/home" "$2" --cloud-adapter update </dev/null
    check 'disabled daily invocation does not perform update' env HOME="$work/home" "$2" --cloud-adapter daily
fi
printf '%s adapter checks passed (disposable signer and simulated transport; no live vendor release).\n' "$checks"
