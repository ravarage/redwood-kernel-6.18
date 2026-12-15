#!/bin/sh
# collect-logs.sh: save everything needed for a redwood 6.18 bug report into one folder (Linux/macOS, adb on PATH).
# Run it right after the problem (or, after a crash/reboot, right after the phone is back). Needs root (KernelSU on 6.18).
D=redwood-logs-$(date +%Y%m%d-%H%M%S); mkdir -p "$D"
a() { adb shell "$1" > "$D/$2" 2>&1; }
r() { adb shell "su -c '$1'" > "$D/$2" 2>&1; }
adb wait-for-device
a 'uname -a; cat /proc/version; getprop ro.build.version.incremental; getprop ro.derpfest.build.version; getprop ro.boot.slot_suffix; getenforce; uptime' info.txt
r 'dmesg' dmesg.txt
r 'cat /sys/fs/pstore/* 2>/dev/null' last-crash-pstore.txt
a 'logcat -d -b all' logcat.txt
a 'cat /proc/bus/input/devices' input-devices.txt
a 'dumpsys battery; cat /sys/class/power_supply/battery/uevent' battery.txt
a 'dumpsys wifi | head -200' wifi.txt
a 'dumpsys telephony.registry | head -150' telephony.txt
r 'cat /sys/class/thermal/thermal_zone*/type | paste - ; cat /sys/class/thermal/thermal_zone*/temp' thermal.txt
echo "Saved in $D. Zip that folder and send it with a short note: what you did, what went wrong, and at what time."
