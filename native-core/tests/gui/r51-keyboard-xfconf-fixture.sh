#!/bin/sh
[ "$(id -un)" = sp51fixture ] && [ "$HOME" = /tmp/sp51homefixture ] || exit 1
[ "$1" = -c ] && [ "$2" = accessibility ] && [ "$3" = -p ] || exit 1
case "$4" in /SlowKeys) field=slow;; /BounceKeys) field=bounce;; /StickyKeys) field=sticky;; *) exit 1;; esac
[ "$#" = 4 ] && { cat "$HOME/$field"; exit $?; }
[ "$#" = 6 ] && [ "$5" = -s ] || exit 1
case "$6" in true|false) :;; *) exit 1;; esac
j="$HOME/.syspulse-keyboard-recovery-v1"
[ -f "$j" ] && [ ! -L "$j" ] && [ "$(stat -c %a "$j")" = 600 ] || exit 1
[ ! -e "$HOME/fail-before" ] || exit 1
printf '%s\n' "$6" > "$HOME/$field"
[ ! -e "$HOME/fail-after" ] || exit 1
