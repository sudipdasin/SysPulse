#!/bin/sh
# Disposable test account only; never distributed as an OS tool.
[ "$(id -un)" = sp48gui ] && [ "$HOME" = /tmp/sp41home48gui ] || exit 1
[ "$1" = -c ] && [ "$2" = xsettings ] && [ "$3" = -p ] || exit 1
case "$4" in
 /Net/DoubleClickTime) slot=0; field=time;;
 /Net/DoubleClickDistance) slot=1; field=distance;;
 /Net/DndDragThreshold) slot=2; field=drag;;
 /Net/ThemeName) slot=theme; field=theme;;
 *) exit 1;;
esac
[ "$#" = 4 ] && { cat "$HOME/fixture-$field"; exit $?; }
[ "$#" = 6 ] && [ "$5" = -s ] || exit 1
case "$slot:$6" in 0:0|0:400|1:0|1:5|2:0|2:8|theme:R48Fixture|theme:Adwaita) :;; *) exit 1;; esac
if [ "$slot" = theme ]; then
 journal="$HOME/.syspulse-theme-recovery-v1"
else
 journal="$HOME/.syspulse-pointer-recovery-v1"
fi
# Fail if the transaction does not preserve the original setting BEFORE execution.
[ -f "$journal" ] && [ ! -L "$journal" ] && [ "$(stat -c %a "$journal")" = 600 ] || exit 1
printf '%s\n' "$6" > "$HOME/fixture-$field"
if [ -e "$HOME/fail-after-write" ]; then exit 1; fi
