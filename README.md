# Zygisk Null

By Selena. arm64 only.

Per app hardware hiding. Works with Magisk Zygisk, Zygisk Next, ReZygisk, NeoZygisk, NyaZygisk.

Config: `/data/local/tmp/zygisknull.xml` (1=hide, 0=real value, all 0 by default).
Scope: `<broad>1</broad>` = all apps. `<broad>0</broad>` + `<package>...</package>` = only those apps.

| Tag | Effect when 1 |
|---|---|
| `sensors` | empty sensor list |
| `features` | `hasSystemFeature=false` |
| `codecs` | 0 media codecs |
| `usb` | empty USB device/accessory lists |
| `camera` | no Camera2/Camera1 API |
| `drm` | empty MediaDrm properties |
| `gps` | no location providers |
| `cpu_rev` | generic CPU/SoC identity |
| `manufacturer` | generic Build.MANUFACTURER/BRAND/PRODUCT/DEVICE |
| `gl_ext` | empty GL_EXTENSIONS/GL_VENDOR/EGL strings |
| `inputs` | no InputDevice IDs |
| `audio` | audio codec/amplifier as `unknown` |
| `charger` | charger/PMIC identity as `unknown` |

Off: `setprop zygisknull.enable 0` or `setprop persist.zygisknull.enable 0`.
Log: `logcat -s ZygiskNull`.

Build: `ZN_TOOLS=/path/to/toolchain PATH=/usr/lib/jvm/jdk-11/bin:$PATH bash build.sh`
