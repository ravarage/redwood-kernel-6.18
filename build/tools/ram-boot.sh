#!/bin/bash
# ram-boot.sh <boot image> [sha256]: start an image from RAM on the redwood phone at the USB cable. Writes no partition.
# Checks everything first and stops at the first thing that is not right. OUT=folder for the backup and the logs.
set -u; IMG=${1:?boot image}; SUM=${2:-}; INC=1797095764; REL=6.18.39-4k-g0ad52ee4b5df; OUT=${OUT:-phone-logs}
H=$(cd "$(dirname "$0")" && pwd)
stop() { echo "STOPPED: $*"; exit 1; }
ph() { timeout "${T:-20}" adb shell "$@" < /dev/null | tr -d '\r'; }
root() { ph "su -c '$1'"; }

[ -f "$IMG" ] || stop "no file $IMG"
[ "$(head -c 8 "$IMG")" = 'ANDROID!' ] || stop "$IMG is not a boot image"
have=$(sha256sum "$IMG" | cut -d' ' -f1)
[ -z "$SUM" ] || [ "$SUM" = "$have" ] || stop "the image is damaged: sha256 is $have"
new=$(tr -d '\0' < "$IMG" | LC_ALL=C grep -aoEm1 "Linux version $REL [^#]*#[0-9]+" | grep -oE '[0-9]+$')
[ -n "$new" ] || stop "the image has no kernel $REL"
case $new in 169|17[0-2]) stop "#$new can lock up /data, also when started from RAM: take #195 or newer" ;;
1[3-7][0-9]|180) stop "Android does not start with #$new (EROFS bug of #130 to #180): take #195 or newer" ;; esac
[ "$(adb devices | grep -cw 'device$')" = 1 ] || stop "exactly one phone with USB debugging allowed is needed"
[ "$(ph getprop ro.product.device)" = redwood ] || [ "$(ph getprop ro.build.product)" = redwood ] || stop "this is not a redwood"
inc=$(ph getprop ro.build.version.incremental); [ "$inc" = $INC ] || stop "the ROM is $inc, the modules in the image are for $INC"
[ "$(root 'id -u')" = 0 ] || stop "no root for adb: allow \"Shell\" in the KernelSU app"
bat=$(root 'cat /sys/class/power_supply/battery/capacity'); [ "${bat:-0}" -ge 50 ] || stop "battery at ${bat:-?} %, 50 needed"
[ "$(root 'ls -d /data/adb/modules/redwood_128 2>/dev/null')" = "" ] || [ -n "$(root 'ls /data/adb/modules/redwood_128/disable 2>/dev/null')" ] ||
	stop "switch the module #128 off in the KernelSU app and restart: it would replace the touch driver of the image"
ph 'dumpsys telephony.registry' | grep -q 'mCallState=[12]' && stop "there is a call"

mkdir -p "$OUT"; slot=$(ph getprop ro.boot.slot_suffix); case $slot in _a|_b) ;; *) stop "slot '$slot'?" ;; esac
b=$OUT/boot-installed$slot.img; want=$(T=60 root "sha256sum /dev/block/by-name/boot$slot" | cut -d' ' -f1)
[ ${#want} = 64 ] || stop "cannot read the installed boot image"
if [ "$(sha256sum "$b" 2>/dev/null | cut -d' ' -f1)" != "$want" ]; then
	[ ! -e "$b" ] || mv "$b" "$b.$(date +%s)"
	T=120 timeout 120 adb exec-out "su -c 'cat /dev/block/by-name/boot$slot'" > "$b" < /dev/null
	[ "$(sha256sum "$b" | cut -d' ' -f1)" = "$want" ] || stop "the backup of the installed boot image is not complete"
fi
echo "Backup: $b, sha256 $want"
OUT=$OUT "$H/phone-check.sh" before || stop "no logs of the installed kernel"

echo "Starting #$new from RAM. If the phone hangs: hold the power button, the installed kernel comes back."
timeout 30 adb reboot bootloader
for _ in $(seq 60); do [ -n "$(timeout 5 fastboot devices)" ] && break; sleep 1; done
timeout 20 fastboot getvar product 2>&1 | grep -q redwood || stop "fastboot does not see a redwood; hold the power button to go back"
timeout 120 fastboot boot "$IMG" || stop "fastboot could not start it; hold the power button to go back"
for _ in $(seq 180); do [ "$(T=5 ph getprop sys.boot_completed 2>/dev/null)" = 1 ] && break; sleep 1; done
now=$(ph uname -r -v); echo "Running: $now"
[[ "$now" == "$REL #$new "* ]] || stop "not up as #$new. Let the installed kernel start, then: phone-check.sh crash"
sleep 30; OUT=$OUT "$H/phone-check.sh" after
