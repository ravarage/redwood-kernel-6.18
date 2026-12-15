#!/bin/bash
# flash-boot-a.sh <boot.img> <sha256 expected in boot_a now>: write boot_a only, after checks, then boot and read back
set -u; exec </dev/null 2>&1; S=${ADB_SERIAL:?set ADB_SERIAL}; I=$1; OLD=$2; SZ=$(stat -c %s "$I"); NEW=$(sha256sum "$I" | cut -c1-64); INC=1797095764
con(){ adb kill-server; adb start-server; } >/dev/null 2>&1
up(){ sleep 20; for i in $(seq 14); do con; sleep 6; [ "$(timeout 5 adb -s $S shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && return 0; done; return 1; }
sum(){ timeout 30 adb -s $S shell "su -c 'head -c $SZ /dev/block/by-name/boot_a | sha256sum'" | cut -c1-64; }
timeout 5 adb -s $S shell true 2>/dev/null || up
st=$(timeout 15 adb -s $S shell 'echo call=$(dumpsys telephony.registry | grep -c "mCallState=[12]") slot=$(getprop ro.boot.slot_suffix) inc=$(getprop ro.build.version.incremental)'); cur=$(sum); echo "$st boot_a=$cur"
[[ "$st" == *"call=0 slot=_a inc=$INC"* && "$cur" == "$OLD" ]] || { echo "PRECHECK FAILED, nothing written"; exit 1; }
timeout 20 adb -s $S reboot bootloader; adb kill-server; for i in $(seq 40); do fastboot devices | grep -q $S && break; sleep 1; done
slot=$(timeout 15 fastboot -s $S getvar current-slot 2>&1 | grep -m1 current-slot:); echo "$slot"; for i in 1 2 3 4 5 6 7 8 9 10; do [ "$slot" = "current-slot: a" ] && slot=$(timeout 15 fastboot -s $S getvar current-slot 2>&1 | grep -m1 current-slot:); done # garbled link, see FINDINGS 2026-12-13
[ "$slot" = "current-slot: a" ] || { echo "WRONG SLOT, nothing written"; timeout 20 fastboot -s $S reboot; exit 1; }
r=$(timeout 90 fastboot -s $S flash boot_a "$I" 2>&1); echo "$r"; [[ "$r" == *Finished* && "$r" != *FAILED* ]] || { echo "FLASH FAILED, phone left in fastboot"; exit 2; }
timeout 20 fastboot -s $S reboot; up || { echo "NO BOOT"; exit 3; }; bash "$(dirname "$0")/clear-bcb.sh" $S; got=$(sum); echo "readback $got"; [ "$got" = "$NEW" ] && echo "FLASH OK" || echo "READBACK DIFFERS"
