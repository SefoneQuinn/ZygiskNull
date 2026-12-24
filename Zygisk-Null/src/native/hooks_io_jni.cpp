// Hooks libcore/io/Linux natives so Java file reads and shell output
// show "unknown" instead of audio or charger chip names.

#include <jni.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <android/log.h>
#include "zygisk.hpp"

#define ZN_TAG "ZygiskNull"

extern int g_feat_audio;
extern int g_feat_charger;
extern "C" int zygisknull_fake_value_fd(const char *path);

// Audio and charger chip name patterns.
static const char *const CHIP_SUBSTR[] = {
    "tfa98", "tfa989", "tfa987", "aw87", "aw88", "wcd93", "cs35",
    "rt56", "es83", "es921", "max98", "ak43", "tas25", "sipa",
    "cod30", "madera", "arizona", "sndcard", "speaker_amp",
    "charger", "pmic", "smb13", "smb23", "sm54", "sm57", "bq275",
    "bq256", "bq25", "bq27", "max77", "max20", "aw322", "cps40",
    "hl7227", "p9415", "rk826", "sc854", "sc8989", "sc85", "sy697",
    "et5904", "dio8018", "s2mpb", "i2c_pmic", nullptr
};

static bool contains_chip(const char *s, size_t n) {
    char tmp[4097];
    if (n > sizeof(tmp) - 1) n = sizeof(tmp) - 1;
    memcpy(tmp, s, n);
    tmp[n] = 0;
    for (int i = 0; CHIP_SUBSTR[i]; i++) {
        if (strcasestr(tmp, CHIP_SUBSTR[i])) return true;
    }
    return false;
}

static int get_fd_int(JNIEnv *env, jobject fdObj) {
    if (!fdObj) return -1;
    jclass cls = env->GetObjectClass(fdObj);
    if (!cls) return -1;
    jfieldID fid = env->GetFieldID(cls, "fd", "I");
    jint fd = fid ? env->GetIntField(fdObj, fid) : -1;
    env->DeleteLocalRef(cls);
    if (env->ExceptionCheck()) env->ExceptionClear();
    return fd;
}

// 0 = normal file, 1 = /sys or /proc, 2 = shell stdout pipe.
static int fd_kind(int fd) {
    static struct { int fd; int kind; } cache[64];
    static int cache_n = 0;
    for (int i = 0; i < cache_n; i++) {
        if (cache[i].fd == fd) return cache[i].kind;
    }
    int kind = 0;
    struct stat st;
    if (fstat(fd, &st) == 0 && S_ISFIFO(st.st_mode)) {
        kind = 2;
    } else {
        char link[256];
        char pbuf[64];
        snprintf(pbuf, sizeof(pbuf), "/proc/self/fd/%d", fd);
        ssize_t n = (ssize_t) syscall(__NR_readlinkat, AT_FDCWD, pbuf, link, sizeof(link) - 1);
        if (n > 0) {
            link[n] = 0;
            if (strncmp(link, "/sys/", 5) == 0 || strncmp(link, "/proc/", 6) == 0) kind = 1;
        }
    }
    if (cache_n < 64) {
        cache[cache_n].fd = fd;
        cache[cache_n].kind = kind;
        cache_n++;
    }
    return kind;
}

// Linux.open
typedef jobject (*LinuxOpenFn)(JNIEnv *, jclass, jstring, jint, jint);
static LinuxOpenFn orig_linux_open = nullptr;
static int jni_diag_count = 0;

static void jni_diag(const char *path) {
    if (!path || jni_diag_count >= 800) return;
    jni_diag_count++;
    __android_log_print(ANDROID_LOG_INFO, ZN_TAG, "java opened %s", path);
}

static jobject linux_open_hook(JNIEnv *env, jclass cls, jstring jpath, jint flags, jint mode) {
    if (!orig_linux_open) return nullptr;
    const char *path = jpath ? env->GetStringUTFChars(jpath, nullptr) : nullptr;
    jni_diag(path);
    int fake = path ? zygisknull_fake_value_fd(path) : -1;
    if (path) env->ReleaseStringUTFChars(jpath, path);
    if (fake >= 0) {
        jclass fdCls = env->FindClass("java/io/FileDescriptor");
        if (fdCls) {
            jmethodID ctor = env->GetMethodID(fdCls, "<init>", "()V");
            jfieldID intFid = env->GetFieldID(fdCls, "fd", "I");
            if (ctor && intFid) {
                jobject fdObj = env->NewObject(fdCls, ctor);
                if (fdObj) {
                    env->SetIntField(fdObj, intFid, (jint) fake);
                    env->DeleteLocalRef(fdCls);
                    return fdObj;
                }
            }
            env->DeleteLocalRef(fdCls);
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        close(fake);
    }
    return orig_linux_open(env, cls, jpath, flags, mode);
}

// Linux.readBytes
typedef jint (*LinuxReadBytesFn)(JNIEnv *, jclass, jobject, jobject, jint, jint);
static LinuxReadBytesFn orig_linux_readbytes = nullptr;
static int read_log_count = 0;

static jint linux_readbytes_hook(JNIEnv *env, jclass cls, jobject fdObj,
        jobject buffer, jint offset, jint byteCount) {
    if (!orig_linux_readbytes) return 0;
    jint n = orig_linux_readbytes(env, cls, fdObj, buffer, offset, byteCount);
    if (n <= 0 || (!g_feat_audio && !g_feat_charger) || !buffer) return n;
    if (n > 8192 || offset < 0 || byteCount <= 0) return n;

    jclass arrCls = env->FindClass("[B");
    if (!arrCls) return n;
    bool is_bytes = env->IsInstanceOf(buffer, arrCls);
    env->DeleteLocalRef(arrCls);
    if (!is_bytes) return n;

    jint fd = get_fd_int(env, fdObj);
    if (fd < 0) return n;
    int kind = fd_kind(fd);
    if (kind == 0) return n;

    jbyteArray arr = (jbyteArray) buffer;
    jbyte *data = env->GetByteArrayElements(arr, nullptr);
    if (!data) return n;
    char *src = (char *) (data + offset);
    char out[8193];
    size_t o = 0;
    bool changed = false;
    size_t pos = 0;
    while (pos < (size_t) n) {
        size_t end = pos;
        while (end < (size_t) n && src[end] != '\n') end++;
        size_t llen = end - pos;
        if (llen > 0 && contains_chip(src + pos, llen)) {
            memcpy(out + o, "unknown", 7);
            o += 7;
            changed = true;
        } else if (llen > 0) {
            memcpy(out + o, src + pos, llen);
            o += llen;
        }
        if (end < (size_t) n) {
            out[o++] = '\n';
            pos = end + 1;
        } else {
            break;
        }
    }
    if (changed) {
        env->SetByteArrayRegion(arr, offset, (jsize) o, (const jbyte *) out);
        if (read_log_count < 200) {
            read_log_count++;
            __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
                    "replaced shell output with unknown");
        }
    }
    env->ReleaseByteArrayElements(arr, data, JNI_ABORT);
    return changed ? (jint) o : n;
}

// Linux.readlink
typedef jstring (*LinuxReadlinkFn)(JNIEnv *, jclass, jstring);
static LinuxReadlinkFn orig_linux_readlink = nullptr;

static jstring linux_readlink_hook(JNIEnv *env, jclass cls, jstring jpath) {
    if (!orig_linux_readlink) return nullptr;
    jstring res = orig_linux_readlink(env, cls, jpath);
    if (!res || (!g_feat_audio && !g_feat_charger)) return res;
    const char *target = env->GetStringUTFChars(res, nullptr);
    if (!target) return res;
    bool hit = contains_chip(target, strlen(target));
    env->ReleaseStringUTFChars(res, target);
    if (!hit) return res;
    __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
            "set link to unknown");
    return env->NewStringUTF("unknown");
}

extern "C" void install_io_jni_rules(JNIEnv *env, zygisk::Api *api) {
    if (!env || !api || (!g_feat_audio && !g_feat_charger)) return;

    JNINativeMethod m = {
        (char *) "open", (char *) "(Ljava/lang/String;II)Ljava/io/FileDescriptor;",
        (void *) linux_open_hook
    };
    api->hookJniNativeMethods(env, "libcore/io/Linux", &m, 1);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (m.fnPtr) {
        orig_linux_open = (LinuxOpenFn) m.fnPtr;
        __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
                "java file rules ready");
    }

    JNINativeMethod mr = {
        (char *) "readBytes", (char *) "(Ljava/io/FileDescriptor;Ljava/lang/Object;II)I",
        (void *) linux_readbytes_hook
    };
    api->hookJniNativeMethods(env, "libcore/io/Linux", &mr, 1);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (mr.fnPtr) {
        orig_linux_readbytes = (LinuxReadBytesFn) mr.fnPtr;
        __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
                "java read rules ready");
    }

    JNINativeMethod ml = {
        (char *) "readlink", (char *) "(Ljava/lang/String;)Ljava/lang/String;",
        (void *) linux_readlink_hook
    };
    api->hookJniNativeMethods(env, "libcore/io/Linux", &ml, 1);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (ml.fnPtr) {
        orig_linux_readlink = (LinuxReadlinkFn) ml.fnPtr;
        __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
                "java link rules ready");
    }

    if (!orig_linux_open && !orig_linux_readbytes && !orig_linux_readlink) {
        __android_log_print(ANDROID_LOG_WARN, ZN_TAG,
                "java rules not available");
    }
}
