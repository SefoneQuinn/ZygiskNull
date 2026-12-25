// Zygisk entry point. Loads the config and rules for each app process.

#include <sys/types.h>
#include <sys/system_properties.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <dlfcn.h>
#include <jni.h>
#include <android/log.h>
#include "zygisk.hpp"
#include "config_xml.h"

#define ZN_TAG "ZygiskNull"
#define ZN_LOGI(...) __android_log_print(ANDROID_LOG_INFO,  ZN_TAG, __VA_ARGS__)
#define ZN_LOGW(...) __android_log_print(ANDROID_LOG_WARN,  ZN_TAG, __VA_ARGS__)

#define ZN_PROP_PERSIST "persist.zygisknull.enable"
#define ZN_PROP_TRANSIENT "zygisknull.enable"
#define ZN_DEX_FALLBACK "/data/adb/modules/zygisknull/zygisknull.dex"

// Feature flags shared with the hook files
int g_feat_sensors = 0;
int g_feat_features = 0;
int g_feat_codecs = 0;
int g_feat_camera = 0;
int g_feat_drm = 0;
int g_feat_gps = 0;
int g_feat_cpu_rev = 0;
int g_feat_manufacturer = 0;
int g_feat_gl_ext = 0;
int g_feat_inputs = 0;
int g_feat_usb = 0;
int g_feat_audio = 0;
int g_feat_charger = 0;

// Forward declarations
extern void hooks_install_all(zygisk::Api *api);
extern "C" void install_jni_rules(JNIEnv *env, zygisk::Api *api);
extern "C" void install_io_jni_rules(JNIEnv *env, zygisk::Api *api);
extern "C" void hw_conf_load(void);

static void set_feat_flags(uint16_t flags) {
    g_feat_sensors      = (flags & FEAT_NO_SENSORS)       ? 1 : 0;
    g_feat_features     = (flags & FEAT_NO_FEATURES)      ? 1 : 0;
    g_feat_codecs       = (flags & FEAT_NO_CODECS)        ? 1 : 0;
    g_feat_camera       = (flags & FEAT_NO_CAMERA)        ? 1 : 0;
    g_feat_drm          = (flags & FEAT_NO_DRM)           ? 1 : 0;
    g_feat_gps          = (flags & FEAT_NO_GPS)           ? 1 : 0;
    g_feat_cpu_rev      = (flags & FEAT_NO_CPU_REV)       ? 1 : 0;
    g_feat_manufacturer = (flags & FEAT_NO_MANUFACTURER)  ? 1 : 0;
    g_feat_gl_ext       = (flags & FEAT_NO_GL_EXT)        ? 1 : 0;
    g_feat_inputs       = (flags & FEAT_NO_INPUTS)        ? 1 : 0;
    g_feat_usb          = (flags & FEAT_NO_USB)           ? 1 : 0;
    g_feat_audio        = (flags & FEAT_NO_AUDIO)         ? 1 : 0;
    g_feat_charger      = (flags & FEAT_NO_CHARGER)       ? 1 : 0;
}

// Core Android processes that are left alone.
static const char *SKIP_EXACT[] = {
    "android",              // system_server's package name
    "system_server",
    "com.android.systemui",
    "zygote",
    "zygote64",
    "app_zygote",
    NULL
};

static int is_skipped(const char *pkg) {
    if (!pkg || pkg[0] == 0) return 0;
    for (int i = 0; SKIP_EXACT[i]; i++) {
        if (strcmp(pkg, SKIP_EXACT[i]) == 0) return 1;
    }
    return 0;
}

// Find zygisknull.dex next to our own library.
static int resolve_dex_path(char *out, size_t out_sz) {
    Dl_info info;
    if (dladdr((void *) &zygisk_module_entry, &info) && info.dli_fname) {
        char dir[1024];
        strncpy(dir, info.dli_fname, sizeof(dir) - 1);
        dir[sizeof(dir) - 1] = 0;
        char *slash1 = strrchr(dir, '/');
        if (slash1) {
            *slash1 = 0;
            char *slash2 = strrchr(dir, '/');
            if (slash2) {
                *slash2 = 0;
                int w = snprintf(out, out_sz, "%s/zygisknull.dex", dir);
                if (w > 0 && (size_t) w < out_sz && access(out, R_OK) == 0) {
                    return 0;
                }
            }
        }
    }
    snprintf(out, out_sz, "%s", ZN_DEX_FALLBACK);
    return access(out, R_OK) == 0 ? 0 : -1;
}

// Load the dex and call ZygiskNull.install(flags).
static bool g_armed = false;
static jobject g_dex_loader = nullptr;
static jclass g_rules_class = nullptr;
static jmethodID g_install_m = nullptr;
static jmethodID g_install_late_m = nullptr;

static int load_dex_and_install(JNIEnv *env, uint16_t flags) {
    char dex_path[1024];
    if (resolve_dex_path(dex_path, sizeof(dex_path)) != 0) {
        ZN_LOGW("could not find %s",
                  ZN_DEX_FALLBACK);
        return -1;
    }

    int fd = open(dex_path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        ZN_LOGW("could not open dex file %s", strerror(errno));
        return -1;
    }
    off_t sz = lseek(fd, 0, SEEK_END);
    if (sz <= 0 || lseek(fd, 0, SEEK_SET) != 0) {
        close(fd);
        ZN_LOGW("dex file is empty");
        return -1;
    }
    void *dex_buf = mmap(NULL, (size_t) sz, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (dex_buf == MAP_FAILED) {
        ZN_LOGW("could not load dex file %s", strerror(errno));
        return -1;
    }

    jbyteArray jbytes = env->NewByteArray((jsize) sz);
    if (!jbytes) {
        munmap(dex_buf, (size_t) sz);
        ZN_LOGW("could not copy dex data");
        return -1;
    }
    env->SetByteArrayRegion(jbytes, 0, (jsize) sz, (const jbyte *) dex_buf);
    munmap(dex_buf, (size_t) sz);

    jclass byteBufClass = env->FindClass("java/nio/ByteBuffer");
    jmethodID wrap = env->GetStaticMethodID(byteBufClass, "wrap",
            "([B)Ljava/nio/ByteBuffer;");
    jobject jbuf = env->CallStaticObjectMethod(byteBufClass, wrap, jbytes);
    env->DeleteLocalRef(jbytes);
    if (!jbuf) { ZN_LOGW("could not wrap dex data"); return -1; }

    jclass imdcClass = env->FindClass("dalvik/system/InMemoryDexClassLoader");
    if (!imdcClass) { ZN_LOGW("dex loader not available"); return -1; }
    jmethodID ctor = env->GetMethodID(imdcClass, "<init>",
            "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V");
    jclass clsLoaderClass = env->FindClass("java/lang/ClassLoader");
    jmethodID getSysCl = env->GetStaticMethodID(clsLoaderClass,
            "getSystemClassLoader", "()Ljava/lang/ClassLoader;");
    jobject parent = env->CallStaticObjectMethod(clsLoaderClass, getSysCl);
    jobject dexCl = env->NewObject(imdcClass, ctor, jbuf, parent);
    env->DeleteLocalRef(jbuf);
    if (!dexCl) { ZN_LOGW("could not start dex loader"); return -1; }

    jmethodID loadClass = env->GetMethodID(env->GetObjectClass(dexCl),
            "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jstring className = env->NewStringUTF("com.zygisknull.ZygiskNull");
    jclass hooksClass = (jclass) env->CallObjectMethod(dexCl, loadClass, className);
    env->DeleteLocalRef(className);
    if (!hooksClass) { ZN_LOGW("rules class not found"); return -1; }

    g_dex_loader = env->NewGlobalRef(dexCl);
    g_rules_class = (jclass) env->NewGlobalRef(hooksClass);
    g_install_m = env->GetStaticMethodID(g_rules_class, "install", "(J)V");
    g_install_late_m = env->GetStaticMethodID(g_rules_class, "installLate", "()V");
    if (!g_install_m) { ZN_LOGW("rules install method not found"); return -1; }
    env->CallStaticVoidMethod(g_rules_class, g_install_m, (jlong) flags);
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
        ZN_LOGW("rules did not load");
        return -1;
    }
    return 0;
}

// Reads the current-launcher value straight from the file.
static int read_current_launcher(char *out, size_t sz) {
    out[0] = 0;
    FILE *f = fopen(ZN_XML_PATH, "re");
    if (!f) return 0;
    static char buf[ZN_XML_MAX];
    size_t len = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[len] = 0;
    char *tag = strstr(buf, "<current-launcher");
    if (!tag) return 0;
    char *open_end = strchr(tag, '>');
    char *close = open_end ? strstr(open_end, "</current-launcher>") : nullptr;
    if (!open_end || !close) return 0;
    char *start = open_end + 1;
    char *last = close;
    while (last > start && isspace((unsigned char) last[-1])) last--;
    size_t n = (size_t) (last - start);
    if (n >= sz) n = sz - 1;
    memcpy(out, start, n);
    out[n] = 0;
    return 1;
}

// Writes just the current-launcher line, leaving the rest of the file untouched.
static void set_current_launcher(const char *pkg) {
    FILE *in = fopen(ZN_XML_PATH, "re");
    if (!in) return;
    static char buf[ZN_XML_MAX];
    size_t len = fread(buf, 1, sizeof(buf) - 1, in);
    fclose(in);
    buf[len] = 0;

    char *tag = strstr(buf, "<current-launcher");
    if (tag) {
        char *open_end = strchr(tag, '>');
        char *close = open_end ? strstr(open_end, "</current-launcher>") : nullptr;
        if (open_end && close) {
            char *end = open_end + 1;
            while (end < close && isspace((unsigned char) *end)) end++;
            char *last = close;
            while (last > end && isspace((unsigned char) last[-1])) last--;
            char saved = *last;
            *last = 0;
            int same = (strcmp(end, pkg) == 0);
            *last = saved;
            if (same) return;
            size_t pkg_len = strlen(pkg);
            size_t tail = strlen(close);
            memmove(end + pkg_len, close, tail + 1);
            memcpy(end, pkg, pkg_len);
            len = (size_t) (end - buf) + pkg_len + tail;
        }
    }
    if (!tag) {
        char line[ZN_PKG_MAX + 64];
        snprintf(line, sizeof(line), "  <current-launcher>%s</current-launcher>\n", pkg);
        char *close_root = strstr(buf, "</zygisknull>");
        if (!close_root) return;
        size_t tail = strlen(close_root);
        memmove(close_root + strlen(line), close_root, tail + 1);
        memcpy(close_root, line, strlen(line));
        len += strlen(line);
    }

    char tmp[sizeof(ZN_XML_PATH) + 8];
    snprintf(tmp, sizeof(tmp), "%s.tmp", ZN_XML_PATH);
    FILE *out = fopen(tmp, "we");
    if (!out) return;
    fwrite(buf, 1, len, out);
    fclose(out);
    chmod(tmp, 0666);
    rename(tmp, ZN_XML_PATH);
    ZN_LOGI("current launcher: %s", pkg);
}

// Runs once per boot in the root companion, on the first config read.
static void refresh_current_launcher(void) {
    static bool checked = false;
    if (checked) return;
    checked = true;
    FILE *p = popen("cmd package resolve-activity --brief "
            "-a android.intent.action.MAIN -c android.intent.category.HOME 2>/dev/null", "r");
    if (!p) return;
    char line[512];
    char found[ZN_PKG_MAX] = {0};
    while (fgets(line, sizeof(line), p)) {
        const char *s = line;
        while (*s == ' ' || *s == '\t') s++;
        size_t n = 0;
        while (s[n] && n + 1 < sizeof(found)
                && (isalnum((unsigned char) s[n]) || s[n] == '.' || s[n] == '_')) {
            found[n] = s[n];
            n++;
        }
        found[n] = 0;
        if (found[0] != '.' && strchr(found, '.')) break;
        found[0] = 0;
    }
    pclose(p);
    if (found[0]) {
        set_current_launcher(found);
    } else {
        char prev[ZN_PKG_MAX];
        if (read_current_launcher(prev, sizeof(prev)) && prev[0] && !strchr(prev, '.'))
            set_current_launcher("");
    }
}

// Root companion reads the config and streams it to the app process.
static void zygisknull_companion_handler(int client) {
    refresh_current_launcher();
    if (client < 0) return;
    int fd = open(ZN_XML_PATH, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        ZN_LOGW("could not open config");
        shutdown(client, SHUT_WR);
        close(client);
        return;
    }
    char buf[ZN_XML_MAX];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n > 0) {
            size_t off = 0;
            while (off < (size_t) n) {
                ssize_t w = write(client, buf + off, (size_t) n - off);
                if (w <= 0) {
                    if (w < 0 && errno == EINTR) continue;
                    goto done;
                }
                off += (size_t) w;
            }
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
done:
    close(fd);
    shutdown(client, SHUT_WR);
    close(client);
}

static void load_config_via_companion(zygisk::Api *api, struct zygisknull_config *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->broad = 1;
    int fd = api->connectCompanion();
    if (fd < 0) {
        ZN_LOGW("could not read config");
        return;
    }
    char buf[ZN_XML_MAX];
    size_t total = 0;
    for (;;) {
        ssize_t n = read(fd, buf + total, sizeof(buf) - 1 - total);
        if (n > 0) {
            total += (size_t) n;
            if (total >= sizeof(buf) - 1) break;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    close(fd);
    zygisknull_xml_parse(buf, total, cfg);
}

class ZygiskNullModule : public zygisk::ModuleBase {
public:
    void onLoad(zygisk::Api *api, JNIEnv *env) override {
        this->api = api;
        this->env = env;
    }

    void preAppSpecialize(zygisk::AppSpecializeArgs *args) override {
        char p[PROP_VALUE_MAX] = {0};
        __system_property_get(ZN_PROP_PERSIST, p);
        if (p[0] != 0 && strcmp(p, "1") != 0) {
            ZN_LOGI("turned off");
            api->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);
            return;
        }
        p[0] = 0;
        __system_property_get(ZN_PROP_TRANSIENT, p);
        if (p[0] != 0 && strcmp(p, "1") != 0) {
            ZN_LOGI("turned off");
            api->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);
            return;
        }

        jint uid = args ? args->uid : -1;
        if (uid < 0) {
            api->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);
            return;
        }
        int app_id = uid % 100000;
        if (app_id < 10000 || app_id > 19999) {
            api->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);  // no hooks installed
            return;
        }

        // Skip core Android processes.
        char pkg[512] = {0};
        if (env && args && args->nice_name) {
            const char *chars = env->GetStringUTFChars(args->nice_name, nullptr);
            if (chars) {
                strncpy(pkg, chars, sizeof(pkg) - 1);
                env->ReleaseStringUTFChars(args->nice_name, chars);
            }
            if (env->ExceptionCheck()) env->ExceptionClear();
        }
        if (is_skipped(pkg)) {
            ZN_LOGI("skipped system app %s", pkg[0] ? pkg : "unknown");
            api->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);  // no hooks installed
            return;
        }

        struct zygisknull_config cfg;
        load_config_via_companion(api, &cfg);
        if (!zygisknull_xml_targets(&cfg, pkg)) {
            ZN_LOGI("not in scope %s", pkg[0] ? pkg : "unknown");
            api->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);
            return;
        }
        const char *skip_reason = nullptr;
        if (zygisknull_safety_skip(&cfg, pkg, &skip_reason)) {
            ZN_LOGI("skipped %s %s", skip_reason, pkg[0] ? pkg : "unknown");
            api->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);
            return;
        }
        uint16_t flags = cfg.flags;
        if (flags == 0) {
            api->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);  // no hooks installed
            return;
        }

        set_feat_flags(flags);
        if (flags & FEAT_NO_CPU_REV) hw_conf_load();

        // Keep this library mapped so the hooks stay in place.
        g_armed = true;
        if (env) load_dex_and_install(env, flags);

        ZN_LOGI("ready for %s", pkg[0] ? pkg : "unknown");
    }

    void postAppSpecialize(const zygisk::AppSpecializeArgs *args) override {
        (void) args;
        if (!g_armed) return;
        g_armed = false;
        hooks_install_all(api);
        if (env) install_jni_rules(env, api);
        if (env) install_io_jni_rules(env, api);
        if (!g_feat_features || !env || !g_rules_class || !g_install_late_m) return;
        env->CallStaticVoidMethod(g_rules_class, g_install_late_m);
        if (env->ExceptionCheck()) {
            env->ExceptionDescribe();
            env->ExceptionClear();
            ZN_LOGW("late rules did not load");
        }
    }

private:
    zygisk::Api *api = nullptr;
    JNIEnv *env = nullptr;
};

REGISTER_ZYGISK_MODULE(ZygiskNullModule)
REGISTER_ZYGISK_COMPANION(zygisknull_companion_handler)
