#!/sbin/sh
# Zygisk Null v1.1 installer

SKIPUNZIP=0

ui_print "- Zygisk Null v1.1 (arm64)"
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
      printf '  <broad>1</broad>\n'
      printf '  <current-launcher></current-launcher>\n'
      for k in launcher-safety media-provider-safety contacts-provider-safety system-providers-safety; do
        printf '  <%s>1</%s>\n' "$k" "$k"
      done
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

# Add entries from newer builds without changing any saved values.
add_entry() {
  key="$1"
  line="$2"
  grep -q "<$key>" "$XML_FILE" && return 0
  tmp="$XML_FILE.add.tmp"
  if awk -v line="$line" '{ if ($0 ~ /<\/zygisknull>/) print line; print }' "$XML_FILE" > "$tmp"; then
    mv -f "$tmp" "$XML_FILE"
    chmod 666 "$XML_FILE"
  fi
  rm -f "$tmp"
}

add_entry current-launcher '  <current-launcher></current-launcher> <!-- cached home app, refreshed on reboot -->'
add_entry launcher-safety '  <launcher-safety>1</launcher-safety>  <!-- 1=skip launcher, 0=hook it -->'
add_entry media-provider-safety '  <media-provider-safety>1</media-provider-safety> <!-- 1=skip media/storage providers, 0=hook them -->'
add_entry contacts-provider-safety '  <contacts-provider-safety>1</contacts-provider-safety> <!-- 1=skip contacts providers, 0=hook them -->'
add_entry system-providers-safety '  <system-providers-safety>1</system-providers-safety> <!-- 1=skip other AOSP providers, 0=hook them -->'

rm -f "$MODPATH/config.xml"

ui_print "- $XML_FILE (1=hide, 0=real)"
ui_print "- off: setprop zygisknull.enable 0"
ui_print "- log: logcat -s ZygiskNull"
