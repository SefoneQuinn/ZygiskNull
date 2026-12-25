package com.zygisknull;

import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;

/**
 * Replaces ActivityThread.sPackageManager so cached PackageManager lookups
 * cannot bypass the ServiceManager proxy.
 * Used by: RuleEngine.installLate(), called from native postAppSpecialize()
 * when the features switch is on.
 */
final class PmsProxy {

    private PmsProxy() {
    }

    /** Wraps the cached IPackageManager in ActivityThread once per process. */
    static void install() throws Throwable {
        Class<?> atClass = Class.forName("android.app.ActivityThread");
        Field sPm = atClass.getDeclaredField("sPackageManager");
        sPm.setAccessible(true);
        Object real = sPm.get(null);
        if (real == null) {
            Method getPm = atClass.getMethod("getPackageManager");
            real = getPm.invoke(null);
        }
        if (real == null) return;
        if (real instanceof Proxy
                && ((Proxy) real).getInvocationHandler(real) instanceof PmsHandler) return;

        Class<?> iPm = Class.forName("android.content.pm.IPackageManager");
        Object proxy = Proxy.newProxyInstance(
                iPm.getClassLoader(), new Class<?>[] { iPm }, new PmsHandler(real));
        sPm.set(null, proxy);
        android.util.Log.i("ZygiskNull", "hid package features");
    }

    /** InvocationHandler for ActivityThread.sPackageManager.
     * Created by: PmsProxy.install(). */
    private static final class PmsHandler implements InvocationHandler {
        private final Object real;

        PmsHandler(Object real) {
            this.real = real;
        }

        /**
         * Answers the two feature queries and forwards everything else.
         * Used by: the IPackageManager proxy from PmsProxy.install().
         * Calls: BinderHook.emptyFor(Class).
         * Return type comes from the method so both ParceledListSlice and
         * FeatureInfo[] overloads get an empty value of the exact type.
         */
        @Override
        public Object invoke(Object proxy, Method m, Object[] args) throws Throwable {
            String name = m.getName();
            if ("hasSystemFeature".equals(name)) {
                return Boolean.FALSE;
            }
            if ("getSystemAvailableFeatures".equals(name)) {
                return BinderHook.emptyFor(m.getReturnType());
            }
            try {
                return m.invoke(real, args);
            } catch (InvocationTargetException e) {
                throw e.getCause() != null ? e.getCause() : e;
            }
        }
    }
}
