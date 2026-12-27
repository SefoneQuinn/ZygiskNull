# Zygisk Null

By Selena.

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
