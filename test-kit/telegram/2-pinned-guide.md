📌 **How to test Linux 6.18 (build #118)**

**You need**
• redwood (POCO X5 Pro 5G / Redmi Note 12 Pro Speed), unlocked bootloader
• DerpFest **20261212**, build number `1797095764`
  Check: `adb shell getprop ro.build.version.incremental`
• A PC with adb + fastboot, a USB cable, battery > 50 %

**Download:** https://drive.google.com/drive/folders/17ycuVoEeZASnG2TDtv2N6J6BGyD8sOk4?usp=sharing
Check the files: `sha256sum -c SHA256SUMS`
The full guide is `README-TEST.pdf` in the kit. Read it once.

**0. Not on DerpFest 20261212 yet?**
Install the ROM from `1-rom/`. This is a clean install and erases data. Steps are in the guide, section 0.

**1. Switch to 6.18**
```
adb reboot sideload
adb sideload switch-to-6.18-20261216b.zip
```
Then **Reboot system now**.
Check: About phone > Kernel version ends with `#118`.

**2. Back to 5.4 (any time)**
```
adb reboot sideload
adb sideload switch-to-5.4-20261216b.zip
```
The zips check the phone and ROM build first. If anything doesn't match they print STOPPED and write nothing.

**3. Stuck / bootloop**
Unplug the cable. Hold **Power + Volume down** until fastboot shows, then:
```
fastboot getvar current-slot
fastboot flash boot_a boot-5.4-20261216b.img
fastboot reboot
```
(use `boot_b` if the slot is b). You're back on 5.4 with all your data.
⚠️ Never choose Factory reset / Format data in recovery. Never flash anything except `boot`.

**4. Don't**
• Power off while a charger is plugged in (use Restart)
• Accept a ROM OTA while on 6.18: switch to 5.4 first

**5. Report a bug**
Run `3-logs/collect-logs.sh` (Windows: `collect-logs.bat`) right after the problem. Allow root for Shell. Zip the folder and send it with the bug template.
