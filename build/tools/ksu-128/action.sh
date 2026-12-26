#!/system/bin/sh
# KernelSU action button: show the state and save a report
M=${0%/*}; F=/sdcard/Download/redwood-128-report.txt
{
	uname -a
	echo "touch driver: $(cat /sys/module/goodix_berlin_core/version 2>/dev/null || echo 'old one')"
	cat "$M/log.txt"
	dmesg | grep -iE 'goodix|redwood-128|ghost|charger mode' | tail -n 200
} > "$F" 2>&1
head -n 12 "$F"
echo "Ghost resets since start: $(grep -c 'resetting the chip' "$F")"
echo "Saved: Download/redwood-128-report.txt"
