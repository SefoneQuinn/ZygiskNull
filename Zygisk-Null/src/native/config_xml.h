#pragma once
#include <stdint.h>
#include <stddef.h>

// One bit per config switch.
#define FEAT_NO_SENSORS       0x0001u
#define FEAT_NO_FEATURES      0x0002u
#define FEAT_NO_CODECS        0x0004u
#define FEAT_NO_USB           0x0008u
#define FEAT_NO_CAMERA        0x0080u
#define FEAT_NO_DRM           0x0100u
#define FEAT_NO_GPS           0x0200u
#define FEAT_NO_CPU_REV       0x0400u
#define FEAT_NO_MANUFACTURER  0x0800u
#define FEAT_NO_GL_EXT        0x1000u
#define FEAT_NO_INPUTS        0x2000u
#define FEAT_NO_AUDIO         0x4000u
#define FEAT_NO_CHARGER       0x8000u

// Safety switches. 1 leaves that group alone, 0 hooks it like any other app.
#define ZN_SAFETY_LAUNCHER   0x0001u
#define ZN_SAFETY_MEDIA      0x0002u
#define ZN_SAFETY_CONTACTS   0x0004u
#define ZN_SAFETY_PROVIDERS  0x0008u
#define ZN_SAFETY_DEFAULT    (ZN_SAFETY_LAUNCHER | ZN_SAFETY_MEDIA | \
                              ZN_SAFETY_CONTACTS | ZN_SAFETY_PROVIDERS)

// Config path. The root companion reads it because zygote cannot.
#define ZN_XML_PATH "/data/local/tmp/zygisknull.xml"
#define ZN_XML_MAX  32768

#define ZN_MAX_PACKAGES 64
#define ZN_PKG_MAX      256

struct zygisknull_config {
    uint16_t flags;
    uint16_t safety;
    int broad;                             // 1 = all apps, 0 = listed packages only
    int pkg_count;
    char launcher[ZN_PKG_MAX];             // cached home app
    char pkgs[ZN_MAX_PACKAGES][ZN_PKG_MAX];
};

// Parse XML text into feature bits and package scope.
void zygisknull_xml_parse(const char *data, size_t len, struct zygisknull_config *cfg);

// Read ZN_XML_PATH and parse it.
void zygisknull_xml_load(struct zygisknull_config *cfg);

// Whether this package is in scope.
int zygisknull_xml_targets(const struct zygisknull_config *cfg, const char *pkg);

// Whether a safety switch leaves this package alone.
int zygisknull_safety_skip(const struct zygisknull_config *cfg,
        const char *pkg, const char **label);
