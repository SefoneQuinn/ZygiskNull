#!/sbin/sh
# Remove the saved settings when the module is uninstalled.
UI_DIR=${0%/*}
rm -f /data/local/tmp/zygisknull.xml /data/local/tmp/zygisknull.xml.tmp /data/local/tmp/applicationbounder.xml
rm -f /data/adb/zygisknull/policy.conf /data/adb/zygisknull/proxy.conf /data/adb/zygisknull/hwspoof.conf
rmdir /data/adb/zygisknull 2>/dev/null || true
