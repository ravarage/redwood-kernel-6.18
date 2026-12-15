#!/bin/bash
# clear-bcb.sh: "adb reboot bootloader" leaves bootonce-bootloader in misc and nothing erases it; later starts can end in fastboot
H=$(dirname "$(readlink -f "$0")"); S=${1:-${ADB_SERIAL:?set ADB_SERIAL}}; exec </dev/null
timeout 10 adb -s $S push "$H/clear-bcb-phone.sh" /data/local/tmp/clear-bcb.sh >/dev/null && timeout 15 adb -s $S shell "su -c 'sh /data/local/tmp/clear-bcb.sh'" | sed 's/^/misc: /'
