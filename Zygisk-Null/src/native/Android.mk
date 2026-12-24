# Reference ndk-build file. build.sh compiles directly.
# Zygisk expects the library at zygisk/arm64-v8a.so inside the zip.
# zygisk.hpp is the standard Zygisk v5 API header.

LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE := zygisknull
LOCAL_SRC_FILES := \
    zygisk_main.cpp \
    hooks_storage.cpp \
    hooks_files.cpp \
    hooks_gl.cpp \
    hooks_camera_drm_inputs_build.cpp \
    hooks_install.cpp

# zygisk.hpp lives in this directory; -I adds it to the include path.
LOCAL_C_INCLUDES := $(LOCAL_PATH)

LOCAL_CFLAGS := -Wall -Wextra -O2 -fvisibility=hidden -fno-rtti
LOCAL_CPPFLAGS := -std=c++17 -Wall -Wextra -O2 -fvisibility=hidden -fno-rtti
# -fno-exceptions: zygisk.hpp uses lambdas but no exceptions; this keeps
# the .so small.
LOCAL_LDFLAGS := -Wl,--hash-style=both -Wl,--exclude-libs,ALL

# Export only the Zygisk and JNI entry points.
LOCAL_LDFLAGS += -Wl,--version-script=$(LOCAL_PATH)/zygisk.map

# Link liblog for logging.
LOCAL_LDLIBS := -llog -ldl

include $(BUILD_SHARED_LIBRARY)
