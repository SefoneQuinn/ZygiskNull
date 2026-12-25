// Reads the config XML into feature bits and package scope. Comments and unknown tags are ignored.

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
    bool safety;
};

static const struct feat_entry SAFETY[] = {
    { "launcher-safety",          ZN_SAFETY_LAUNCHER,   "launcher",  true },
    { "media-provider-safety",    ZN_SAFETY_MEDIA,      "media",     true },
    { "contacts-provider-safety", ZN_SAFETY_CONTACTS,   "contacts",  true },
    { "system-providers-safety",  ZN_SAFETY_PROVIDERS,  "providers", true },
    { NULL, 0, NULL, false }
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
    { "charger",      FEAT_NO_CHARGER,       "charger",   false },
    { NULL, 0, NULL, false }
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

static void add_packages(struct zygisknull_config *cfg, char *value) {
    char *p = value;
    while (*p && cfg->pkg_count < ZN_MAX_PACKAGES) {
        while (*p && (isspace((unsigned char) *p) || *p == ',')) p++;
        char *start = p;
        while (*p && !isspace((unsigned char) *p) && *p != ',') p++;
        if (p > start) {
            size_t n = (size_t) (p - start);
            if (n >= ZN_PKG_MAX) n = ZN_PKG_MAX - 1;
            memcpy(cfg->pkgs[cfg->pkg_count], start, n);
            cfg->pkgs[cfg->pkg_count][n] = 0;
            cfg->pkg_count++;
        }
    }
}

void zygisknull_xml_parse(const char *data, size_t len, struct zygisknull_config *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->broad = 1;
    cfg->safety = ZN_SAFETY_DEFAULT;
    if (!data || len == 0) {
        __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
                "config is empty");
        return;
    }
    if (len >= ZN_XML_MAX) len = ZN_XML_MAX - 1;

    static char buf[ZN_XML_MAX];
    memcpy(buf, data, len);
    buf[len] = 0;
    strip_comments(buf);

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
        for (int i = 0; SAFETY[i].tag; i++) {
            if (strcasecmp(tag, SAFETY[i].tag) == 0) {
                feat = &SAFETY[i];
                break;
            }
        }
        if (!feat) for (int i = 0; FEATURES[i].tag; i++) {
            if (strcasecmp(tag, FEATURES[i].tag) == 0) {
                feat = &FEATURES[i];
                break;
            }
        }
        cursor = gt + 1;

        char *close = strstr(cursor, "</");
        if (!close) break;
        if (memchr(cursor, '<', (size_t) (close - cursor)) != NULL) {
            continue;  // container tag, no value of its own
        }
        *close = 0;
        char *value = trim_ws(cursor);

        if (strcasecmp(tag, "broad") == 0) {
            int broad = parse_bool(value);
            if (broad >= 0) cfg->broad = broad;
            else __android_log_print(ANDROID_LOG_WARN, ZN_TAG,
                    "ignoring broad with value %s", value);
        } else if (strcasecmp(tag, "current-launcher") == 0) {
            size_t n = strlen(value);
            if (n >= sizeof(cfg->launcher)) n = sizeof(cfg->launcher) - 1;
            memcpy(cfg->launcher, value, n);
            cfg->launcher[n] = 0;
        } else if (strcasecmp(tag, "package") == 0) {
            add_packages(cfg, value);
        } else if (feat) {
            int enabled = parse_bool(value);
            if (enabled < 0) {
                __android_log_print(ANDROID_LOG_WARN, ZN_TAG,
                        "ignoring %s with value %s",
                        tag, value);
            } else if (feat->safety) {
                if (enabled) cfg->safety |= feat->bit;
                else cfg->safety &= (uint16_t) ~feat->bit;
            } else if (enabled) {
                cfg->flags |= feat->bit;
            }
        }

        char *end_gt = strchr(close + 2, '>');
        if (!end_gt) break;
        cursor = end_gt + 1;
    }

    char active[512] = {0};
    size_t off = 0;
    for (int i = 0; FEATURES[i].tag; i++) {
        if (cfg->flags & FEATURES[i].bit) {
            int w = snprintf(active + off, sizeof(active) - off, "%s%s",
                    off ? "," : "", FEATURES[i].label);
            if (w <= 0 || (size_t) w >= sizeof(active) - off) break;
            off += (size_t) w;
        }
    }
    __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
            "config loaded, enabled: %s",
            off ? active : "none");
}

void zygisknull_xml_load(struct zygisknull_config *cfg) {
    FILE *f = fopen(ZN_XML_PATH, "re");
    if (!f) {
        if (cfg) memset(cfg, 0, sizeof(*cfg));
        __android_log_print(ANDROID_LOG_WARN, ZN_TAG,
                "could not read config");
        return;
    }
    static char buf[ZN_XML_MAX];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    zygisknull_xml_parse(buf, n, cfg);
}

int zygisknull_xml_targets(const struct zygisknull_config *cfg, const char *pkg) {
    if (!cfg) return 0;
    if (cfg->broad) return 1;
    if (!pkg || pkg[0] == 0) return 0;
    for (int i = 0; i < cfg->pkg_count; i++) {
        if (strcmp(cfg->pkgs[i], pkg) == 0) return 1;
    }
    return 0;
}
