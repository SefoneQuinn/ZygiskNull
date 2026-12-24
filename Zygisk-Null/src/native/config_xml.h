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

// Config path. The root companion reads it because zygote cannot.
#define ZN_XML_PATH "/data/local/tmp/zygisknull.xml"
#define ZN_XML_MAX  32768

// Parse XML text into enabled feature bits.
extern "C" uint16_t zygisknull_xml_parse(const char *data, size_t len);

// Read ZN_XML_PATH and parse it.
extern "C" uint16_t zygisknull_xml_load_flags(void);
