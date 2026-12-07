#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Development-only fixture: real GPG signature verification, synthetic transport,
# no vendor network, no actual cloud credentials or system changes.
set -euo pipefail
[[ $UID != 0 ]] || exit 77
for command in gpg zip sha256sum; do command -v "$command" >/dev/null || exit 77; done
[[ $# == 2 ]] || exit 2
fixture=$1; cli=$2
work=$(mktemp -d); chmod 700 "$work"; trap 'rm -rf -- "$work"' EXIT
# Make the adapter's keyring directory exceed sockaddr_un.sun_path even
# when the outer fixture uses a short TMPDIR. Signing remains in a short home.
deep=$(printf 'a%.0s' {1..100})
mkdir -m700 "$work/home" "$work/home/$deep" "$work/fixture" "$work/gpg"
export HOME="$work/home/$deep"
root=$HOME/.syspulse-cloud-adapter
checks=0
check(){ local label=$1; shift; if "$@"; then checks=$((checks+1)); printf 'PASS %s\n' "$label"; else printf 'FAIL %s\n' "$label"; exit 1; fi; }
reject(){ if "$@"; then return 1; else return 0; fi; }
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
invoke(){ "$fixture" "$work/fixture" "$SIGNERS" "$1"; }
state(){ [[ $(paste -sd : "$root/active") == "$1" ]]; }
check 'native status initializes private workspace' invoke status
check 'disabled daily invocation performs no fetch' invoke daily
printf 'bad\n' > "$root/active"; chmod 600 "$root/active"
check 'malformed activation state refused' reject invoke status
rm "$root/active"
make_release 1.76.0
cp "$work/fixture/SHA256SUMS" "$work/good-manifest"
check 'wrong signer refused' reject "$fixture" "$work/fixture" 0000000000000000000000000000000000000000 update
{ printf '%064d  rclone-v1.76.0-linux-amd64.zip\n' 0; cat "$work/good-manifest"; } > "$work/fixture/SHA256SUMS"
check 'unsigned checksum prefix refused' reject invoke update
sed 's/linux-amd64/linux-arm64/' "$work/good-manifest" > "$work/fixture/SHA256SUMS"
check 'tampered manifest refused' reject invoke update
cp "$work/good-manifest" "$work/fixture/SHA256SUMS"
cat "$work/fixture/plain" "$work/fixture/plain" > "$work/duplicate"
gpg --homedir "$work/gpg" --batch --yes --pinentry-mode loopback --passphrase '' --digest-algo SHA256 --armor --output "$work/fixture/SHA256SUMS" --clearsign "$work/duplicate" >/dev/null 2>&1
check 'duplicate signed hash refused' reject invoke update
# A pinned fingerprint is not sufficient when the key has expired. Create
# an already expired disposable key and sign at a time when it was valid.
cp "$work/fixture/KEYS" "$work/good-keys"
mkdir -m700 "$work/expired"
old_time=$(( $(date +%s) - 259200 ))
gpg --homedir "$work/expired" --batch --faked-system-time "$old_time" --pinentry-mode loopback --passphrase '' --quick-gen-key 'Expired fixture <expired@example.invalid>' ed25519 sign 1d >/dev/null 2>&1
expired=$(gpg --homedir "$work/expired" --with-colons --list-keys 2>/dev/null | awk -F: '$1=="fpr"{print $10;exit}')
gpg --homedir "$work/expired" --armor --export "$expired" > "$work/fixture/KEYS"
gpg --homedir "$work/expired" --batch --yes --faked-system-time "$((old_time+3600))" --pinentry-mode loopback --passphrase '' --digest-algo SHA256 --armor --output "$work/fixture/SHA256SUMS" --clearsign "$work/fixture/plain" >/dev/null 2>&1
check 'expired pinned signer refused' reject "$fixture" "$work/fixture" "$expired" update
cp "$work/good-keys" "$work/fixture/KEYS"
cp "$work/good-manifest" "$work/fixture/SHA256SUMS"
check 'first signed candidate passes native stage and smoke' invoke update
check 'first candidate active' state '1.76.0:none:1.76.0'
check 'active digest and status verified' invoke status
check 'native transport uses verified active executable' test "$(invoke transport-version)" = 'rclone v1.76.0'
check 'same release no-op' invoke update
check 'stage cleanup' test "$(find "$root" -maxdepth 1 -name '.stage.*' | wc -l)" = 0
make_release 1.77.0 yes
check 'failed transport smoke refuses promotion' reject invoke update
check 'old candidate retained' state '1.76.0:none:1.76.0'
make_release 1.78.0
cp "$work/fixture/rclone-v1.78.0-linux-amd64.zip" "$work/saved.zip"
printf tamper >> "$work/fixture/rclone-v1.78.0-linux-amd64.zip"
check 'tampered archive refused' reject invoke update
mv "$work/saved.zip" "$work/fixture/rclone-v1.78.0-linux-amd64.zip"
check 'second candidate activated' invoke update
check 'previous and high-water retained' state '1.78.0:1.76.0:1.78.0'
check 'explicit rollback' invoke rollback
check 'rollback preserves high-water' state '1.76.0:1.78.0:1.78.0'
check 'high-water release does not reactivate' invoke update
check 'still rolled back' state '1.76.0:1.78.0:1.78.0'
for version in 1.75.1 1.076.0 1.79.0-beta ../../1.79.0; do printf 'rclone v%s\n' "$version" > "$work/fixture/version.txt"; check "reject version $version" reject invoke update; done
chmod 700 "$root/v1.76.0/rclone"; printf changed >> "$root/v1.76.0/rclone"; chmod 500 "$root/v1.76.0/rclone"
check 'modified active executable refused' reject invoke status
check 'rollback recovers corrupted active slot' invoke rollback
check 'healthy alternate active' state '1.78.0:1.76.0:1.78.0'
check 'corrupted previous cannot be selected' reject invoke rollback
ln -s "$work/good-manifest" "$root/auto-enabled"
check 'symlink marker refused for daily' reject invoke daily
check 'symlink marker refused for disable' reject invoke disable
rm "$root/auto-enabled"
check 'daily off no-op' invoke daily
check 'native atomic timer fixture creation' invoke unit-create
check 'same existing timer accepted' invoke unit-create
check 'conflicting timer refused without overwrite' reject invoke unit-conflict
check 'timer contents preserved' test "$(cat "$work/fixture/fixture.timer")" = fixture
rm "$work/fixture/fixture.timer"; ln -s "$work/good-manifest" "$work/fixture/fixture.timer"
check 'symlink timer refused' reject invoke unit-create
rm "$work/fixture/fixture.timer"
mv "$root/lock" "$root/lock.old"; ln -s "$root/lock.old" "$root/lock"
check 'symlink lock refused' reject invoke status
rm "$root/lock"; mv "$root/lock.old" "$root/lock"
check 'unsafe home refused' reject env HOME=/root "$fixture" "$work/fixture" "$SIGNERS" status
check 'production refuses matching-hash script fixture slot' reject "$cli" --cloud-adapter status
mkdir -m700 "$work/production-home"
check 'native production empty status' env HOME="$work/production-home" "$cli" --cloud-adapter status
check 'production mutation requires consent' reject "$cli" --cloud-adapter update </dev/null
check 'production unknown operation rejected' reject "$cli" --cloud-adapter unsafe
check 'production daily off no-op' env HOME="$work/production-home" "$cli" --cloud-adapter daily
printf '%s native adapter fixture checks passed (disposable signer and synthetic transport).\n' "$checks"
