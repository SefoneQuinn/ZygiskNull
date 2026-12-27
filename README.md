# Zygisk Null

By Selena.

## Steps to Install this Module 
- Install Magisk [Magisk](https://github.com/topjohnwu/magisk/releases)
- Install Zygisk Companion <br> from listed but not Limited to [ZygiskNext](https://github.com/Dr-TSNG/ZygiskNext),[ReZygisk](https://github.com/PerformanC/ReZygisk), [YukiZygisk](https://github.com/Rouyashiki/YukiZygisk), [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)
- Launch Magisk and Move to Modules Tab
- Click on the '+' on the page and Select the Zygisk Companion, and once flashing is complete, Reboot the Device
- Once the device has Rebooted, Reopen the Magisk Manager and select [This](https://github.com/SefoneQuinn/ZygiskNull) module and let it flash, Upon Competition, Reboot the Device
- Once Device has Rebooted, Use CLI with [Termux](https://play.google.com/store/apps/details?id=com.termux) with root or Adb Interface like [platform-tool](https://developer.android.com/tools/releases/platform-tools) for regular shell access with CLI or [AYA](https://aya.liriliri.io/) for root shell access with CLI or even something Simple like Zarchiver File Manager with root access. 
- Browse the File from <PATH> defined in the config below
- Open the Config file from the disk and Edit the values from 0 to 1,for the ones you wanna hide

## About
Per app hardware hiding. Works with Magisk Zygisk, Zygisk Next, ReZygisk, NeoZygisk, NyaZygisk.

Config: `/data/local/tmp/zygisknull.xml` (1=hide, 0=real value, all 0 by default).
Scope: `<broad>1</broad>` = all apps. `<broad>0</broad>` + `<package>...</package>` = only those apps.

| Tag | Effect when 1 |
|---|---|
| `sensors` | returns empty list |
| `features` | sets `hasSystemFeature=false` |
| `codecs` | returns empty media codecs |
| `usb` | returns USB not supported/empty list |
| `camera` | returns empty Camera1/2 API |
| `drm` | returns empty MediaDrm properties including HDCP, Security Level, Vendor, Algorithm, Version |
| `gps` | sets/returns empty gps provider |
| `cpu_rev` | returns some generic data instead of real value |
| `manufacturer` | generic Build.MANUFACTURER/BRAND/PRODUCT/DEVICE |
| `gl_ext` | returns empty GL_EXTENSIONS/GL_VENDOR/EGL strings |
| `inputs` | returns empty InputDevice IDs |
| `audio` | audio codec/amplifier as `unknown` [Parked] |
| `charger` | charger/PMIC identity as `unknown` |
| `android` | android version as `<version>`|

Off: `setprop zygisknull.enable 0` or 
`setprop persist.zygisknull.enable 0`.

Build: `ZN_TOOLS=/path/to/toolchain PATH=/usr/lib/jvm/jdk-11/bin:$PATH bash build.sh`
