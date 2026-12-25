package com.zygisknull;

import android.os.IBinder;
import java.lang.reflect.Array;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Replaces ServiceManager.sServiceManager with a proxy that wraps selected
 * Android framework services.
 *
 * App service lookups go through ServiceManager.getService(), so replacing one
 * static field intercepts all of them. This avoids ART method hooking and
 * avoids decoding raw Binder transactions for every AIDL interface.
 * Installed by: RuleEngine.install(long) through BinderHook.install(long).
 */
final class BinderHook {

    private static final String TAG = "ZygiskNull";
    private static boolean installed;

    /** Built-in service rules in a small INI-like text format.
     * Used by: loadConf(). */
    static final String DEFAULT_CONF =
            "[media.camera]\n"
          + "interface = android.hardware.ICameraService\n"
          + "feat = camera\n"
          + "method = getNumberOfCameras 0\n"
          + "method = addListener empty\n"
          + "method = removeListener empty\n"
          + "method = getConcurrentCameraIds empty\n"
          + "method-pattern = numberofcameras 0\n"
          + "method-pattern = concurrentcameraids empty\n"
          + "\n"
          + "[input]\n"
          + "interface = android.hardware.input.IInputManager\n"
          + "feat = input\n"
          + "method = getInputDeviceIds empty\n"
          + "method = getInputDevice null\n"
          + "method-pattern = inputdevice null\n"
          + "\n"
          + "[package]\n"
          + "interface = android.content.pm.IPackageManager\n"
          + "feat = features\n"
          + "method = hasSystemFeature false\n"
          + "method = getSystemAvailableFeatures empty\n"
          + "method-pattern = systemfeature false\n"
          + "method-pattern = availablefeature empty\n"
          + "\n"
          + "[usb]\n"
          + "interface = android.hardware.usb.IUsbManager\n"
          + "feat = usb\n"
          + "method = getDeviceList empty\n"
          + "method = getAccessoryList null\n"
          + "method-pattern = devicelist empty\n"
          + "method-pattern = accessorylist null\n"
          + "\n"
          + "[location]\n"
          + "interface = android.location.ILocationManager\n"
          + "feat = gps\n"
          + "\n"
          + "method = getAllProviders list:passive\n"
          + "method = getProviders list:passive\n"
          + "method = getBestProvider str:passive\n"
          + "method = hasProvider false | passive=true\n"
          + "method = isProviderEnabledForUser false\n"
          + "method = isLocationEnabledForUser false\n"
          + "method = isAdasGnssLocationEnabledForUser false\n"
          + "method = getProviderProperties null\n"
          + "method = isProviderPackage false | com.example.locprovider=true\n"
          + "method = getProviderPackages list:com.example.locprovider\n"
          + "method = getNetworkProviderPackage str:com.example.locprovider\n"
          + "method = getExtraLocationControllerPackage null\n"
          + "method = isExtraLocationControllerPackageEnabled false\n"
          + "\n"
          + "method = getLastLocation null\n"
          + "method = getCurrentLocation null\n"
          + "\n"
          + "method = registerLocationListener empty\n"
          + "method = unregisterLocationListener empty\n"
          + "method = registerLocationPendingIntent empty\n"
          + "method = unregisterLocationPendingIntent empty\n"
          + "method = requestGeofence empty\n"
          + "method = removeGeofence empty\n"
          + "method = sendExtraCommand false\n"
          + "\n"
          + "method = getGnssYearOfHardware 0\n"
          + "method = getGnssBatchSize 0\n"
          + "method = getGnssHardwareModelName str:Unknown\n"
          + "method = registerGnssStatusCallback empty\n"
          + "method = unregisterGnssStatusCallback empty\n"
          + "method = addGnssMeasurementsListener empty\n"
          + "method = removeGnssMeasurementsListener empty\n"
          + "method = addGnssNavigationMessageListener empty\n"
          + "method = removeGnssNavigationMessageListener empty\n"
          + "method = addGnssAntennaInfoListener empty\n"
          + "method = removeGnssAntennaInfoListener empty\n"
          + "method = startGnssBatch empty\n"
          + "method = stopGnssBatch empty\n"
          + "method = flushGnssBatch empty\n"
          + "method-pattern = provider false\n"
          + "method-pattern = gnss empty\n"
          + "method-pattern = geofence empty\n"
          + "method-pattern = lastlocation null\n"
          + "method-pattern = currentlocation null\n";

    /** Private constructor: installation runs through static install(long). */
    private BinderHook() {
    }

    /** One service and its answer rules.
     * Built by: parse(String). Used by: install(long) and the proxy handlers. */
    static final class Spec {
        final String service;                 // name in ServiceManager
        String iface;                         // AIDL interface = binder descriptor
        long featBits;                        // active when any of these FEAT bits is set
        final Map<String, String> answers =   // exact method name -> answer token
                new LinkedHashMap<String, String>();
        final Map<String, String> methodPatterns = // name substring -> answer token
                new LinkedHashMap<String, String>();
        final Map<String, Map<String, String>> argAnswers =   // method -> (first String arg -> answer token)
                new HashMap<String, Map<String, String>>();
        Class<?> ifaceClass;
        Method asInterface;                   // iface$Stub.asInterface(IBinder)

        Spec(String service) {
            this.service = service;
        }
    }

    // config

    /**
     * Turns a switch name in DEFAULT_CONF into a ZygiskNull feature bit.
     * Used by: parse(String).
     * Named switches keep the rule text readable; the numeric fallback accepts
     * raw bit masks without changing the parser.
     */
    static long parseFeat(String v) {
        String s = v.trim().toLowerCase(java.util.Locale.ROOT);
        if (s.equals("sensors")) return ZygiskNull.FEAT_NO_SENSORS;
        if (s.equals("features") || s.equals("feature")) return ZygiskNull.FEAT_NO_FEATURES;
        if (s.equals("codecs")) return ZygiskNull.FEAT_NO_CODECS;
        if (s.equals("usb")) return ZygiskNull.FEAT_NO_USB;
        if (s.equals("camera")) return ZygiskNull.FEAT_NO_CAMERA;
        if (s.equals("drm")) return ZygiskNull.FEAT_NO_DRM;
        if (s.equals("gps") || s.equals("location")) return ZygiskNull.FEAT_NO_GPS;
        if (s.equals("cpu_rev")) return ZygiskNull.FEAT_NO_CPU_REV;
        if (s.equals("manufacturer")) return ZygiskNull.FEAT_NO_MANUFACTURER;
        if (s.equals("gl_ext")) return ZygiskNull.FEAT_NO_GL_EXT;
        if (s.equals("input") || s.equals("inputs")) return ZygiskNull.FEAT_NO_INPUTS;
        try {
            return Long.decode(s);
        } catch (NumberFormatException e) {
            try {
                return Long.parseLong(s);
            } catch (NumberFormatException e2) {
                return 0L;
            }
        }
    }

    /**
     * Parses DEFAULT_CONF text into Spec objects.
     * Used by: loadConf(). Calls: parseFeat(String).
     * Exact method lines stay predictable on stock Android, while
     * method-pattern lines catch renamed vendor methods by substring. A later
     * block for the same service replaces the earlier one.
     */
    static List<Spec> parse(String text) {
        List<Spec> out = new ArrayList<Spec>();
        Spec cur = null;
        for (String raw : text.split("\n")) {
            String line = raw.trim();
            if (line.length() == 0 || line.charAt(0) == '#') {
                continue;
            }
            if (line.charAt(0) == '[' && line.charAt(line.length() - 1) == ']') {
                String name = line.substring(1, line.length() - 1).trim();
                cur = null;
                if (name.length() > 0) {
                    for (int i = out.size() - 1; i >= 0; i--) {   // later block wins
                        if (out.get(i).service.equals(name)) {
                            out.remove(i);
                        }
                    }
                    cur = new Spec(name);
                    out.add(cur);
                }
                continue;
            }
            if (cur == null) {
                continue;
            }
            int eq = line.indexOf('=');
            if (eq <= 0) {
                android.util.Log.w(TAG, "ignoring line " + line);
                continue;
            }
            String key = line.substring(0, eq).trim();
            String val = line.substring(eq + 1).trim();
            int hash = val.indexOf(" #");
            if (hash >= 0) {
                val = val.substring(0, hash).trim();
            }
            if (key.equals("interface")) {
                cur.iface = val;
            } else if (key.equals("feat")) {
                cur.featBits = parseFeat(val);
            } else if (key.equals("method-pattern")) {
                String[] p = val.split("\\s+");
                if (p.length >= 2 && p[0].length() > 0) {
                    cur.methodPatterns.put(
                            p[0].toLowerCase(java.util.Locale.ROOT), p[1]);
                }
            } else if (key.equals("method")) {
                // method = <name> [answer]
                String[] p = val.split("\\s+");
                if (p.length >= 1 && p[0].length() > 0) {
                    String name = p[0];
                    String ans = "empty";
                    int i = 1;
                    if (i < p.length && !p[i].equals("|")) {
                        ans = p[i];
                        i++;
                    }
                    cur.answers.put(name, ans);
                    if (i < p.length && p[i].equals("|")) {
                        Map<String, String> byArg = new HashMap<String, String>();
                        for (int j = i + 1; j < p.length; j++) {
                            int e = p[j].indexOf('=');
                            if (e > 0) {
                                byArg.put(p[j].substring(0, e), p[j].substring(e + 1));
                            }
                        }
                        if (!byArg.isEmpty()) {
                            cur.argAnswers.put(name, byArg);
                        }
                    }
                }
            } else {
                android.util.Log.w(TAG, "unknown setting " + key);
            }
        }
        return out;
    }

    /** Returns the built-in rule text.
     * Used by: install(long). Calls: parse(String).
     * Keeping this separate from parse leaves one place to change the source
     * of the rules. */
    private static List<Spec> loadConf() {
        return parse(DEFAULT_CONF);
    }

    /**
     * Loads the AIDL interface class and its Stub.asInterface(IBinder) method.
     * Used by: install(long).
     * asInterface is the standard AIDL bridge from an IBinder to a typed
     * interface, so generated Stub code handles transaction encoding for
     * every method.
     */
    static boolean resolve(Spec s) {
        try {
            s.ifaceClass = Class.forName(s.iface);
            Class<?> stub = Class.forName(s.iface + "$Stub");
            s.asInterface = stub.getMethod("asInterface", IBinder.class);
            return true;
        } catch (Throwable t) {
            android.util.Log.w(TAG, "could not find " + s.iface + " for " + s.service);
            return false;
        }
    }

    // install

    /**
     * Installs the ServiceManager proxy once per app process.
     * Used by: RuleEngine.install(long).
     * Calls: loadConf(), resolve(Spec); creates SmHandler and the
     * IServiceManager proxy.
     * Replacing ServiceManager.sServiceManager catches every app service
     * lookup through one Java static field instead of hooking ART or
     * system_server. When the field is still null at app start, the real
     * IServiceManager is built from BinderInternal.getContextObject(), the
     * same way ServiceManager builds it.
     */
    static synchronized void install(long flags) throws Throwable {
        if (installed) {
            return;
        }
        Map<String, Spec> active = new HashMap<String, Spec>();
        for (Spec s : loadConf()) {
            boolean on = (s.featBits != 0 && (flags & s.featBits) != 0);
            if (!on) {
                continue;
            }
            if (s.iface == null || s.iface.length() == 0
                    || (s.answers.isEmpty() && s.methodPatterns.isEmpty())) {
                android.util.Log.w(TAG, "missing rules for " + s.service);
                continue;
            }
            if (resolve(s)) {
                active.put(s.service, s);
            }
        }
        if (active.isEmpty()) {
            return;
        }

        // ServiceManager plumbing
        Class<?> smClass = Class.forName("android.os.ServiceManager");
        java.lang.reflect.Field smField = smClass.getDeclaredField("sServiceManager");
        smField.setAccessible(true);
        Class<?> ismClass = Class.forName("android.os.IServiceManager");

        Object existing = smField.get(null);
        Method getCtx = null;
        Method allowBlocking = null;
        Method smAsInterface = null;
        if (existing == null) {
            // Real ServiceManager is not up yet; create it here.
            Class<?> bi = Class.forName("com.android.internal.os.BinderInternal");
            getCtx = bi.getDeclaredMethod("getContextObject");
            getCtx.setAccessible(true);
            Class<?> smn = Class.forName("android.os.ServiceManagerNative");
            smAsInterface = smn.getDeclaredMethod("asInterface", IBinder.class);
            smAsInterface.setAccessible(true);
            try {
                allowBlocking = Class.forName("android.os.Binder")
                        .getDeclaredMethod("allowBlocking", IBinder.class);
                allowBlocking.setAccessible(true);
            } catch (Throwable ignored) {
                allowBlocking = null; // optional
            }
        }

        SmHandler handler = new SmHandler(existing, getCtx, allowBlocking,
                smAsInterface, active);
        Object proxy = Proxy.newProxyInstance(ismClass.getClassLoader(),
                new Class<?>[] { ismClass }, handler);
        smField.set(null, proxy);
        installed = true;
        // ServiceManager.getService() checks sCache before the service manager.
        // Update only cached entries for active services; wrapping every cached
        // service disturbed app startup.
        try {
            Field cacheField = smClass.getDeclaredField("sCache");
            cacheField.setAccessible(true);
            Map<String, IBinder> cache = (Map<String, IBinder>) cacheField.get(null);
            if (cache != null) {
                for (Spec s : active.values()) {
                    IBinder cached = cache.get(s.service);
                    if (cached != null) {
                        cache.put(s.service, (IBinder) handler.wrap(s, cached));
                        android.util.Log.i(TAG, "hid cached service " + s.service);
                    }
                }
            }
        } catch (Throwable t) {
            android.util.Log.w(TAG, "could not update cached services", t);
        }
        android.util.Log.i(TAG, "active services " + active.keySet());
    }

    // util

    /**
     * Unwraps InvocationTargetException so callers see the real Binder error.
     * Used by: SmHandler.invoke, BinderHandler.invoke, ServiceHandler.invoke.
     * RemoteException detection in SmHandler depends on the underlying cause.
     */
    private static Throwable unwrap(InvocationTargetException e) {
        return e.getCause() != null ? e.getCause() : e;
    }

    /** Sentinel returned when an invocation is not an Object method.
     * Used by: SmHandler.invoke, BinderHandler.invoke, ServiceHandler.invoke. */
    private static final Object NOT_OBJECT_METHOD = new Object();

    /**
     * Handles equals, hashCode and toString on a proxy locally.
     * Used by: SmHandler.invoke, BinderHandler.invoke, ServiceHandler.invoke.
     * Object methods have no Binder transaction code, so forwarding them
     * would throw. Identity semantics also have to match java.lang.reflect.Proxy.
     */
    private static Object objectMethod(Object proxy, Method m, Object[] args) {
        String n = m.getName();
        if (m.getParameterTypes().length == 1 && "equals".equals(n)) {
            return Boolean.valueOf(proxy == args[0]);
        }
        if (m.getParameterTypes().length == 0 && "hashCode".equals(n)) {
            return Integer.valueOf(System.identityHashCode(proxy));
        }
        if (m.getParameterTypes().length == 0 && "toString".equals(n)) {
            return "ZygiskNull-proxy@" + Integer.toHexString(System.identityHashCode(proxy));
        }
        return NOT_OBJECT_METHOD;
    }

    /**
     * Returns a typed empty value for a Java or AIDL return type.
     * Used by: answer(Class,String).
     * Returning the exact declared type avoids ClassCastException in the
     * caller. ParceledListSlice is built through its List constructor because
     * IPackageManager returns that wrapper instead of a plain List.
     */
    static Object emptyFor(Class<?> rt) {
        if (rt == void.class) return null;
        if (rt == boolean.class) return Boolean.FALSE;
        if (rt == int.class) return Integer.valueOf(0);
        if (rt == long.class) return Long.valueOf(0L);
        if (rt == short.class) return Short.valueOf((short) 0);
        if (rt == byte.class) return Byte.valueOf((byte) 0);
        if (rt == char.class) return Character.valueOf((char) 0);
        if (rt == float.class) return Float.valueOf(0f);
        if (rt == double.class) return Double.valueOf(0d);
        if (rt.isArray()) return Array.newInstance(rt.getComponentType(), 0);
        if (rt == List.class || rt == java.util.Collection.class) return Collections.emptyList();
        if (rt == Set.class) return Collections.emptySet();
        if (rt == Map.class) return Collections.emptyMap();
        if (java.util.HashMap.class.isAssignableFrom(rt)) return new java.util.HashMap();
        if ("android.content.pm.ParceledListSlice".equals(rt.getName())) {
            try {
                Class<?> plc = Class.forName("android.content.pm.ParceledListSlice");
                java.lang.reflect.Constructor<?> c = plc.getConstructor(List.class);
                return c.newInstance(Collections.emptyList());
            } catch (Throwable ignored) {
                return null;
            }
        }
        return null;
    }

    /**
     * Converts a rule token (empty, null, true, false, a number, str:...,
     * list:...) into an object of the method's return type.
     * Used by: ServiceHandler.invoke. Calls: emptyFor(Class).
     * Rule text is type neutral, so conversion happens against
     * m.getReturnType(). A token that does not fit falls back to emptyFor.
     */
    static Object answer(Class<?> rt, String token) {
        if (rt == void.class) return null;
        String t = token == null ? "empty" : token;
        if (t.equals("null")) {
            return rt.isPrimitive() ? emptyFor(rt) : null;
        }
        if (t.startsWith("str:")) {
            return rt == String.class || rt == CharSequence.class ? t.substring(4) : emptyFor(rt);
        }
        if (t.startsWith("list:")) {
            String body = t.substring(5);
            String[] items = body.length() == 0 ? new String[0] : body.split(",");
            if (rt == String[].class) {
                return items;
            }
            if (rt == List.class || rt == java.util.Collection.class) {
                return new ArrayList<String>(Arrays.asList(items));
            }
            if (rt == Set.class) {
                return new HashSet<String>(Arrays.asList(items));
            }
            return emptyFor(rt);
        }
        if (rt == boolean.class) {
            if (t.equalsIgnoreCase("true")) return Boolean.TRUE;
            return Boolean.FALSE;
        }
        if (rt.isPrimitive() && rt != char.class) {
            try {
                long v = Long.parseLong(t);
                if (rt == int.class) return Integer.valueOf((int) v);
                if (rt == long.class) return Long.valueOf(v);
                if (rt == short.class) return Short.valueOf((short) v);
                if (rt == byte.class) return Byte.valueOf((byte) v);
                if (rt == float.class) return Float.valueOf((float) v);
                if (rt == double.class) return Double.valueOf((double) v);
            } catch (NumberFormatException ignored) {
                // fall through to empty
            }
        }
        return emptyFor(rt);
    }

    // IServiceManager proxy

    /** InvocationHandler for the android.os.IServiceManager proxy.
     * Created by: BinderHook.install(long). Calls: objectMethod, unwrap, wrap. */
    static final class SmHandler implements InvocationHandler {
        private volatile Object realSm;
        private final Method getCtx;
        private final Method allowBlocking;
        private final Method smAsInterface;
        private final Map<String, Spec> specs;
        private final Map<String, Spec> ifaceSpecs = new HashMap<String, Spec>();
        private final Map<String, Object[]> cache = new HashMap<String, Object[]>();

        /** Stores the real ServiceManager and reflection handles, and indexes
         * specs by AIDL interface descriptor for vendor ROMs that register the
         * same interface under a different service name.
         * Used by: BinderHook.install(long). */
        SmHandler(Object realSm, Method getCtx, Method allowBlocking,
                  Method smAsInterface, Map<String, Spec> specs) {
            this.realSm = realSm;
            this.getCtx = getCtx;
            this.allowBlocking = allowBlocking;
            this.smAsInterface = smAsInterface;
            this.specs = specs;
            // Also match by AIDL interface descriptor on vendor ROMs.
            for (Spec s : specs.values()) {
                if (s.iface != null) ifaceSpecs.put(s.iface, s);
            }
        }

        /** Returns the real IServiceManager, creating it lazily through
         * BinderInternal.getContextObject() and ServiceManagerNative.asInterface().
         * Used by: SmHandler.invoke. */
        /** Creates the real typed AIDL interface lazily through Stub.asInterface.
         * Used by: ServiceHandler.invoke. */
        private Object real() throws Throwable {
            Object r = realSm;
            if (r != null) {
                return r;
            }
            synchronized (this) {
                if (realSm == null) {
                    Object ctx = getCtx.invoke(null);
                    if (allowBlocking != null) {
                        ctx = allowBlocking.invoke(null, ctx);
                    }
                    realSm = smAsInterface.invoke(null, ctx);
                }
                return realSm;
            }
        }

        /**
         * Forwards IServiceManager calls and wraps lookups for active services.
         * Used by: the IServiceManager proxy from BinderHook.install(long).
         * Calls: objectMethod, unwrap, real, wrap.
         * Only getService, checkService and waitForService return wrapped
         * Binders; other calls pass through. On RemoteException the cached
         * proxy is refreshed and the call retried once for unrelated services.
         */
        @Override
        public Object invoke(Object proxy, Method m, Object[] args) throws Throwable {
            Object o = objectMethod(proxy, m, args);
            if (o != NOT_OBJECT_METHOD) {
                return o;
            }
            Object result;
            try {
                result = m.invoke(real(), args);
            } catch (InvocationTargetException e) {
                Throwable cause = unwrap(e);
                // Refresh the cached proxy and retry once for other services.
                if (cause instanceof android.os.RemoteException) {
                    synchronized (this) { realSm = null; }
                    try {
                        result = m.invoke(real(), args);
                    } catch (InvocationTargetException e2) {
                        String name = m.getName();
                        boolean targeted = args != null && args.length >= 1
                                && args[0] instanceof String && specs.containsKey(args[0]);
                        if (!targeted && ("getService".equals(name)
                                || "checkService".equals(name)
                                || "waitForService".equals(name))) {
                            android.util.Log.w(TAG, "could not reach " + name);
                            return null;
                        }
                        throw unwrap(e2);
                    }
                } else {
                    throw cause;
                }
            }
            String n = m.getName();
            if (result != null && args != null && args.length >= 1
                    && args[0] instanceof String
                    && ("getService".equals(n) || "checkService".equals(n)
                        || "waitForService".equals(n))) {
                Spec s = specs.get((String) args[0]);
                if (s == null && result instanceof IBinder) {
                    try {
                        String desc = ((IBinder) result).getInterfaceDescriptor();
                        if (desc != null) s = ifaceSpecs.get(desc);
                    } catch (Throwable ignored) {
                    }
                }
                if (s != null) {
                    try {
                        return wrap(s, (IBinder) result);
                    } catch (Throwable t) {
                        android.util.Log.w(TAG, "could not hide " + s.service, t);
                    }
                }
            }
            return result;
        }

        /**
         * Builds and caches the two proxies for one wrapped service.
         * Used by: SmHandler.invoke.
         * Creates: BinderHandler for the IBinder, ServiceHandler for the AIDL
         * interface.
         * getService returns an IBinder, and Stub.asInterface calls
         * queryLocalInterface on it to get the typed interface, so both
         * layers must be wrapped. Caching by realBinder keeps proxy identity
         * stable.
         */
        Object wrap(Spec s, IBinder realBinder) {
            synchronized (cache) {
                Object[] c = cache.get(s.service);
                if (c != null && c[0] == realBinder) {
                    return c[1];
                }
                BinderHandler bh = new BinderHandler(s, realBinder);
                IBinder bp = (IBinder) Proxy.newProxyInstance(
                        IBinder.class.getClassLoader(),
                        new Class<?>[] { IBinder.class }, bh);
                ServiceHandler sh = new ServiceHandler(s, realBinder, bp);
                bh.iface = Proxy.newProxyInstance(s.ifaceClass.getClassLoader(),
                        new Class<?>[] { s.ifaceClass }, sh);
                cache.put(s.service, new Object[] { realBinder, bp });
                android.util.Log.i(TAG, "hid service " + s.service);
                return bp;
            }
        }
    }

    // IBinder proxy

    /** InvocationHandler for the wrapped IBinder returned by getService.
     * Created by: SmHandler.wrap(Spec,IBinder). */
    private static final class BinderHandler implements InvocationHandler {
        private final Spec spec;
        private final IBinder real;
        volatile Object iface;   // proxy of the AIDL interface

        /** Stores the spec and the real binder.
         * Used by: SmHandler.wrap(Spec,IBinder). */
        BinderHandler(Spec spec, IBinder real) {
            this.spec = spec;
            this.real = real;
        }

        /**
         * Returns the wrapped AIDL interface for queryLocalInterface and
         * forwards all other IBinder calls to the real binder.
         * Used by: the IBinder proxy from SmHandler.wrap(Spec,IBinder).
         * Calls: objectMethod, unwrap.
         * Stub.asInterface relies on queryLocalInterface; forwarding transact
         * and linkToDeath keeps non hidden Binder behaviour intact.
         */
        @Override
        public Object invoke(Object proxy, Method m, Object[] args) throws Throwable {
            Object o = objectMethod(proxy, m, args);
            if (o != NOT_OBJECT_METHOD) {
                return o;
            }
            if ("queryLocalInterface".equals(m.getName()) && args != null
                    && args.length == 1 && spec.iface.equals(args[0])
                    && iface != null) {
                return iface;
            }
            try {
                return m.invoke(real, args);
            } catch (InvocationTargetException e) {
                throw unwrap(e);
            }
        }
    }

    // AIDL interface proxy

    /** InvocationHandler for the wrapped AIDL interface.
     * Created by: SmHandler.wrap(Spec,IBinder). */
    private static final class ServiceHandler implements InvocationHandler {
        private final Spec spec;
        private final IBinder realBinder;
        private final IBinder binderProxy;
        private volatile Object realIface;
        private final Set<String> logged = new HashSet<String>();

        /** Stores the spec, real IBinder and wrapped IBinder.
         * Used by: SmHandler.wrap(Spec,IBinder). */
        ServiceHandler(Spec spec, IBinder realBinder, IBinder binderProxy) {
            this.spec = spec;
            this.realBinder = realBinder;
            this.binderProxy = binderProxy;
        }

        /** Returns the real IServiceManager, creating it lazily through
         * BinderInternal.getContextObject() and ServiceManagerNative.asInterface().
         * Used by: SmHandler.invoke. */
        /** Creates the real typed AIDL interface lazily through Stub.asInterface.
         * Used by: ServiceHandler.invoke. */
        private Object real() throws Throwable {
            Object r = realIface;
            if (r == null) {
                synchronized (this) {
                    if (realIface == null) {
                        realIface = spec.asInterface.invoke(null, realBinder);
                    }
                    r = realIface;
                }
            }
            return r;
        }

        /**
         * Returns configured answers or forwards to the real AIDL interface.
         * Used by: the AIDL proxy from SmHandler.wrap(Spec,IBinder).
         * Calls: objectMethod, answer, real, unwrap.
         * Exact method names are checked before name patterns so stock Android
         * stays precise while vendor renamed methods still match. asBinder
         * returns the wrapped IBinder so both proxies point at each other.
         * Logged methods are recorded once to avoid repeating a message on
         * every call.
         */
        @Override
        public Object invoke(Object proxy, Method m, Object[] args) throws Throwable {
            Object o = objectMethod(proxy, m, args);
            if (o != NOT_OBJECT_METHOD) {
                return o;
            }
            String n = m.getName();
            if ("asBinder".equals(n) && m.getParameterTypes().length == 0) {
                return binderProxy;
            }
            // Exact method name first, then name patterns for vendor ROMs.
            String token = spec.answers.get(n);
            String source = "exact";
            if (token == null && !spec.methodPatterns.isEmpty()) {
                String low = n.toLowerCase(java.util.Locale.ROOT);
                for (Map.Entry<String, String> e : spec.methodPatterns.entrySet()) {
                    if (low.contains(e.getKey())) {
                        token = e.getValue();
                        source = "dynamic";
                        break;
                    }
                }
            }
            if (token != null) {
                Map<String, String> byArg = spec.argAnswers.get(n);
                if (byArg != null && args != null && args.length > 0
                        && args[0] instanceof String) {
                    String specific = byArg.get((String) args[0]);
                    if (specific != null) {
                        token = specific;
                    }
                }
                boolean first;
                synchronized (logged) {
                    first = logged.add(source + ":" + n);
                }
                if (first) {
                    android.util.Log.i(TAG, "hid " + spec.service + "." + n + " with " + token);
                }
                return answer(m.getReturnType(), token);
            }
            try {
                return m.invoke(real(), args);
            } catch (InvocationTargetException e) {
                throw unwrap(e);
            }
        }
    }
}
