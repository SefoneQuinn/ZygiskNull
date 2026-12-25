// Installs the native file, property and link hooks through Zygisk.

#include <sys/types.h>
#include <errno.h>
#include "zygisk.hpp"
#include <android/log.h>
#include <string.h>
#include <sys/stat.h>
#include "hooks_elfscan.h"

#define ZN_TAG "ZygiskNull"

extern "C" int (*zygisknull_orig_prop_get)(const char *, char *) = nullptr;
extern "C" int (*zygisknull_orig_prop_cb)(const void *,
        void (*)(void *, const char *, const char *, uint32_t), void *) = nullptr;
extern "C" int (*zygisknull_orig_open)(const char *, int, ...) = nullptr;
extern "C" int (*zygisknull_orig_openat)(int, const char *, int, ...) = nullptr;

extern "C" int  zygisknull_open_hook(const char *path, int flags, ...);
extern "C" int  zygisknull_openat_hook(int dirfd, const char *path, int flags, ...);
extern "C" int  zygisknull_prop_get_hook(const char *name, char *value);
extern "C" int  zygisknull_prop_cb_hook(const void *pi,
        void (*callback)(void *, const char *, const char *, uint32_t), void *cookie);
extern "C" ssize_t zygisknull_readlink_hook(const char *path, char *buf, size_t bufsiz);
extern "C" ssize_t zygisknull_readlinkat_hook(int dirfd, const char *path,
        char *buf, size_t bufsiz);

extern int g_feat_cpu_rev;
extern int g_feat_gps;
extern int g_feat_inputs;
extern int g_feat_usb;
extern int g_feat_audio;
extern int g_feat_charger;

static int is_our_hook(void *fn) {
    return fn == (void *) zygisknull_open_hook ||
           fn == (void *) zygisknull_openat_hook ||
           fn == (void *) zygisknull_prop_get_hook ||
           fn == (void *) zygisknull_prop_cb_hook ||
           fn == (void *) zygisknull_readlink_hook ||
           fn == (void *) zygisknull_readlinkat_hook;
}

void hooks_install_all(zygisk::Api *api) {
    if (!api) {
        __android_log_print(ANDROID_LOG_WARN, ZN_TAG,
                "Zygisk not available");
        return;
    }

    bool want_open = g_feat_cpu_rev || g_feat_gps || g_feat_inputs || g_feat_usb
                  || g_feat_audio || g_feat_charger;
    bool want_prop = g_feat_gps || g_feat_cpu_rev || g_feat_audio || g_feat_charger;
    bool want_link = g_feat_audio || g_feat_charger;
    if (!want_open && !want_prop && !want_link) return;

    static struct zygisknull_lib_hooks libs[ZN_ELFSCAN_MAX];
    int n = zygisknull_elfscan_libc_hooks(libs, ZN_ELFSCAN_MAX);
    int hooked_libs = 0;
    void *oldFn = nullptr;

    for (int i = 0; i < n; i++) {
        bool did_any = false;
        auto reg = [&](bool want, bool imported, const char *sym,
                       void *newFn, void **saveOrig) {
            if (!want || !imported) return;
            oldFn = nullptr;
            api->pltHookRegister(libs[i].dev, libs[i].inode, sym, newFn, &oldFn);
            if (oldFn && !is_our_hook(oldFn)) *saveOrig = oldFn;
            did_any = true;
        };
        reg(want_open, libs[i].has_open, "open",
            (void *) zygisknull_open_hook, (void **) &zygisknull_orig_open);
        reg(want_open, libs[i].has_open64, "open64",
            (void *) zygisknull_open_hook, (void **) &zygisknull_orig_open);
        reg(want_open, libs[i].has_openat, "openat",
            (void *) zygisknull_openat_hook, (void **) &zygisknull_orig_openat);
        reg(want_open, libs[i].has_openat64, "openat64",
            (void *) zygisknull_openat_hook, (void **) &zygisknull_orig_openat);
        reg(want_prop, libs[i].has_propget, "__system_property_get",
            (void *) zygisknull_prop_get_hook, (void **) &zygisknull_orig_prop_get);
        reg(want_prop, libs[i].has_propcb, "__system_property_read_callback",
            (void *) zygisknull_prop_cb_hook, (void **) &zygisknull_orig_prop_cb);
        reg(want_link, libs[i].has_readlink, "readlink",
            (void *) zygisknull_readlink_hook, nullptr);
        reg(want_link, libs[i].has_readlinkat, "readlinkat",
            (void *) zygisknull_readlinkat_hook, nullptr);
        if (did_any) hooked_libs++;
    }

    api->pltHookCommit();
    __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
            "native rules ready for %d libraries", hooked_libs);
}
