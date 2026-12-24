// Zygisk entry point. Loads the config and rules for each app process.

#include <sys/types.h>
#include <sys/system_properties.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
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

    jmethodID installM = env->GetStaticMethodID(hooksClass, "install", "(J)V");
    if (!installM) { ZN_LOGW("rules install method not found"); return -1; }
    env->CallStaticVoidMethod(hooksClass, installM, (jlong) flags);
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
        ZN_LOGW("rules did not load");
        return -1;
    }
    return 0;
}

// Root companion reads the config and streams it to the app process.
static void zygisknull_companion_handler(int client) {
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

static uint16_t load_flags_via_companion(zygisk::Api *api) {
    int fd = api->connectCompanion();
    if (fd < 0) {
        ZN_LOGW("could not read config");
        return 0;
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
    ZN_LOGI("config loaded");
    return zygisknull_xml_parse(buf, total);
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

        uint16_t flags = load_flags_via_companion(api);
        if (flags == 0) {
            api->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);  // no hooks installed
            return;
        }

        set_feat_flags(flags);
        if (flags & FEAT_NO_CPU_REV) hw_conf_load();

        // Keep this library mapped so the hooks stay in place.
        if (env) load_dex_and_install(env, flags);
        hooks_install_all(api);
        if (env) install_jni_rules(env, api);
        if (env) install_io_jni_rules(env, api);

        ZN_LOGI("ready for %s", pkg[0] ? pkg : "unknown");
    }

    void postAppSpecialize(const zygisk::AppSpecializeArgs *args) override {
        (void) args;
    }

private:
    zygisk::Api *api = nullptr;
    JNIEnv *env = nullptr;
};

REGISTER_ZYGISK_MODULE(ZygiskNullModule)
REGISTER_ZYGISK_COMPANION(zygisknull_companion_handler)
