# Java rules loaded into each app process. Compiled with d8, Java 7 source.

LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE := zygisknull.dex
LOCAL_SRC_FILES := $(call all-java-files-under, src)
LOCAL_JAVA_LANGUAGE_VERSION := 1.7
LOCAL_MODULE_STEM := zygisknull
LOCAL_MODULE_CLASS := DEX
include $(BUILD_DROIDDOC)

# build.sh invokes d8 directly.
