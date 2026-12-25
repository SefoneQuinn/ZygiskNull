package com.zygisknull;

/**
 * Java entry point for Zygisk Null.
 *
 * The native library loads this class from zygisknull.dex with
 * InMemoryDexClassLoader and calls install(flags). Reflection, static field
 * writes and Binder proxies run in Java because those objects belong to the
 * app's ART runtime, not to native libc.
 * Log tag: ZygiskNull.
 */
public final class ZygiskNull {

    // Mirrors the FEAT_NO_* bits in src/native/config_xml.h
    public static final long FEAT_NO_SENSORS       = 1L;
    public static final long FEAT_NO_FEATURES      = 2L;
    public static final long FEAT_NO_CODECS        = 4L;
    public static final long FEAT_NO_USB           = 8L;
    public static final long FEAT_NO_CAMERA        = 128L;
    public static final long FEAT_NO_DRM           = 256L;
    public static final long FEAT_NO_GPS           = 512L;
    public static final long FEAT_NO_CPU_REV       = 1024L;
    public static final long FEAT_NO_MANUFACTURER  = 2048L;
    public static final long FEAT_NO_GL_EXT        = 4096L;
    public static final long FEAT_NO_INPUTS        = 8192L;
    public static final long FEAT_NO_AUDIO         = 16384L;
    public static final long FEAT_NO_CHARGER       = 32768L;

    /** Private constructor: this class only provides static entry points. */
    private ZygiskNull() {
    }

    /**
     * Loads every Java hiding rule for this app process.
     * Used by: native load_dex_and_install() through JNI.
     * Calls: RuleEngine.install(long).
     * A static Java entry point keeps reflection and Binder proxy work inside
     * ART, where Build fields and ServiceManager live.
     */
    public static void install(long flags) {
        RuleEngine.install(flags);
        android.util.Log.i("ZygiskNull", "rules loaded");
    }

    /** Installs rules that need a running ActivityThread.
     * Used by: native postAppSpecialize() when features is on.
     * Calls: RuleEngine.installLate(). */
    public static void installLate() {
        RuleEngine.installLate();
    }
}
