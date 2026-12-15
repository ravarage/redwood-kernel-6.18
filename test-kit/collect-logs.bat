@echo off
rem collect-logs.bat: save everything needed for a redwood 6.18 bug report (Windows, adb.exe in this folder or on PATH).
set D=redwood-logs-%RANDOM%
mkdir %D%
adb wait-for-device
adb shell "uname -a; cat /proc/version; getprop ro.build.version.incremental; getprop ro.derpfest.build.version; getprop ro.boot.slot_suffix; getenforce; uptime" > %D%\info.txt 2>&1
adb shell "su -c dmesg" > %D%\dmesg.txt 2>&1
adb shell "su -c 'cat /sys/fs/pstore/*'" > %D%\last-crash-pstore.txt 2>&1
adb shell "logcat -d -b all" > %D%\logcat.txt 2>&1
adb shell "cat /proc/bus/input/devices" > %D%\input-devices.txt 2>&1
adb shell "dumpsys battery; cat /sys/class/power_supply/battery/uevent" > %D%\battery.txt 2>&1
adb shell "dumpsys wifi | head -200" > %D%\wifi.txt 2>&1
adb shell "dumpsys telephony.registry | head -150" > %D%\telephony.txt 2>&1
echo Saved in %D%. Zip that folder and send it with a short note: what you did, what went wrong, and at what time.
