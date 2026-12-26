#!/system/bin/sh
# Changes the running Goodix driver for the fixed one after boot. Nothing permanent: a restart without this module is
# the old state. If anything goes wrong the old driver is loaded again and the module switches itself off.
M=${0%/*}; X=${RW_ROOT:-}; LOG=$M/log.txt
DRV=$X/sys/bus/spi/drivers/goodix-berlin-spi
PKG=/vendor/etc/redwood_618/modules-alt	# the kernel swaps in its own embedded copy for files from here
B=${RW_BIN:-/system/bin}	# not busybox: these load by file, which the embedded copies need
say() { echo "$(date '+%F %T') $*" >> "$LOG"; echo "redwood-128: $*" > $X/dev/kmsg; }
bound() { ls -d "$DRV"/spi* >/dev/null 2>&1; }
off() { touch "$M/disable"; rm -f "$M/trying"; sync; say "$*"; }
unload() { $B/rmmod goodix_berlin_spi 2>>"$LOG"; $B/rmmod goodix_berlin_core 2>>"$LOG"; ! grep -q '^goodix_berlin_' $X/proc/modules; }
load() { $B/insmod "$1" 2>>"$LOG"; $B/insmod "$2" 2>>"$LOG"; sleep 1; bound; }

: > "$LOG"
if [ -e "$M/trying" ]; then
	off "the last start did not finish: module switched off, old touch driver stays"
	exit 0
fi
[ "$($B/uname -r)" = 6.18.39-4k-g0ad52ee4b5df ] || { say "other kernel, nothing done"; exit 0; }
until [ "$($B/getprop sys.boot_completed)" = 1 ]; do sleep 2; done
sleep ${RW_WAIT:-15}
bound || { say "no Goodix panel in use, touch left alone"; exit 0; }
[ -r "$PKG/goodix_berlin_core.ko" ] || [ -n "$X" ] || { say "no way back to the old driver, touch left alone"; exit 0; }

touch "$M/trying"; sync
echo redwood128 > $X/sys/power/wake_lock	# the panel must stay powered during the change
if unload && load "$M/touch_core.ko" "$M/touch_spi.ko"; then
	say "new touch driver is running ($(cat $X/sys/module/goodix_berlin_core/version 2>/dev/null))"
	echo redwood128 > $X/sys/power/wake_unlock
	sleep ${RW_WAIT:-15}
	rm -f "$M/trying"; sync
	exit 0
fi
say "new touch driver did not start, going back"
unload
if load "$PKG/goodix_berlin_core.ko" "$PKG/goodix_berlin_spi.ko"; then
	off "old touch driver is back, module switched off"
	echo redwood128 > $X/sys/power/wake_unlock
	exit 0
fi
off "no touch driver: restarting with the module switched off"
sleep 2
$B/reboot
