// Reads the config XML into feature bits. Comments and unknown tags are ignored.

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <errno.h>
#include <android/log.h>
#include "config_xml.h"

#define ZN_TAG "ZygiskNull"

struct feat_entry {
    const char *tag;
    uint16_t bit;
    const char *label;
};

static const struct feat_entry FEATURES[] = {
    { "sensors",      FEAT_NO_SENSORS,       "sensors" },
    { "features",     FEAT_NO_FEATURES,      "features" },
    { "codecs",       FEAT_NO_CODECS,        "codecs" },
    { "usb",          FEAT_NO_USB,           "usb" },
    { "camera",       FEAT_NO_CAMERA,        "camera" },
    { "drm",          FEAT_NO_DRM,           "drm" },
    { "gps",          FEAT_NO_GPS,           "gps" },
    { "cpu_rev",      FEAT_NO_CPU_REV,       "cpu_rev" },
    { "manufacturer", FEAT_NO_MANUFACTURER,  "manufacturer" },
    { "gl_ext",       FEAT_NO_GL_EXT,        "gl_ext" },
    { "inputs",       FEAT_NO_INPUTS,        "inputs" },
    { "audio",        FEAT_NO_AUDIO,         "audio" },
    { "charger",      FEAT_NO_CHARGER,       "charger" },
    { NULL, 0, NULL }
};

static char *trim_ws(char *s) {
    while (*s && isspace((unsigned char) *s)) s++;
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char) s[n - 1])) s[--n] = 0;
    return s;
}

static int parse_bool(const char *s) {
    if (!s) return -1;
    if (strcmp(s, "1") == 0 || strcasecmp(s, "true") == 0 ||
        strcasecmp(s, "yes") == 0 || strcasecmp(s, "on") == 0) return 1;
    if (strcmp(s, "0") == 0 || strcasecmp(s, "false") == 0 ||
        strcasecmp(s, "no") == 0 || strcasecmp(s, "off") == 0) return 0;
    return -1;
}

// Strip XML comments and declarations in place.
static void strip_comments(char *buf) {
    char *p = buf;
    while ((p = strstr(p, "<!--")) != NULL) {
        char *end = strstr(p + 4, "-->");
        if (!end) { *p = 0; break; }
        memmove(p, end + 3, strlen(end + 3) + 1);
    }
    p = buf;
    while ((p = strstr(p, "<?")) != NULL) {
        char *end = strstr(p + 2, "?>");
        if (!end) { *p = 0; break; }
        memmove(p, end + 2, strlen(end + 2) + 1);
    }
}

extern "C" uint16_t zygisknull_xml_parse(const char *data, size_t len) {
    if (!data || len == 0) {
        __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
                "config is empty");
        return 0;
    }
    if (len >= ZN_XML_MAX) len = ZN_XML_MAX - 1;

    static char buf[ZN_XML_MAX];
    memcpy(buf, data, len);
    buf[len] = 0;
    strip_comments(buf);

    uint16_t flags = 0;
    char *cursor = buf;
    while ((cursor = strchr(cursor, '<')) != NULL) {
        char *gt = strchr(cursor + 1, '>');
        if (!gt) break;
        *gt = 0;
        char *tag = trim_ws(cursor + 1);
        if (tag[0] == '/' || tag[0] == '!' || tag[0] == '?') {
            cursor = gt + 1;
            continue;
        }
        char *space = strpbrk(tag, " \t\r\n/");
        if (space) *space = 0;

        const struct feat_entry *feat = NULL;
        for (int i = 0; FEATURES[i].tag; i++) {
            if (strcasecmp(tag, FEATURES[i].tag) == 0) {
                feat = &FEATURES[i];
                break;
            }
        }
        cursor = gt + 1;

        if (!feat) continue;
        char *close = strstr(cursor, "</");
        if (!close) break;
        *close = 0;
        char *value = trim_ws(cursor);
        int enabled = parse_bool(value);
        if (enabled < 0) {
            __android_log_print(ANDROID_LOG_WARN, ZN_TAG,
                    "ignoring %s with value %s",
                    tag, value);
        } else if (enabled) {
            flags |= feat->bit;
        }
        char *end_gt = strchr(close + 2, '>');
        if (!end_gt) break;
        cursor = end_gt + 1;
    }

    char active[512] = {0};
    size_t off = 0;
    for (int i = 0; FEATURES[i].tag; i++) {
        if (flags & FEATURES[i].bit) {
            int w = snprintf(active + off, sizeof(active) - off, "%s%s",
                    off ? "," : "", FEATURES[i].label);
            if (w <= 0 || (size_t) w >= sizeof(active) - off) break;
            off += (size_t) w;
        }
    }
    __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
            "config loaded, enabled: %s",
            off ? active : "none");
    return flags;
}

extern "C" uint16_t zygisknull_xml_load_flags(void) {
    FILE *f = fopen(ZN_XML_PATH, "re");
    if (!f) {
        __android_log_print(ANDROID_LOG_WARN, ZN_TAG,
                "could not read config");
        return 0;
    }
    static char buf[ZN_XML_MAX];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    return zygisknull_xml_parse(buf, n);
}
