// Generic CPU identity used when cpu_rev is on.

#include <stdio.h>
#include <string.h>
#include <android/log.h>

#define ZN_TAG "ZygiskNull"

static const char *DEFAULT_CPUINFO =
    "processor\t: 0\n"
    "BogoMIPS\t: 38.40\n"
    "Features\t: fp asimd evtstrm aes pmull sha1 sha2 crc32 cpuid\n"
    "CPU implementer\t: 0x51\n"
    "CPU architecture: 8\n"
    "CPU variant\t: 0xd\n"
    "CPU part\t: 0x802\n"
    "CPU revision\t: 12\n"
    "\n"
    "processor\t: 1\n"
    "BogoMIPS\t: 38.40\n"
    "Features\t: fp asimd evtstrm aes pmull sha1 sha2 crc32 cpuid\n"
    "CPU implementer\t: 0x51\n"
    "CPU architecture: 8\n"
    "CPU variant\t: 0xd\n"
    "CPU part\t: 0x802\n"
    "CPU revision\t: 12\n"
    "\n"
    "Hardware\t: Qualcomm Technologies, Inc SDM845\n"
    "Revision\t: 0000\n"
    "Serial\t\t: 0000000000000000\n";

extern "C" void hw_conf_load(void) {
    // No-op placeholder.
}

extern "C" const char *hw_get_cpuinfo(size_t *out_len) {
    *out_len = strlen(DEFAULT_CPUINFO);
    return DEFAULT_CPUINFO;
}

extern "C" const char *hw_get_file_text(const char *path, size_t *out_len) {
    const char *s =
        strcmp(path, "/sys/devices/soc0/soc_id") == 0 ? "321\n" :
        strcmp(path, "/sys/devices/soc0/machine") == 0 ? "SDM845\n" :
        strcmp(path, "/sys/devices/soc0/revision") == 0 ? "1.0\n" : "0\n";
    *out_len = strlen(s);
    return s;
}

extern "C" int hw_get_prop_value(const char *name, char *out, size_t out_sz) {
    const char *v =
        strcmp(name, "ro.board.platform") == 0 ? "sdm845" :
        strcmp(name, "ro.soc.model") == 0 ? "SDM845" :
        strcmp(name, "ro.soc.manufacturer") == 0 ? "Qualcomm" :
        strcmp(name, "ro.hardware.chipname") == 0 ? "sdm845" :
        strncmp(name, "ro.hardware.", 12) == 0 ? "qcom" : "unknown";
    snprintf(out, out_sz, "%s", v);
    return 1;
}
