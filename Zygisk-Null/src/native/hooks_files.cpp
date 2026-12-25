// File and property rules. Audio and charger identity becomes "unknown".

#include <stdarg.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <android/log.h>

#define ZN_TAG "ZygiskNull"
#define ZN_VALUE "unknown\n"
#define ZN_VALUE_LEN 8

extern "C" int (*zygisknull_orig_prop_get)(const char *, char *);
extern "C" int (*zygisknull_orig_prop_cb)(const void *,
        void (*)(void *, const char *, const char *, uint32_t), void *);

extern "C" const char *hw_get_cpuinfo(size_t *out_len);
extern "C" const char *hw_get_file_text(const char *path, size_t *out_len);
extern "C" int hw_get_prop_value(const char *name, char *out, size_t out_sz);

extern int g_feat_cpu_rev;
extern int g_feat_gps;
extern int g_feat_inputs;
extern int g_feat_usb;
extern int g_feat_audio;
extern int g_feat_charger;

enum FileAction { FA_SPOOF, FA_DENY, FA_VALUE, FA_CONTENT_VALUE };

struct FileRule {
    int *enabled;
    FileAction action;
    const char *const *baselines;   // AOSP exact paths (may be NULL)
    const char *const *prefixes;    // dynamic path prefixes (may be NULL)
    const char *const *substrings;  // dynamic patterns (may be NULL)
    const char *scope;              // restrict substrings to this prefix
    bool enforce;
    bool identity_only;             // FA_CONTENT_VALUE: only sysfs identity attributes
};

struct PropRule {
    int *enabled;
    const char *const *baselines;
    const char *const *prefixes;
    int spoof_cpu;
    const char *replacement;        // NULL = empty string
    bool enforce;
};

// Standard paths first, then vendor paths
static const char *const CPU_BASE[] = {
    "/proc/cpuinfo", "/sys/devices/soc0/soc_id",
    "/sys/devices/soc0/machine", "/sys/devices/soc0/revision", nullptr
};
static const char *const CPU_PREFIX[] = { "/sys/devices/soc0/", nullptr };
static const char *const GPS_BASE[] = {
    "/proc/gps", "/proc/gps/status", "/proc/driver/gps", nullptr
};
static const char *const GPS_PREFIX[] = { "/proc/gps/", "/proc/driver/gps/", nullptr };
static const char *const INPUT_BASE[] = {
    "/proc/bus/input/devices", "/proc/bus/input/handlers", nullptr
};
static const char *const INPUT_PREFIX[] = { "/proc/bus/input/", nullptr };
static const char *const USB_BASE[] = {
    "/proc/bus/usb/devices", "/sys/bus/usb/devices", nullptr
};
static const char *const USB_PREFIX[] = { "/proc/bus/usb/", "/sys/bus/usb/devices/", nullptr };

static const char *const AUDIO_BASE[] = {
    "/proc/asound/cards", "/proc/asound/pcm", "/proc/asound/devices",
    "/proc/asound/oss/sndstat", "/sys/class/sound/card0/id", nullptr
};
static const char *const AUDIO_PREFIX[] = {
    "/proc/asound/", "/sys/class/sound/", "/sys/kernel/debug/asoc/",
    "/sys/kernel/debug/regmap/", nullptr
};
static const char *const AUDIO_SUBSTR[] = {
    "tfa98", "tfa989", "tfa987", "aw87", "aw88", "wcd93", "cs35",
    "rt56", "es83", "es921", "max98", "ak43", "tas25", "sipa",
    "cod30", "madera", "arizona", "sndcard", "speaker_amp", nullptr
};

static const char *const CHARGER_BASE[] = {
    "/sys/class/power_supply/battery/name",
    "/sys/class/power_supply/battery/manufacturer",
    "/sys/class/power_supply/battery/model_name",
    "/sys/class/power_supply/battery/charger_name",
    "/sys/class/power_supply/battery/charger_type",
    "/sys/class/power_supply/usb/name",
    "/sys/class/power_supply/ac/name", nullptr
};
static const char *const CHARGER_PREFIX[] = {
    "/sys/devices/platform/mt-pmic/", nullptr
};
static const char *const CHARGER_SUBSTR[] = {
    "charger", "pmic", "smb13", "smb23", "sm54", "sm57", "bq275",
    "bq256", "bq25", "bq27", "max77", "max20", "aw322", "cps40",
    "hl7227", "p9415", "rk826", "sc854", "sc8989", "sc85", "sy697",
    "et5904", "dio8018", "s2mpb", "mt63", nullptr
};
static const char *const PS_VALUE_SUBSTR[] = {
    "charger", "pmic", "manufacturer", "model_name", "name", nullptr
};
static const char *const SYS_IDENTITY_PREFIX[] = {
    "/sys/bus/", "/sys/class/sound/", "/sys/class/power_supply/",
    "/sys/devices/", nullptr
};
static const char *const IDENTITY_FILES[] = {
    "name", "uevent", "modalias", "id", "compatible",
    "manufacturer", "model_name", "charger_name", "charger_type",
    "device_name", "chip_id", "chip_name", nullptr
};

static const FileRule FILE_RULES[] = {
    // Existing rules
    { &g_feat_cpu_rev,   FA_SPOOF,          CPU_BASE,     CPU_PREFIX,          nullptr,              nullptr,                     true, false },
    { &g_feat_gps,       FA_DENY,           GPS_BASE,     GPS_PREFIX,          nullptr,              nullptr,                     true, false },
    { &g_feat_inputs,    FA_DENY,           INPUT_BASE,   INPUT_PREFIX,        nullptr,              nullptr,                     true, false },
    { &g_feat_usb,       FA_DENY,           USB_BASE,     USB_PREFIX,          nullptr,              nullptr,                     true, false },
    // Audio: replace identity with "unknown"
    { &g_feat_audio,     FA_VALUE,          AUDIO_BASE,   AUDIO_PREFIX,        nullptr,              nullptr,                     true, false },
    { &g_feat_audio,     FA_CONTENT_VALUE,  nullptr,      SYS_IDENTITY_PREFIX, AUDIO_SUBSTR,         nullptr,                     true, true  },
    // Charger / PMIC: replace identity with "unknown"
    { &g_feat_charger,   FA_VALUE,          CHARGER_BASE, CHARGER_PREFIX,      nullptr,              nullptr,                     true, false },
    { &g_feat_charger,   FA_VALUE,          nullptr,      nullptr,             PS_VALUE_SUBSTR,      "/sys/class/power_supply/",  true, false },
    { &g_feat_charger,   FA_CONTENT_VALUE,  nullptr,      SYS_IDENTITY_PREFIX, CHARGER_SUBSTR,       nullptr,                     true, true  },
};

static const char *const GPS_PROP_BASE[] = { nullptr };
static const char *const GPS_PROP_PREFIX[] = {
    "ro.gps.", "vendor.gps.", "persist.vendor.gps.",
    "ro.vendor.gps.", "init.svc.gps", nullptr
};
static const char *const CPU_PROP_BASE[] = {
    "ro.soc.model", "ro.soc.manufacturer", "ro.hardware.chipname",
    "ro.board.platform", nullptr
};
static const char *const CPU_PROP_PREFIX[] = { nullptr };
static const char *const AUDIO_PROP_BASE[] = {
    "ro.hardware.audio.primary", "ro.hardware.audio.output", nullptr
};
static const char *const AUDIO_PROP_PREFIX[] = {
    "ro.hardware.audio.", "ro.vendor.audio.", "vendor.audio.",
    "persist.vendor.audio.", "ro.audio.", nullptr
};
static const char *const CHARGER_PROP_BASE[] = {
    "ro.hardware.pmic", "ro.boot.charger", nullptr
};
static const char *const CHARGER_PROP_PREFIX[] = {
    "ro.vendor.pmic.", "vendor.pmic.", "ro.pmic.",
    "ro.charger.", "vendor.charger.", "persist.vendor.charger.", nullptr
};

static const PropRule PROP_RULES[] = {
    { &g_feat_gps,     GPS_PROP_BASE,     GPS_PROP_PREFIX,     0, nullptr,  true },
    { &g_feat_cpu_rev, CPU_PROP_BASE,     CPU_PROP_PREFIX,     1, nullptr,  true },
    { &g_feat_audio,   AUDIO_PROP_BASE,   AUDIO_PROP_PREFIX,   0, "unknown", true },
    { &g_feat_charger, CHARGER_PROP_BASE, CHARGER_PROP_PREFIX, 0, "unknown", true },
};

// utilities
static int starts_with(const char *s, const char *prefix) {
    return s && prefix && strncmp(s, prefix, strlen(prefix)) == 0;
}
static int in_exact(const char *s, const char *const *list) {
    if (!s || !list) return 0;
    for (int i = 0; list[i]; i++) if (strcmp(s, list[i]) == 0) return 1;
    return 0;
}
static int in_prefix(const char *s, const char *const *list) {
    if (!s || !list) return 0;
    for (int i = 0; list[i]; i++) if (starts_with(s, list[i])) return 1;
    return 0;
}
static int in_substr(const char *s, const char *const *list) {
    if (!s || !list) return 0;
    for (int i = 0; list[i]; i++) if (strcasestr(s, list[i])) return 1;
    return 0;
}
static const char *base_name(const char *path) {
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

// In-memory fd holding the replacement value.
static int make_fake_fd(const char *text, size_t len) {
    int fd = (int) syscall(__NR_memfd_create, "ab_value", 0);
    int write_fd = fd;
    int read_fd = fd;
    if (fd < 0) {
        int fds[2];
        if (pipe(fds) != 0) return -1;
        read_fd = fds[0];
        write_fd = fds[1];
    }
    size_t written = 0;
    while (written < len) {
        ssize_t n = write(write_fd, text + written, len - written);
        if (n <= 0) break;
        written += (size_t) n;
    }
    if (write_fd != read_fd) close(write_fd);
    if (fd >= 0 && lseek(fd, 0, SEEK_SET) == (off_t) -1) {
        close(fd);
        return -1;
    }
    return read_fd;
}

static int real_open(const char *path, int flags, mode_t mode) {
    return (int) syscall(__NR_openat, AT_FDCWD, path, flags, mode);
}
static int real_openat(int dirfd, const char *path, int flags, mode_t mode) {
    return (int) syscall(__NR_openat, dirfd, path, flags, mode);
}

// Checks sysfs content at open() time for chip names.
static bool content_matches(int fd, const char *const *patterns, char *sample, size_t sample_sz) {
    if (!patterns) return false;
    sample[0] = 0;
    char buf[513];
    ssize_t n = (ssize_t) syscall(__NR_read, fd, buf, sizeof(buf) - 1);
    if (n <= 0) return false;
    buf[n] = 0;
    size_t cp = (size_t) n < sample_sz - 1 ? (size_t) n : sample_sz - 1;
    memcpy(sample, buf, cp);
    sample[cp] = 0;
    return in_substr(buf, patterns) != 0;
}

// Trace of paths and properties opened while audio or charger is active.
static int diag_count = 0;
static int diag_prop_count = 0;
static int rule_log_count = 0;
static void diag_path(const char *path) {
    if (!path || diag_count >= 2500) return;
    if (!starts_with(path, "/sys/") && !starts_with(path, "/proc/")
            && !starts_with(path, "/data/user/0/")
            && !starts_with(path, "/data/data/")) return;
    diag_count++;
    __android_log_print(ANDROID_LOG_INFO, ZN_TAG, "opened %s", path);
}

static void diag_prop(const char *name) {
    if (!name || diag_prop_count >= 400) return;
    static const char *const DIAG_PROP_PAT[] = {
        "audio", "sound", "charger", "pmic", "i2c", "board",
        "soc", "platform", "hardware", "vendor", "radio", "boot", nullptr
    };
    if (!in_substr(name, DIAG_PROP_PAT)) return;
    diag_prop_count++;
    __android_log_print(ANDROID_LOG_INFO, ZN_TAG, "read property %s", name);
}

static void log_value(const char *path, const char *why, const char *sample) {
    if (rule_log_count >= 300) return;
    rule_log_count++;
    __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
            "set %s to unknown", path);
}

enum RuleResult { RR_NONE, RR_HANDLED_FD };

static RuleResult apply_file_rules(const char *path, int dirfd, int flags,
                                   mode_t mode, int *out_fd);

static RuleResult apply_file_rules(const char *path, int dirfd, int flags,
                                   mode_t mode, int *out_fd) {
    if (!path) return RR_NONE;
    if (g_feat_audio || g_feat_charger) diag_path(path);

    // Rules only touch /sys and /proc.
    if (!starts_with(path, "/sys/") && !starts_with(path, "/proc/")) return RR_NONE;

    const char *bn = base_name(path);
    bool identity = in_exact(bn, IDENTITY_FILES) != 0;

    for (size_t i = 0; i < sizeof(FILE_RULES) / sizeof(FILE_RULES[0]); i++) {
        const FileRule &r = FILE_RULES[i];
        if (!*r.enabled || !r.enforce) continue;

        bool hit = in_exact(path, r.baselines) || in_prefix(path, r.prefixes);
        if (!hit && r.substrings) {
            bool in_scope = !r.scope || starts_with(path, r.scope);
            if (in_scope && in_substr(path, r.substrings)) hit = true;
        }
        if (!hit) continue;

        if (r.action == FA_CONTENT_VALUE) {
            if (r.identity_only && !identity) continue;
            int fd = (dirfd == AT_FDCWD)
                    ? real_open(path, flags, mode)
                    : real_openat(dirfd, path, flags, mode);
            if (fd < 0) return RR_NONE;
            char sample[40];
            bool matched = content_matches(fd, r.substrings, sample, sizeof(sample));
            if (!matched) {
                // Not a chip name: keep the real file.
                *out_fd = fd;
                return RR_HANDLED_FD;
            }
            close(fd);
            log_value(path, "content", sample);
            int fake = make_fake_fd(ZN_VALUE, ZN_VALUE_LEN);
            *out_fd = fake >= 0 ? fake : (int) syscall(__NR_openat, AT_FDCWD, "/dev/null", O_RDONLY);
            return RR_HANDLED_FD;
        }
        if (r.action == FA_VALUE) {
            log_value(path, "path", nullptr);
            int fake = make_fake_fd(ZN_VALUE, ZN_VALUE_LEN);
            *out_fd = fake >= 0 ? fake : (int) syscall(__NR_openat, AT_FDCWD, "/dev/null", O_RDONLY);
            return RR_HANDLED_FD;
        }
        if (r.action == FA_SPOOF) {
            size_t len;
            const char *text = (strcmp(path, "/proc/cpuinfo") == 0)
                    ? hw_get_cpuinfo(&len) : hw_get_file_text(path, &len);
            int fd = make_fake_fd(text, len);
            if (fd >= 0) {
                __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
                        "set %s to a generic value", path);
                *out_fd = fd;
            } else {
                *out_fd = (int) syscall(__NR_openat, AT_FDCWD, "/dev/null", O_RDONLY);
            }
            return RR_HANDLED_FD;
        }
        __android_log_print(ANDROID_LOG_INFO, ZN_TAG, "hid %s", path);
        errno = ENOENT;
        *out_fd = -1;
        return RR_HANDLED_FD;
    }
    return RR_NONE;
}

static int finish_open(const char *path, int dirfd, int flags, mode_t mode) {
    int ruled = -1;
    RuleResult r = apply_file_rules(path, dirfd, flags, mode, &ruled);
    if (r == RR_HANDLED_FD) return ruled;
    return (dirfd == AT_FDCWD)
            ? real_open(path, flags, mode)
            : real_openat(dirfd, path, flags, mode);
}

extern "C" int zygisknull_open_hook(const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    return finish_open(path, AT_FDCWD, flags, mode);
}

extern "C" int zygisknull_openat_hook(int dirfd, const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    return finish_open(path, dirfd, flags, mode);
}

// Returns a fake fd with "unknown" when a path matches an audio or charger rule.
static const char *const ALL_CHIP_SUBSTR[] = {
    "tfa98", "tfa989", "tfa987", "aw87", "aw88", "wcd93", "cs35",
    "rt56", "es83", "es921", "max98", "ak43", "tas25", "sipa",
    "cod30", "madera", "arizona", "sndcard", "speaker_amp",
    "charger", "pmic", "smb13", "smb23", "sm54", "sm57", "bq275",
    "bq256", "bq25", "bq27", "max77", "max20", "aw322", "cps40",
    "hl7227", "p9415", "rk826", "sc854", "sc8989", "sc85", "sy697",
    "et5904", "dio8018", "s2mpb", "mt63", nullptr
};

extern "C" int zygisknull_fake_value_fd(const char *path) {
    if (!path || (!g_feat_audio && !g_feat_charger)) return -1;
    if (!starts_with(path, "/sys/") && !starts_with(path, "/proc/")) return -1;
    const char *bn = base_name(path);
    // Check any sysfs identity attribute, not just the short list.
    bool identity = in_exact(bn, IDENTITY_FILES) != 0 ||
                    starts_with(path, "/sys/bus/i2c/devices/") ||
                    starts_with(path, "/sys/devices/platform/mt-pmic/");
    for (size_t i = 0; i < sizeof(FILE_RULES) / sizeof(FILE_RULES[0]); i++) {
        const FileRule &r = FILE_RULES[i];
        if (!*r.enabled || !r.enforce) continue;
        if (r.action != FA_VALUE && r.action != FA_CONTENT_VALUE) continue;
        bool hit = in_exact(path, r.baselines) || in_prefix(path, r.prefixes);
        if (!hit && r.substrings) {
            bool in_scope = !r.scope || starts_with(path, r.scope);
            if (in_scope && in_substr(path, r.substrings)) hit = true;
        }
        if (!hit) continue;
        if (r.action == FA_CONTENT_VALUE) {
            if (r.identity_only && !identity) continue;
            int fd = real_open(path, O_RDONLY, 0);
            if (fd < 0) continue;
            char sample[40];
            bool matched = content_matches(fd, r.substrings, sample, sizeof(sample));
            close(fd);
            if (!matched) continue;
            log_value(path, "jni content", sample);
            return make_fake_fd(ZN_VALUE, ZN_VALUE_LEN);
        }
        log_value(path, "jni path", nullptr);
        return make_fake_fd(ZN_VALUE, ZN_VALUE_LEN);
    }
    // Catch vendor paths by chip name in the path or the file content.
    if (in_substr(path, ALL_CHIP_SUBSTR)) {
        log_value(path, "jni path-substr", nullptr);
        return make_fake_fd(ZN_VALUE, ZN_VALUE_LEN);
    }
    int fd = real_open(path, O_RDONLY, 0);
    if (fd >= 0) {
        char sample[40];
        bool matched = content_matches(fd, ALL_CHIP_SUBSTR, sample, sizeof(sample));
        close(fd);
        if (matched) {
            log_value(path, "jni content-all", sample);
            return make_fake_fd(ZN_VALUE, ZN_VALUE_LEN);
        }
    }
    return -1;
}

// Direct property read, bypassing our own hook.
static int real_prop_get(const char *name, char *value) {
    value[0] = 0;
    const prop_info *pi = __system_property_find(name);
    if (!pi) return 0;
    struct Ctx { char *out; size_t left; } ctx{ value, PROP_VALUE_MAX - 1 };
    __system_property_read_callback(pi, [](void *cookie, const char *,
                                          const char *v, uint32_t) {
        Ctx *c = (Ctx *) cookie;
        size_t n = strlen(v);
        if (n > c->left) n = c->left;
        memcpy(c->out, v, n);
        c->out[n] = 0;
        c->left -= n;
    }, &ctx);
    return (int) strlen(value);
}

// Replace property values that name an audio or charger chip.
static const char *const PROP_CHIP_SUBSTR[] = {
    "tfa98", "aw87", "aw88", "wcd93", "cs35", "tas25", "sipa",
    "smb13", "smb23", "bq275", "bq256", "max77", "sc854", "sc8989",
    "-charger", "_charger", "i2c_pmic", nullptr
};

static bool apply_prop_rules(const char *name, char *value, int *out_len) {
    for (size_t i = 0; i < sizeof(PROP_RULES) / sizeof(PROP_RULES[0]); i++) {
        const PropRule &r = PROP_RULES[i];
        if (!*r.enabled || !r.enforce) continue;
        bool hit = in_exact(name, r.baselines) || in_prefix(name, r.prefixes);
        // Leave ro.hardware alone.
        if (!hit || strcmp(name, "ro.hardware") == 0) continue;
        if (r.spoof_cpu) {
            char buf[PROP_VALUE_MAX];
            hw_get_prop_value(name, buf, sizeof(buf));
            size_t n = strlen(buf);
            if (n >= PROP_VALUE_MAX) n = PROP_VALUE_MAX - 1;
            memcpy(value, buf, n);
            value[n] = 0;
            if (out_len) *out_len = (int) n;
            return true;
        }
        const char *rep = r.replacement ? r.replacement : "";
        size_t n = strlen(rep);
        memcpy(value, rep, n + 1);
        __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
                "set property %s to %s", name, rep);
        if (out_len) *out_len = (int) n;
        return true;
    }
    if ((g_feat_audio || g_feat_charger) && strcmp(name, "ro.hardware") != 0
            && in_substr(value, PROP_CHIP_SUBSTR)) {
        __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
                "set property %s to unknown", name);
        memcpy(value, "unknown", 8);
        if (out_len) *out_len = 7;
        return true;
    }
    return false;
}

extern "C" int zygisknull_prop_get_hook(const char *name, char *value) {
    if (!name || !value) return 0;
    if (g_feat_audio || g_feat_charger) diag_prop(name);
    int real = zygisknull_orig_prop_get
            ? zygisknull_orig_prop_get(name, value)
            : real_prop_get(name, value);
    int len = 0;
    if (apply_prop_rules(name, value, &len)) return len;
    return real;
}

// Forwards the original callback so its serial and caching stay intact.
// Only the value buffer is copied and passed through the property rules.
static void prop_cb_forward(void *cookie, const char *name,
        const char *value, uint32_t serial) {
    char buf[PROP_VALUE_MAX];
    size_t n = strlen(value);
    if (n >= PROP_VALUE_MAX) n = PROP_VALUE_MAX - 1;
    memcpy(buf, value, n);
    buf[n] = 0;
    if (g_feat_audio || g_feat_charger) diag_prop(name);
    apply_prop_rules(name, buf, nullptr);
    struct Saved { void *cb; void *cookie; } s;
    memcpy(&s, cookie, sizeof(s));
    s.cb ? ((void (*)(void *, const char *, const char *, uint32_t)) s.cb)(
            s.cookie, name, buf, serial) : (void) 0;
}

// Callback variant of the property read hook.
extern "C" int zygisknull_prop_cb_hook(const void *pi,
        void (*callback)(void *, const char *, const char *, uint32_t), void *cookie) {
    if (!pi || !callback) return -1;
    if (zygisknull_orig_prop_cb) {
        void *saved[2] = { (void *) callback, cookie };
        return zygisknull_orig_prop_cb(pi, prop_cb_forward, saved);
    }
    char name[PROP_NAME_MAX];
    char value[PROP_VALUE_MAX];
    name[0] = 0;
    value[0] = 0;
    if (__system_property_read((const prop_info *) pi, name, value) != 0) return -1;
    if (g_feat_audio || g_feat_charger) diag_prop(name);
    apply_prop_rules(name, value, nullptr);
    callback(cookie, name, value, 0);
    return 0;
}

// Symlink targets can reveal the driver name:
// /sys/bus/i2c/devices/<bus>-<addr>/driver
// Hide those too.
static int readlink_diag_count = 0;

static ssize_t finish_readlink(int dirfd, const char *path, char *buf, size_t bufsiz) {
    if (!path || !buf || bufsiz == 0) {
        errno = EINVAL;
        return -1;
    }
    ssize_t n = (ssize_t) syscall(__NR_readlinkat, dirfd, path, buf, bufsiz);
    if (n <= 0) return n;
    if (g_feat_audio || g_feat_charger) {
        if (readlink_diag_count < 400) {
            readlink_diag_count++;
            char tmp[257];
            size_t cp = (size_t) n < sizeof(tmp) - 1 ? (size_t) n : sizeof(tmp) - 1;
            memcpy(tmp, buf, cp);
            tmp[cp] = 0;
        }
        bool hit = (g_feat_audio && in_substr(path, AUDIO_SUBSTR)) ||
                   (g_feat_charger && in_substr(path, CHARGER_SUBSTR));
        if (!hit) {
            char tmp[257];
            size_t cp = (size_t) n < sizeof(tmp) - 1 ? (size_t) n : sizeof(tmp) - 1;
            memcpy(tmp, buf, cp);
            tmp[cp] = 0;
            hit = (g_feat_audio && in_substr(tmp, AUDIO_SUBSTR)) ||
                  (g_feat_charger && in_substr(tmp, CHARGER_SUBSTR));
        }
        if (hit) {
            __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
                    "set link %s to unknown", path);
            const char *rep = "unknown";
            size_t len = 7;
            if (len > bufsiz - 1) len = bufsiz - 1;
            memcpy(buf, rep, len);
            buf[len] = 0;
            return (ssize_t) len;
        }
    }
    return n;
}

extern "C" ssize_t zygisknull_readlink_hook(const char *path, char *buf, size_t bufsiz) {
    return finish_readlink(AT_FDCWD, path, buf, bufsiz);
}

extern "C" ssize_t zygisknull_readlinkat_hook(int dirfd, const char *path,
        char *buf, size_t bufsiz) {
    return finish_readlink(dirfd, path, buf, bufsiz);
}
