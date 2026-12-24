#!/sbin/sh
# Zygisk Null installer

SKIPUNZIP=0

ui_print "- Zygisk Null v1.0 (arm64)"
ui_print "- Works with Magisk Zygisk, Zygisk Next, ReZygisk, NeoZygisk, NyaZygisk"

set_perm_recursive "$MODPATH" 0 0 0755 0644

XML_DIR=/data/local/tmp
XML_FILE=$XML_DIR/zygisknull.xml
if [ -f "$XML_FILE" ]; then
  ui_print "- keeping existing config"
else
  mkdir -p "$XML_DIR"
  if [ -f "$XML_DIR/applicationbounder.xml" ]; then
    cp -f "$XML_DIR/applicationbounder.xml" "$XML_FILE.tmp"
    ui_print "- migrated old settings"
  elif [ -f "$MODPATH/config.xml" ]; then
    cp -f "$MODPATH/config.xml" "$XML_FILE.tmp"
  else
    {
      printf '<?xml version="1.0" encoding="utf-8"?>\n<zygisknull>\n'
      for k in sensors features codecs usb camera drm gps cpu_rev manufacturer gl_ext inputs audio charger; do
        printf '  <%s>0</%s>\n' "$k" "$k"
      done
      printf '</zygisknull>\n'
    } > "$XML_FILE.tmp"
  fi
  chmod 666 "$XML_FILE.tmp"
  mv -f "$XML_FILE.tmp" "$XML_FILE"
  ui_print "- created config with all values 0"
fi
rm -f "$MODPATH/config.xml"

ui_print "- $XML_FILE (1=hide, 0=real)"
ui_print "- off: setprop zygisknull.enable 0"
ui_print "- log: logcat -s ZygiskNull"
