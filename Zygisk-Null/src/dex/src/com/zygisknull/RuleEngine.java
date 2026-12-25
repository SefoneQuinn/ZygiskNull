package com.zygisknull;

import java.lang.reflect.Field;
import java.lang.reflect.Modifier;

/**
 * Applies the Build field and framework service hiding rules.
 * Used by: ZygiskNull.install(long).
 */
final class RuleEngine {

    /** Private constructor: this class only provides static rule methods. */
    private RuleEngine() {
    }

    /**
     * Replaces ActivityThread.sPackageManager after the app process is up.
     * Used by: ZygiskNull.installLate(), called from native
     * postAppSpecialize() when the features switch is on.
     * Calls: PmsProxy.install().
     * ActivityThread does not exist at preAppSpecialize, so the cached
     * package manager can only be swapped once specialization has finished.
     */
    static void installLate() {
        try {
            PmsProxy.install();
        } catch (Throwable t) {
            android.util.Log.w("ZygiskNull", "package features did not load", t);
        }
    }

    /**
     * Rewrites Build fields, then installs the service proxies.
     * Used by: ZygiskNull.install(long).
     * Calls: applyBuildRules(long), BinderHook.install(long).
     * Build fields and service proxies are independent, so a service setup
     * failure is logged without undoing the Build fields already applied.
     */
    static void install(long flags) {
        applyBuildRules(flags);
        try {
            BinderHook.install(flags);
        } catch (Throwable t) {
            android.util.Log.w("ZygiskNull", "service rules did not load", t);
        }
    }

    /** One Build field rule: exact field names, name substrings and its switch.
     * Used by: BUILD_RULES, applyBuildRules(long), valueFor(BuildRule,String). */
    private static final class BuildRule {
        final String label;
        final String[] exactNames;
        final String[] patterns;
        final boolean cpuRev;

        BuildRule(String label, String[] exactNames, String[] patterns, boolean cpuRev) {
            this.label = label;
            this.exactNames = exactNames;
            this.patterns = patterns;
            this.cpuRev = cpuRev;
        }
    }

    /** manufacturer runs after cpu_rev and overwrites the fields they share.
     * Used by: applyBuildRules(long). */
    private static final BuildRule[] BUILD_RULES = new BuildRule[] {
        new BuildRule("cpu_rev",
                new String[] { "BOARD", "HARDWARE", "SOC_MANUFACTURER",
                               "SOC_MODEL", "SOC" },
                new String[] { "board", "hardware", "soc" }, true),
        new BuildRule("manufacturer",
                new String[] { "MANUFACTURER", "BRAND", "PRODUCT", "DEVICE",
                               "BOARD", "HARDWARE", "SOC_MANUFACTURER", "SOC" },
                new String[] { "manufacturer", "brand", "product", "device",
                               "board", "hardware", "soc" }, false),
    };

    /**
     * Rewrites static String fields on android.os.Build that match an enabled rule.
     * Used by: RuleEngine.install(long).
     * Calls: valueFor(BuildRule,String), rewrite(Field,String).
     * Reflection is used because app bytecode reads Build values directly with
     * getstatic, so there is no JNI or libc call to intercept. Exact names
     * cover stock Android and substrings catch vendor added fields.
     */
    private static void applyBuildRules(long flags) {
        Class<?> build;
        try {
            build = Class.forName("android.os.Build");
        } catch (Throwable t) {
            android.util.Log.w("ZygiskNull", "Build class not found", t);
            return;
        }
        Field[] fields = build.getDeclaredFields();
        for (int r = 0; r < BUILD_RULES.length; r++) {
            BuildRule rule = BUILD_RULES[r];
            long bit = rule.cpuRev ? ZygiskNull.FEAT_NO_CPU_REV
                                   : ZygiskNull.FEAT_NO_MANUFACTURER;
            if ((flags & bit) == 0) continue;
            int count = 0;
            for (int i = 0; i < fields.length; i++) {
                Field f = fields[i];
                if (!Modifier.isStatic(f.getModifiers()) || f.getType() != String.class) continue;
                String name = f.getName();
                String upper = name.toUpperCase(java.util.Locale.ROOT);
                String low = name.toLowerCase(java.util.Locale.ROOT);
                boolean exact = false;
                for (int b = 0; b < rule.exactNames.length; b++) {
                    if (upper.equals(rule.exactNames[b])) { exact = true; break; }
                }
                boolean pattern = false;
                if (!exact) {
                    for (int p = 0; p < rule.patterns.length; p++) {
                        if (low.contains(rule.patterns[p])) { pattern = true; break; }
                    }
                }
                if (!exact && !pattern) continue;
                String value = valueFor(rule, upper);
                try {
                    rewrite(f, value);
                    count++;
                } catch (Throwable ignored) {

                }
            }
            android.util.Log.i("ZygiskNull",
                    "changed " + count + " Build fields for " + rule.label);
        }
    }

    /**
     * Picks a generic replacement for one Build field name.
     * Used by: applyBuildRules(long).
     * Nonempty values keep apps that parse hardware or SoC fields from failing
     * on an empty string.
     */
    private static String valueFor(BuildRule rule, String upper) {
        if (rule.cpuRev) {
            if (upper.equals("BOARD") || upper.equals("SOC")) return "sdm845";
            if (upper.equals("HARDWARE")) return "qcom";
            if (upper.equals("SOC_MANUFACTURER")) return "Qualcomm";
            if (upper.equals("SOC_MODEL")) return "SDM845";
            return "qcom";
        }
        if (upper.equals("BRAND")) return "generic";
        if (upper.equals("HARDWARE")) return "unknown";
        return "";
    }

    /**
     * Writes a new value into a static final String field on android.os.Build.
     * Used by: applyBuildRules(long).
     * Reflection writes the field directly instead of intercepting Build class
     * initialization, which has already run by the time the app is specialized.
     * The FINAL bit is cleared on the Field object so Field.set accepts the
     * write, and setAccessible(true) bypasses hidden API checks.
     */
    private static void rewrite(Field f, String newValue) throws Throwable {
        f.setAccessible(true);
        try {
            Field modifiers = Field.class.getDeclaredField("modifiers");
            modifiers.setAccessible(true);
            modifiers.setInt(f, f.getModifiers() & ~Modifier.FINAL);
        } catch (Throwable ignored) {
            // setAccessible(true) is enough on most API levels.
        }
        f.set(null, newValue);
    }
}
