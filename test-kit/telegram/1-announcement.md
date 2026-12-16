**Linux 6.18 for redwood: public test build #118**

POCO X5 Pro 5G / Redmi Note 12 Pro Speed (redwood) now has a test build of the **Linux 6.18** kernel, running on **DerpFest (Android 17)**. The stock kernel is 5.4, which is several years older.

**This is a TEST build.** It works as a daily driver on the developer's phone, but it has only run on one phone so far. Your reports decide when it becomes a release.

**What works**
• Calls, VoLTE, mobile data on both SIMs, Wi-Fi, Bluetooth
• All 4 cameras, video recording, flash
• Display 60/120 Hz, AOD, fingerprint
• 67 W fast charging (pauses when hot, resumes after cooling)
• Speakers, mics, NFC, vibration, sensors
• KernelSU-Next root built in
• Widevine L1

**Easy to try, easy to undo**
Switching between 6.18 and 5.4 is one zip in recovery (about 2 min each way). Only the kernel changes: your apps, data and settings stay. No wipe.

**Wanted most**
• Phones with a **FocalTech** touch panel (never tested yet)
• Phones with a **replaced screen**
• Full-day battery and stability reports
• IR blaster and 3.5 mm headset (not confirmed yet)

**Known issues**
• Do not power off with a charger plugged in (use Restart): the charging-while-off mode can loop. Fix: unplug, Power + Vol− to fastboot, `fastboot reboot`.
• Phantom touches can happen on some replacement screens. Please report them.

**Download (ROM + kernel + guide):** https://drive.google.com/drive/folders/17ycuVoEeZASnG2TDtv2N6J6BGyD8sOk4?usp=sharing
**Install guide:** 📌 pinned post
**Report bugs:** use the template in the pinned post, with logs.

Not responsible for anything you do to your phone. Read the guide first and keep the 5.4 image at hand.
