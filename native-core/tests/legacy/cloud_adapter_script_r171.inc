R"SPADAPTER(
# SPDX-License-Identifier: GPL-3.0-or-later
# Embedded platform helper. No root, no inherited provider settings, no remote-control server.
set -euo pipefail
umask 077
export PATH=/usr/bin:/bin LC_ALL=C
unset BASH_ENV ENV CDPATH GPG_AGENT_INFO GNUPGHOME CURL_HOME ZIPOPT UNZIP UNZIPOPT
MIN_VERSION=1.76.0
SIGNERS='FBF737ECE9F8AB18604BD2AC93935E02FF3B54FA E3B358DC858FB307F48170B9CB0DBEBC5F32C81D'
version_ok(){ [[ $1 =~ ^[1-9][0-9]{0,2}\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})$ ]]; }
private_dir(){ [[ -d $1 && ! -L $1 && $(stat -c '%u:%a' -- "$1") == "$UID:700" ]]; }
private_file(){ [[ -f $1 && ! -L $1 && $(stat -c '%u:%a:%h' -- "$1") == "$UID:$2:1" ]]; }
trusted_exec(){ [[ -f $1 && ! -L $1 && -x $1 && $(stat -c %u -- "$1") == 0 ]] && (( (8#$(stat -c %a -- "$1") & 0022) == 0 )); }
fail(){ printf 'Adapter: %s\n' "$1"; return 4; }
# Only the GPG-authenticated plaintext is searched, never the original clearsigned file.
verify_manifest(){
    local keydir=$1 signed=$2 plain=$3 status=$4 signers=$5 fpr
    [[ $(head -n1 "$signed") == '-----BEGIN PGP SIGNED MESSAGE-----' ]] || return 1
    gpg --homedir "$keydir" --batch --no-tty --no-options --no-auto-key-retrieve --status-fd 3 --output "$plain" --decrypt "$signed" 3>"$status" 2>/dev/null || return 1
    [[ $(grep -c '^\[GNUPG:\] VALIDSIG ' "$status") == 1 ]] || return 1
    ! grep -Eq '^\[GNUPG:\] (BADSIG|ERRSIG|REVKEYSIG|EXPKEYSIG|EXPSIG|KEYREVOKED|NO_PUBKEY|FAILURE) ' "$status" || return 1
    fpr=$(awk '$1=="[GNUPG:]" && $2=="VALIDSIG" && ($10==8 || $10==9 || $10==10) {print $3}' "$status")
    [[ $fpr =~ ^[A-F0-9]{40}$ && " $signers " == *" $fpr "* && -s $plain ]]
}
manifest_hash(){
    local name=$1 file=$2
    awk -v name="$name" 'NF==2 && ($2==name || $2=="*"name) {if(length($1)!=64 || $1 ~ /[^a-f0-9]/) bad=1; count++; hash=$1} END{if(count==1 && !bad) print hash; else exit 1}' "$file"
}
fetch(){ (ulimit -f "$(( ($3 + 511)/512 ))"; /usr/bin/curl --disable --noproxy '*' --proto '=https' --proto-redir '=https' --max-redirs 0 --connect-timeout 15 --max-time 180 --max-filesize "$3" --fail --silent --show-error --output "$2" "$1" 2>/dev/null); }
slot_ok(){
    local v=$1 d h got
    version_ok "$v" && dpkg --compare-versions "$v" ge "$MIN_VERSION" || return 1
    d=$root/v$v
    private_dir "$d" && private_file "$d/rclone" 500 && private_file "$d/sha256" 600 || return 1
    [[ $(stat -c %s "$d/sha256") == 65 && -s $d/rclone ]] || return 1
    read -r h < "$d/sha256" || return 1
    [[ $h =~ ^[a-f0-9]{64}$ && $(stat -c %s "$d/rclone") -le 200000000 ]] || return 1
    got=$(sha256sum -- "$d/rclone") || return 1; [[ ${got%% *} == "$h" ]]
}
load_state(){
    active=none; previous=none; highest=none
    if [[ -e $root/active || -L $root/active ]]; then
        private_file "$root/active" 600 || return 1
        [[ $(stat -c %s "$root/active") -le 128 ]] || return 1
        local -a rows; mapfile -t rows < "$root/active" || return 1
        [[ ${#rows[@]} == 3 ]] || return 1
        active=${rows[0]}; previous=${rows[1]}; highest=${rows[2]}
        version_ok "$active" && version_ok "$highest" && dpkg --compare-versions "$highest" ge "$active" || return 1
        [[ $previous == none ]] || { version_ok "$previous" && [[ $previous != "$active" ]] && dpkg --compare-versions "$highest" ge "$previous"; } || return 1
    fi
}
write_state(){
    local temp; temp=$(mktemp "$root/.active.XXXXXXXX") || return 1
    printf '%s\n%s\n%s\n' "$1" "$2" "$3" > "$temp" && chmod 600 "$temp" && sync -f "$temp" && mv -T -- "$temp" "$root/active" && sync -f "$root"
}
# Local tests exercise the exact commands used by the engine without live credentials.
smoke_candidate(){
    local bin=$1 ver=$2 work=$3 line backend data
    mkdir -m700 "$work/home" "$work/local" "$work/remote" || return 1
    local -a run=(/usr/bin/env -i PATH=/usr/bin:/bin LC_ALL=C HOME="$work/home" /usr/bin/timeout 45 "$bin" --config "$work/home/config" --ask-password=false)
    line=$("${run[@]}" version 2>/dev/null) || return 1
    [[ ${line%%$'\n'*} == "rclone v$ver" ]] || return 1
    data=$("${run[@]}" config providers 2>/dev/null) || return 1
    for backend in drive onedrive box pcloud dropbox; do grep -Eq '"Name"[[:space:]]*:[[:space:]]*"'"$backend"'"' <<< "$data" || return 1; done
    # Fixed public test password and encrypted seed; no actual provider credentials.
    printf '%s\n' 'RCLONE_ENCRYPT_V0:' 'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA5gX9b+PmA+UBVM8jF2RjkHUDZaIF8szJZ4rRhTyU3+Ncr7cT+wn8ZIaNM8tT532JYbM10Q==' > "$work/home/config" || return 1
    local -a encrypted=(/usr/bin/env -i PATH=/usr/bin:/bin LC_ALL=C HOME="$work/home" RCLONE_CONFIG_PASS=0000000000000000000000000000000000000000000000000000000000000000 /usr/bin/timeout 45 "$bin" --config "$work/home/config" --ask-password=false)
    "${encrypted[@]}" config create spfixture local --non-interactive --no-output >/dev/null 2>&1 || return 1
    grep -q '^RCLONE_ENCRYPT_V0:$' "$work/home/config" || return 1
    ! grep -q '^\[spfixture\]$' "$work/home/config" || return 1
    data=$("${encrypted[@]}" listremotes --long 2>/dev/null) || return 1
    grep -Eq '^spfixture:[[:space:]]+local[[:space:]]*$' <<< "$data" || return 1
    printf 'SysPulse adapter synthetic qualification\n' > "$work/local/source" || return 1
    "${encrypted[@]}" copyto "$work/local/source" "$work/remote/object" --immutable 2>/dev/null || return 1
    "${encrypted[@]}" cat "$work/remote/object" > "$work/local/readback" 2>/dev/null || return 1
    cmp -s "$work/local/source" "$work/local/readback" || return 1
    "${encrypted[@]}" copyto "$work/remote/object" "$work/local/restored" --immutable 2>/dev/null || return 1
    cmp -s "$work/local/source" "$work/local/restored"
}
update_adapter(){
    local stage latest archive expected actual bin
    load_state || { fail 'invalid activation state'; return 4; }
    if [[ $active != none ]]; then slot_ok "$active" || { fail 'active adapter integrity failure; rollback required'; return 4; }; fi
    stage=$(mktemp -d "$root/.stage.XXXXXXXX") || return 4
    trap "rm -rf -- $(printf '%q' "$stage")" EXIT
    mkdir -m700 "$stage/gnupg" "$stage/candidate" "$stage/smoke" || return 4
    fetch https://downloads.rclone.org/version.txt "$stage/version" 4096 || { fail 'upstream version unavailable; active adapter unchanged'; return 4; }
    latest=$(cat "$stage/version") || return 4; latest=${latest#rclone v}; latest=${latest#v}
    version_ok "$latest" && dpkg --compare-versions "$latest" ge "$MIN_VERSION" || { fail 'unsupported or below security floor'; return 4; }
    if [[ $highest != none ]] && dpkg --compare-versions "$latest" le "$highest"; then printf 'Adapter: no newer admissible release (%s).\n' "$active"; return 0; fi
    archive=rclone-v$latest-linux-amd64.zip
    fetch https://rclone.org/KEYS "$stage/keys" 262144 || return 4
    gpg --homedir "$stage/gnupg" --batch --no-tty --no-options --import "$stage/keys" >/dev/null 2>&1 || return 4
    fetch "https://downloads.rclone.org/v$latest/SHA256SUMS" "$stage/signed" 1048576 || return 4
    verify_manifest "$stage/gnupg" "$stage/signed" "$stage/plain" "$stage/status" "$SIGNERS" || { fail 'release signature refused'; return 4; }
    expected=$(manifest_hash "$archive" "$stage/plain") || { fail 'signed archive hash missing or ambiguous'; return 4; }
    fetch "https://downloads.rclone.org/v$latest/$archive" "$stage/archive.zip" 150000000 || return 4
    actual=$(sha256sum "$stage/archive.zip") || return 4; [[ ${actual%% *} == "$expected" ]] || { fail 'archive digest mismatch'; return 4; }
    # Never unpack paths from the archive; extract only the exact single expected entry into a fixed filename.
    bin=$stage/candidate/rclone
    [[ $(unzip -Z1 "$stage/archive.zip" | grep -Fxc "rclone-v$latest-linux-amd64/rclone") == 1 ]] || return 4
    (ulimit -f 200000; unzip -p "$stage/archive.zip" "rclone-v$latest-linux-amd64/rclone" > "$bin") || return 4
    chmod 500 "$bin" || return 4; [[ -s $bin && $(stat -c %s "$bin") -le 200000000 ]] || return 4
    smoke_candidate "$bin" "$latest" "$stage/smoke" || { fail 'candidate transport smoke test failed; old version retained'; return 4; }
    actual=$(sha256sum "$bin") || return 4; printf '%s\n' "${actual%% *}" > "$stage/candidate/sha256" || return 4
    sync -f "$stage/candidate" || return 4
    if [[ -e $root/v$latest || -L $root/v$latest ]]; then
        slot_ok "$latest" && cmp -s "$stage/candidate/sha256" "$root/v$latest/sha256" || { fail 'conflicting retained adapter slot'; return 4; }
    else mv -T -- "$stage/candidate" "$root/v$latest" || return 4; fi
    slot_ok "$latest" && write_state "$latest" "$active" "$latest" || return 4
    printf 'Adapter: activated signed and locally tested rclone v%s; previous=%s. Live provider compatibility not established by this test.\n' "$latest" "$active"
}
rollback_adapter(){
    load_state && [[ $previous != none ]] && slot_ok "$previous" || { fail 'no verified previous adapter'; return 4; }
    write_state "$previous" "$active" "$highest" || return 4
    printf 'Adapter: rolled back to v%s; newer version will not reactivate automatically.\n' "$previous"
}
owned_dir(){ [[ -d $1 && ! -L $1 && $(stat -c %u -- "$1") == "$UID" ]] && (( (8#$(stat -c %a -- "$1") & 0022) == 0 )); }
install_unit(){
    local path=$1 text=$2 tmp
    if [[ -e $path || -L $path ]]; then
        private_file "$path" 600 && cmp -s "$path" <(printf '%s\n' "$text") || return 1
    else
        tmp=$(mktemp "$root/.unit.XXXXXXXX") || return 1
        printf '%s\n' "$text" > "$tmp" && chmod 600 "$tmp" && ln "$tmp" "$path" || { rm -f "$tmp"; return 1; }
        rm -f "$tmp"
    fi
}
enable_daily(){
    local d service timer
    trusted_exec /usr/bin/syspulse-native-inspect && trusted_exec /usr/bin/systemctl || return 4
    for d in "$HOME/.config" "$HOME/.config/systemd" "$HOME/.config/systemd/user"; do
        if [[ ! -e $d && ! -L $d ]]; then mkdir -m700 "$d" || return 4; fi
        owned_dir "$d" || return 4
    done
    service=$'[Unit]\nDescription=SysPulse signed cloud adapter update\n[Service]\nType=oneshot\nExecStart=/usr/bin/syspulse-native-inspect --cloud-adapter daily\nTimeoutStartSec=12min\nNoNewPrivileges=yes\nUMask=0077'
    timer=$'[Unit]\nDescription=Daily SysPulse cloud adapter maintenance\n[Timer]\nOnCalendar=daily\nPersistent=true\nRandomizedDelaySec=30min\n[Install]\nWantedBy=timers.target'
    install_unit "$d/syspulse-cloud-adapter.service" "$service" && install_unit "$d/syspulse-cloud-adapter.timer" "$timer" || return 4
    if [[ ! -e $root/auto-enabled && ! -L $root/auto-enabled ]]; then (set -o noclobber; printf 'enabled\n' > "$root/auto-enabled") || return 4; fi
    private_file "$root/auto-enabled" 600 && [[ $(cat "$root/auto-enabled") == enabled ]] || return 4
    if ! /usr/bin/systemctl --user daemon-reload >/dev/null 2>&1 || ! /usr/bin/systemctl --user enable --now syspulse-cloud-adapter.timer >/dev/null 2>&1; then
        rm -f -- "$root/auto-enabled"; fail 'daily timer not activated; manual update remains available'; return 4
    fi
    printf 'Adapter: daily signed update timer enabled.\n'
}
disable_daily(){
    if [[ -e $root/auto-enabled || -L $root/auto-enabled ]]; then private_file "$root/auto-enabled" 600 && [[ $(cat "$root/auto-enabled") == enabled ]] || return 4; rm -f -- "$root/auto-enabled" || return 4; else printf 'Adapter: automatic updates already disabled.\n'; return 0; fi
    /usr/bin/systemctl --user disable --now syspulse-cloud-adapter.timer >/dev/null 2>&1 || true
    printf 'Adapter: automatic updates disabled; existing adapter retained.\n'
}
main(){
    [[ $UID != 0 && $UID == "$EUID" && ${HOME:-} == /* && ! -L $HOME && -d $HOME && $(stat -c %u "$HOME") == "$UID" ]] || { fail 'ordinary user with owned home required'; return 4; }
    (( (8#$(stat -c %a "$HOME") & 0022) == 0 )) || return 4
    [[ $(dpkg --print-architecture) == amd64 ]] || return 4
    local mode=${1:-}; shift || true
    root=$HOME/.syspulse-cloud-adapter
    # Existing explicitly configured accounts keep their distro backend until an adapter has been enrolled.
    if [[ $mode == exec && ! -e $root && ! -L $root ]]; then trusted_exec /usr/bin/rclone && /usr/bin/rclone "$@"; return $?; fi
    if [[ ! -e $root && ! -L $root ]]; then mkdir -m700 "$root" || return 4; fi
    private_dir "$root" || { fail 'unsafe adapter workspace'; return 4; }
    if [[ ! -e $root/lock && ! -L $root/lock ]]; then (set -o noclobber; : > "$root/lock") 2>/dev/null || true; fi
    private_file "$root/lock" 600 || return 4
    exec 9<>"$root/lock"; if [[ $mode == exec || $mode == status ]]; then flock -s -w 30 9 || return 4; else flock -x -w 30 9 || return 4; fi
    case $mode in
      exec) load_state || return 4; if [[ $active == none ]]; then trusted_exec /usr/bin/rclone && /usr/bin/rclone "$@"; else slot_ok "$active" && "$root/v$active/rclone" "$@"; fi ;;
      status) load_state || return 4; if [[ $active == none ]]; then printf 'Adapter: no managed binary; existing distro backend only.\n'; else slot_ok "$active" || return 4; printf 'Adapter: rclone v%s, previous=%s, high-water=%s\n' "$active" "$previous" "$highest"; fi; if private_file "$root/auto-enabled" 600 && [[ $(cat "$root/auto-enabled") == enabled ]]; then printf 'Daily update consent: enabled (timer health not checked).\n'; else printf 'Daily update consent: disabled.\n'; fi ;;
      prepare) load_state || return 4; if [[ $active == none ]]; then update_adapter || return 4; else slot_ok "$active" || return 4; fi ;;
      update) update_adapter ;;
      enable) load_state && [[ $active != none ]] && slot_ok "$active" && enable_daily ;;
      disable) disable_daily ;;
      daily) if [[ ! -e $root/auto-enabled && ! -L $root/auto-enabled ]]; then return 0; fi; private_file "$root/auto-enabled" 600 && [[ $(cat "$root/auto-enabled") == enabled ]] || return 4; update_adapter ;;
      rollback) rollback_adapter ;;
      *) return 2 ;;
    esac
}

main "$@"
)SPADAPTER"
