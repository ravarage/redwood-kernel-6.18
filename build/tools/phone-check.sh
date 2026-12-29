#!/bin/bash
# phone-check.sh before|after|crash: save the state and the logs of the phone at the USB cable. Only reads.
#   before  on the installed kernel    after  on the new one, compares with "before"    crash  what the last crash left
# OUT=folder for the logs (default phone-logs)
set -u; W=${1:?before, after or crash}; OUT=${OUT:-phone-logs}; D=$OUT/$W; BAD=0
root() { timeout "${T:-30}" adb shell "su -c '$1'" < /dev/null | tr -d '\r'; }
[ "$(root 'id -u')" = 0 ] || { echo "no root for adb: allow \"Shell\" in the KernelSU app"; exit 1; }
[ ! -d "$D" ] || mv "$D" "$D.$(date +%s)"; mkdir -p "$D"
root 'uname -a; cat /proc/uptime; getprop ro.boot.bootreason' > "$D/kernel"; head -n 1 "$D/kernel"
if [ "$W" = crash ]; then
	root 'cat /sys/fs/pstore/* 2>/dev/null' > "$D/pstore"
	echo "$(wc -l < "$D/pstore") lines in $D/pstore"; [ -s "$D/pstore" ]; exit
fi
root 'dmesg' > "$D/dmesg"; T=60 root 'logcat -b all -d' > "$D/logcat"
root 'cat /proc/modules' | cut -d' ' -f1 | sort > "$D/modules"
root 'cat /proc/mounts' > "$D/mounts"; root 'cat /proc/asound/cards' > "$D/sound"
root 'for f in /sys/class/remoteproc/remoteproc*; do echo $(cat $f/name) $(cat $f/state); done' > "$D/remoteproc"
root 'for f in /sys/class/power_supply/*/status /sys/class/power_supply/*/temp /sys/class/power_supply/*/current_now; do echo $f $(cat $f); done' > "$D/power"
[ -s "$D/dmesg" ] && [ -s "$D/modules" ] || { echo "the logs are empty"; exit 1; }

ok() { echo "  ok   $*"; }; bad() { echo "  LOOK $*"; BAD=$((BAD + 1)); }
none() { local n; n=$(grep -ciE "$2" "$D/dmesg"); [ "$n" = 0 ] && ok "$1" || { bad "$1: $n lines"; grep -iE "$2" "$D/dmesg" | head -n 5 | cut -c1-200; }; }
none "all vendor modules fit" 'disagrees about version|Unknown symbol|version magic'
none "no kernel error" 'BUG:|WARNING:|Oops|Unable to handle|blocked for more|detected stall|soft lockup'
none "no storage error" 'F2FS-fs.*(error|corrupt|inconsist|fail)|I/O error|ufshcd.*(error|timeout|abort)'
none "service directory" 'exceeds max lookup limit'
grep -q ' /data f2fs rw' "$D/mounts" && ok "/data is mounted" || bad "/data is not mounted for writing"
grep -q '\[' "$D/sound" && ok "sound card" || bad "no sound card"
grep -v ' running$' "$D/remoteproc" > "$D/off"; [ -s "$D/remoteproc" ] && [ ! -s "$D/off" ] && ok "modem, sound and sensor processors run" || bad "processors: $(tr '\n' ' ' < "$D/remoteproc")"
if [ "$W" = after ] && [ -d "$OUT/before" ]; then
	m=$(comm -23 "$OUT/before/modules" "$D/modules" | tr '\n' ' '); [ -z "$m" ] && ok "same modules as before" || bad "modules missing now: $m"
	e() { sed -E 's/^\[[^]]*\](\[[^]]*\])? *//; s/[0-9a-fx]*[0-9][0-9a-fx]*/N/g' "$1" | grep -iE 'error|fail' | sort -u; }
	comm -13 <(e "$OUT/before/dmesg") <(e "$D/dmesg") > "$D/new-errors"
	echo "  $(wc -l < "$D/new-errors") kinds of error lines that were not there before: $D/new-errors"
fi
echo "$BAD to look at. Logs: $D"
