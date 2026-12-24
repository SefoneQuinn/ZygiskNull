// Hides native methods through Zygisk. Tries standard Android names first,
// then finds matching native methods on vendor ROMs.

#include <jni.h>
#include <android/log.h>
#include <string.h>
#include <string>
#include <vector>
#include "zygisk.hpp"
#include "config_xml.h"

#define ZN_TAG "ZygiskNull"

extern int g_feat_sensors;
extern int g_feat_codecs;
extern int g_feat_camera;
extern int g_feat_drm;
extern int g_feat_gl_ext;

// generic replacements
// Extra arguments are ignored.
static jstring z_empty_string(JNIEnv *env, jobject) {
    return env->NewStringUTF("");
}
static jbyteArray z_empty_bytes(JNIEnv *env, jobject) {
    return env->NewByteArray(0);
}
static jobjectArray z_empty_object_array(JNIEnv *env, jobject) {
    jclass elem = env->FindClass("java/lang/Object");
    jobjectArray arr = elem ? env->NewObjectArray(0, elem, nullptr) : nullptr;
    if (elem) env->DeleteLocalRef(elem);
    return arr;
}
static jint z_zero_int(JNIEnv *, jobject) { return 0; }
static jlong z_zero_long(JNIEnv *, jobject) { return 0; }
static jboolean z_false_bool(JNIEnv *, jobject) { return JNI_FALSE; }
static void z_void_noop(JNIEnv *, jobject) {}
static jobject z_null_object(JNIEnv *, jobject) { return nullptr; }

static void *replacement_for_return(const std::string &ret) {
    if (ret == "Ljava/lang/String;" || ret == "Ljava/lang/CharSequence;")
        return (void *) z_empty_string;
    if (ret == "[B") return (void *) z_empty_bytes;
    if (ret == "I" || ret == "S" || ret == "B" || ret == "C") return (void *) z_zero_int;
    if (ret == "J") return (void *) z_zero_long;
    if (ret == "Z") return (void *) z_false_bool;
    if (ret == "V") return (void *) z_void_noop;
    if (!ret.empty() && ret[0] == '[') return (void *) z_empty_object_array;
    return (void *) z_null_object;
}

// GL and EGL replacements
// GL_VENDOR=0x1F00, GL_RENDERER=0x1F01, GL_EXTENSIONS=0x1F03
// EGL_EXTENSIONS=0x3033, EGL_VENDOR=0x3053, EGL_CLIENT_APIS=0x308D
extern "C" jstring (*g_orig_glGetString_1i)(JNIEnv *, jclass, jint) = nullptr;
extern "C" jstring (*g_orig_glGetStringi_2i)(JNIEnv *, jclass, jint, jint) = nullptr;
extern "C" jstring (*g_orig_eglQueryString)(JNIEnv *, jclass, jobject, jint) = nullptr;

extern "C" jstring z_glGetString_1i(JNIEnv *env, jclass cls, jint name) {
    if (g_feat_gl_ext && (name == 0x1F00 || name == 0x1F01 || name == 0x1F03))
        return env->NewStringUTF("");
    if (!g_orig_glGetString_1i) return env->NewStringUTF("");
    return g_orig_glGetString_1i(env, cls, name);
}
extern "C" jstring z_glGetStringi_2i(JNIEnv *env, jclass cls, jint name, jint index) {
    if (g_feat_gl_ext && name == 0x1F03) return env->NewStringUTF("");
    if (!g_orig_glGetStringi_2i) return env->NewStringUTF("");
    return g_orig_glGetStringi_2i(env, cls, name, index);
}
extern "C" jstring z_eglQueryString(JNIEnv *env, jclass cls, jobject dpy, jint name) {
    if (g_feat_gl_ext && (name == 0x3033 || name == 0x3053 || name == 0x308D))
        return env->NewStringUTF("");
    if (!g_orig_eglQueryString) return env->NewStringUTF("");
    return g_orig_eglQueryString(env, cls, dpy, name);
}

static void *gl_replacement_for_sig(const std::string &sig) {
    if (sig == "(I)Ljava/lang/String;") return (void *) z_glGetString_1i;
    if (sig == "(II)Ljava/lang/String;") return (void *) z_glGetStringi_2i;
    if (sig.find("EGLDisplay;I)Ljava/lang/String;") != std::string::npos)
        return (void *) z_eglQueryString;
    return nullptr;
}

static void save_gl_orig(const std::string &sig, void *orig) {
    if (!orig) return;
    if (sig == "(I)Ljava/lang/String;") g_orig_glGetString_1i = (decltype(g_orig_glGetString_1i)) orig;
    else if (sig == "(II)Ljava/lang/String;") g_orig_glGetStringi_2i = (decltype(g_orig_glGetStringi_2i)) orig;
    else if (sig.find("EGLDisplay;I)Ljava/lang/String;") != std::string::npos)
        g_orig_eglQueryString = (decltype(g_orig_eglQueryString)) orig;
}

// rule declarations
struct JniRule {
    uint16_t feature;
    const char *class_name;
    // Standard name and signature pairs.
    const char *const *baselines;
    // Name substrings for vendor ROMs.
    const char *const *patterns;
    bool gl_aware;
};

static const char *const SENSOR_BASELINES[] = {
    "nativeGetSensorAtIndex", "(JLandroid/hardware/Sensor;I)Z",
    "nativeGetDefaultDeviceSensorAtIndex", "(JLandroid/hardware/Sensor;I)Z",
    "nativeGetDynamicSensors", "(JLjava/util/List;)V",
    nullptr
};
static const char *const SENSOR_PATTERNS[] = {
    "getsensoratindex", "getsensordefault", "getdynamicsensors", "getsensorlist",
    nullptr
};
static const char *const CODEC_BASELINES[] = {
    "native_getCodecCount", "()I",
    "getCodecCount", "()I",
    nullptr
};
static const char *const CODEC_PATTERNS[] = { "codeccount", nullptr };
static const char *const CAMERA_BASELINES[] = {
    "_getNumberOfCameras", "()I",
    "getNumberOfCameras", "()I",
    nullptr
};
static const char *const CAMERA_PATTERNS[] = { "numberofcameras", "getcameracount", nullptr };
static const char *const DRM_BASELINES[] = {
    "getPropertyString", "(Ljava/lang/String;)Ljava/lang/String;",
    "getPropertyByteArray", "(Ljava/lang/String;)[B",
    "getPropertyStringNative", "(Ljava/lang/String;)Ljava/lang/String;",
    "getPropertyByteArrayNative", "(Ljava/lang/String;)[B",
    "nativeGetPropertyString", "(Ljava/lang/String;)Ljava/lang/String;",
    "nativeGetPropertyByteArray", "(Ljava/lang/String;)[B",
    nullptr
};
static const char *const DRM_PATTERNS[] = { "property", nullptr };
static const char *const GLES_BASELINES[] = {
    "glGetString", "(I)Ljava/lang/String;",
    "_glGetString", "(I)Ljava/lang/String;",
    "glGetStringi", "(II)Ljava/lang/String;",
    nullptr
};
static const char *const GLES_PATTERNS[] = { "getstring", nullptr };
static const char *const EGL_BASELINES[] = {
    "eglQueryString", "(Landroid/opengl/EGLDisplay;I)Ljava/lang/String;",
    nullptr
};
static const char *const EGL_PATTERNS[] = { "querystring", nullptr };

static const JniRule RULES[] = {
    { FEAT_NO_SENSORS, "android/hardware/SystemSensorManager", SENSOR_BASELINES, SENSOR_PATTERNS, false },
    { FEAT_NO_CODECS,  "android/media/MediaCodecList",         CODEC_BASELINES,  CODEC_PATTERNS,  false },
    { FEAT_NO_CAMERA,  "android/hardware/Camera",               CAMERA_BASELINES, CAMERA_PATTERNS, false },
    { FEAT_NO_DRM,     "android/media/MediaDrm",                DRM_BASELINES,    DRM_PATTERNS,    false },
    { FEAT_NO_GL_EXT,  "android/opengl/GLES20",                 GLES_BASELINES,   GLES_PATTERNS,   true  },
    { FEAT_NO_GL_EXT,  "android/opengl/GLES10",                 GLES_BASELINES,   GLES_PATTERNS,   true  },
    { FEAT_NO_GL_EXT,  "com/google/android/gles_jni/GLImpl",    GLES_BASELINES,   GLES_PATTERNS,   true  },
    { FEAT_NO_GL_EXT,  "android/opengl/EGL14",                  EGL_BASELINES,    EGL_PATTERNS,    true  },
};

// reflection helpers
static std::string to_jni_descriptor(JNIEnv *env, jclass type) {
    jclass clsCls = env->FindClass("java/lang/Class");
    if (!clsCls) { env->ExceptionClear(); return ""; }
    jmethodID getName = env->GetMethodID(clsCls, "getName", "()Ljava/lang/String;");
    jstring jname = (jstring) env->CallObjectMethod(type, getName);
    if (!jname || env->ExceptionCheck()) { env->ExceptionClear(); env->DeleteLocalRef(clsCls); return ""; }
    const char *raw = env->GetStringUTFChars(jname, nullptr);
    std::string s(raw ? raw : "");
    env->ReleaseStringUTFChars(jname, raw);
    env->DeleteLocalRef(jname);
    env->DeleteLocalRef(clsCls);

    static const struct { const char *name; const char *desc; } PRIMS[] = {
        {"boolean", "Z"}, {"byte", "B"}, {"char", "C"}, {"short", "S"},
        {"int", "I"}, {"long", "J"}, {"float", "F"}, {"double", "D"},
        {"void", "V"}, {nullptr, nullptr},
    };
    for (int i = 0; PRIMS[i].name; i++) {
        if (s == PRIMS[i].name) return PRIMS[i].desc;
    }
    for (size_t i = 0; i < s.size(); i++) if (s[i] == '.') s[i] = '/';
    if (!s.empty() && s[0] == '[') return s;
    return "L" + s + ";";
}

struct DiscoveredNative {
    std::string name;
    std::string sig;
    std::string ret;
};

// List the declared native methods on a Java class.
static std::vector<DiscoveredNative> discover_native_methods(JNIEnv *env,
                                                             const char *class_name) {
    std::vector<DiscoveredNative> out;
    jclass cls = env->FindClass(class_name);
    if (!cls) { env->ExceptionClear(); return out; }
    jclass mcls = env->FindClass("java/lang/reflect/Method");
    if (!mcls) { env->ExceptionClear(); env->DeleteLocalRef(cls); return out; }
    jmethodID getDeclared = env->GetMethodID(env->GetObjectClass(cls),
            "getDeclaredMethods", "()[Ljava/lang/reflect/Method;");
    jmethodID getModifiers = env->GetMethodID(mcls, "getModifiers", "()I");
    jmethodID getName = env->GetMethodID(mcls, "getName", "()Ljava/lang/String;");
    jmethodID getRet = env->GetMethodID(mcls, "getReturnType", "()Ljava/lang/Class;");
    jmethodID getParams = env->GetMethodID(mcls, "getParameterTypes", "()[Ljava/lang/Class;");
    if (!getDeclared || !getModifiers || !getName || !getRet || !getParams) {
        env->ExceptionClear(); env->DeleteLocalRef(mcls); env->DeleteLocalRef(cls);
        return out;
    }
    jobjectArray methods = (jobjectArray) env->CallObjectMethod(cls, getDeclared);
    if (!methods || env->ExceptionCheck()) {
        env->ExceptionClear(); env->DeleteLocalRef(mcls); env->DeleteLocalRef(cls);
        return out;
    }
    jsize count = env->GetArrayLength(methods);
    for (jsize i = 0; i < count; i++) {
        jobject m = env->GetObjectArrayElement(methods, i);
        if (!m) continue;
        if ((env->CallIntMethod(m, getModifiers) & 0x0100) != 0) { // ACC_NATIVE
            jstring jname = (jstring) env->CallObjectMethod(m, getName);
            const char *cname = jname ? env->GetStringUTFChars(jname, nullptr) : nullptr;
            jclass retCls = (jclass) env->CallObjectMethod(m, getRet);
            jobjectArray params = (jobjectArray) env->CallObjectMethod(m, getParams);
            if (cname && retCls && params && !env->ExceptionCheck()) {
                DiscoveredNative d;
                d.name = cname;
                d.ret = to_jni_descriptor(env, retCls);
                d.sig = "(";
                jsize pc = env->GetArrayLength(params);
                for (jsize p = 0; p < pc; p++) {
                    jclass pcCls = (jclass) env->GetObjectArrayElement(params, p);
                    if (pcCls) {
                        d.sig += to_jni_descriptor(env, pcCls);
                        env->DeleteLocalRef(pcCls);
                    } else if (env->ExceptionCheck()) {
                        env->ExceptionClear();
                    }
                }
                d.sig += ")" + d.ret;
                if (!d.ret.empty()) out.push_back(d);
            }
            if (jname) { env->ReleaseStringUTFChars(jname, cname); env->DeleteLocalRef(jname); }
            if (retCls) env->DeleteLocalRef(retCls);
            if (params) env->DeleteLocalRef(params);
        }
        env->DeleteLocalRef(m);
        if (env->ExceptionCheck()) env->ExceptionClear();
    }
    env->DeleteLocalRef(methods);
    env->DeleteLocalRef(mcls);
    env->DeleteLocalRef(cls);
    return out;
}

static std::string lower_copy(const std::string &s) {
    std::string o = s;
    for (size_t i = 0; i < o.size(); i++)
        if (o[i] >= 'A' && o[i] <= 'Z') o[i] = (char)(o[i] - 'A' + 'a');
    return o;
}
static bool matches_patterns(const std::string &name, const char *const *patterns) {
    std::string low = lower_copy(name);
    for (int i = 0; patterns[i]; i++) {
        if (low.find(patterns[i]) != std::string::npos) return true;
    }
    return false;
}

static int apply_one(zygisk::Api *api, JNIEnv *env, const char *class_name,
                     const std::string &name, const std::string &sig,
                     const std::string &ret, bool gl_aware, const char *source) {
    void *fn = gl_aware ? gl_replacement_for_sig(sig) : replacement_for_return(ret);
    if (!fn) return 0;
    JNINativeMethod m = { (char *) name.c_str(), (char *) sig.c_str(), fn };
    api->hookJniNativeMethods(env, class_name, &m, 1);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return 0;
    }
    if (!m.fnPtr) return 0; // ART did not have this native method registered
    if (gl_aware) save_gl_orig(sig, m.fnPtr);
    __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
            "hid %s.%s", class_name, name.c_str());
    return 1;
}

extern "C" void install_jni_rules(JNIEnv *env, zygisk::Api *api) {
    if (!env || !api) return;
    int ok = 0;

    for (size_t r = 0; r < sizeof(RULES) / sizeof(RULES[0]); r++) {
        const JniRule &rule = RULES[r];
        if (!(g_feat_sensors && rule.feature == FEAT_NO_SENSORS) &&
            !(g_feat_codecs  && rule.feature == FEAT_NO_CODECS) &&
            !(g_feat_camera  && rule.feature == FEAT_NO_CAMERA) &&
            !(g_feat_drm     && rule.feature == FEAT_NO_DRM) &&
            !(g_feat_gl_ext  && rule.feature == FEAT_NO_GL_EXT)) continue;

        std::vector<std::string> hooked_keys;

        // Standard names first.
        int baseline_hits = 0;
        for (int b = 0; rule.baselines[b]; b += 2) {
            const char *name = rule.baselines[b];
            const char *sig = rule.baselines[b + 1];
            std::string key = std::string(name) + sig;
            std::string ret = sig;
            size_t close = ret.find(')');
            if (close != std::string::npos) ret = ret.substr(close + 1);
            void *fn = rule.gl_aware ? gl_replacement_for_sig(sig) : replacement_for_return(ret);
            if (!fn) continue;
            JNINativeMethod m = { (char *) name, (char *) sig, fn };
            api->hookJniNativeMethods(env, rule.class_name, &m, 1);
            if (env->ExceptionCheck()) { env->ExceptionClear(); continue; }
            if (!m.fnPtr) continue;
            if (rule.gl_aware) save_gl_orig(sig, m.fnPtr);
            __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
                    "hid %s.%s", rule.class_name, name);
            hooked_keys.push_back(key);
            baseline_hits++;
            ok++;
        }

        // Then any declared native methods whose names match the patterns.
        std::vector<DiscoveredNative> found = discover_native_methods(env, rule.class_name);
        int dynamic_hits = 0;
        for (size_t i = 0; i < found.size(); i++) {
            const DiscoveredNative &d = found[i];
            if (!matches_patterns(d.name, rule.patterns)) continue;
            // Skip MediaDrm setters.
            if (rule.feature == FEAT_NO_DRM &&
                    (!d.name.empty() && (d.name[0] == 's' || d.name[0] == 'S'))) continue;
            std::string key = d.name + d.sig;
            bool already = false;
            for (size_t k = 0; k < hooked_keys.size(); k++)
                if (hooked_keys[k] == key) { already = true; break; }
            if (already) continue;
            if (apply_one(api, env, rule.class_name, d.name, d.sig, d.ret,
                          rule.gl_aware, "dynamic")) {
                hooked_keys.push_back(key);
                dynamic_hits++;
                ok++;
            }
        }
        if (baseline_hits == 0 && dynamic_hits == 0) {
            __android_log_print(ANDROID_LOG_DEBUG, ZN_TAG,
                    "no native method found on %s",
                    rule.class_name);
        }
    }

    __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
            "hid %d methods", ok);
}
