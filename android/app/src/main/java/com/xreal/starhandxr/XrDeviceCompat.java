package com.xreal.starhandxr;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.hardware.Sensor;
import android.hardware.SensorManager;
import android.hardware.display.DeviceProductInfo;
import android.hardware.display.DisplayManager;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbManager;
import android.os.Build;
import android.os.Process;
import android.util.Log;
import android.view.Display;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.Window;
import android.view.WindowManager;

import java.io.BufferedReader;
import java.io.File;
import java.io.InputStreamReader;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * Multi-Device & Multi-Glasses Hardware Compatibility Engine:
 *  1) Genuine XREAL Beam Pro (NebulaOS 2.0 / Android 14, X4000 / product=eva)
 *  2) Flagship phones with ported NebulaOS (com.xreal.evapro.nebula, e.g. OnePlus 13 / 8 Elite / 8 Gen 3)
 *  3) Direct-DP phones without Nebula or with legacy phone Nebula (e.g. Samsung Flip6 / S series)
 *  4) Full glasses lineup: Air / Air 2 / Air 2 Pro / Air 2 Ultra (6DoF+Hand) & XREAL One / One Pro / 1S (X1 chip)
 */
public final class XrDeviceCompat {
    private static final String TAG = "StarHandXR";

    public static final int XREAL_USB_VID = 0x3318;
    public static final int NREAL_LEGACY_VID = 0x0486;

    // Display.TYPE_* constants (hidden in public android.jar, queried via reflection)
    public static final int DISPLAY_TYPE_UNKNOWN = 0;
    public static final int DISPLAY_TYPE_INTERNAL = 1;
    public static final int DISPLAY_TYPE_EXTERNAL = 2;
    public static final int DISPLAY_TYPE_WIFI = 3;
    public static final int DISPLAY_TYPE_OVERLAY = 4;
    public static final int DISPLAY_TYPE_VIRTUAL = 5;

    // 3 Persisted Glasses Display Modes
    public static final int DISPLAY_MODE_FULL_SBS_3840 = 0; // 3840x1080 Full-Width 3D SBS
    public static final int DISPLAY_MODE_HALF_SBS_1920 = 1; // 1920x1080 Half-Width 3D SBS
    public static final int DISPLAY_MODE_2D_SINGLE_1920 = 2; // 1920x1080 2D Spatial Single Screen

    private static final String PREFS_DISPLAY = "starhand_xr_display_prefs";
    private static final String KEY_GLASS_DISPLAY_MODE = "glass_display_mode";
    private static final String KEY_GLASS_DISPLAY_USER_SET = "glass_display_user_set";

    // Toggled to true by build_apk.ps1 when building the Dedicated Beam Pro Smooth Edition APK!
    public static final boolean IS_BEAM_PRO_SMOOTH_BUILD = false;

    private static volatile String sLastRoutingModeDesc = "初始化中";
    private static volatile boolean sX1RuntimeDetectedByLogcat = false;

    private XrDeviceCompat() {}

    /**
     * Returns true ONLY in the Dedicated Beam Pro Smooth Edition APK so the main Flagship APK
     * retains 100% full visual effects while the Beam Pro Edition runs locked 72fps ultra-smooth paths.
     */
    public static boolean shouldEnablePerfLiteMode(Context ctx) {
        return IS_BEAM_PRO_SMOOTH_BUILD;
    }

    public static void setLastRoutingModeDesc(String desc) {
        if (desc != null && !desc.isEmpty()) {
            sLastRoutingModeDesc = desc;
        }
    }

    public static String getLastRoutingModeDesc() {
        return sLastRoutingModeDesc;
    }

    public static void markX1DetectedByProperty37() {
        sX1RuntimeDetectedByLogcat = true;
    }

    public static boolean isX1DetectedByProperty37() {
        return sX1RuntimeDetectedByLogcat;
    }

    // =========================================================================
    // 1. Host Device Classification (Genuine Beam Pro vs Ported Nebula vs Direct DP)
    // =========================================================================

    public static boolean isGenuineBeamPro() {
        String brand = safeLower(Build.BRAND);
        String mfr = safeLower(Build.MANUFACTURER);
        String product = safeLower(Build.PRODUCT);
        String device = safeLower(Build.DEVICE);
        String model = safeLower(Build.MODEL);

        if (brand.contains("xreal") || brand.contains("nreal")
                || mfr.contains("xreal") || mfr.contains("nreal")) {
            return true;
        }
        if ("eva".equals(product) || "eva".equals(device)) {
            return true;
        }
        return model.contains("x4000") || model.contains("beam pro");
    }

    public static boolean hasPortedEvaNebulaInstalled(Context ctx) {
        if (ctx == null || isGenuineBeamPro()) return false;
        PackageManager pm = ctx.getPackageManager();
        if (pm != null) {
            String[] evaPkgs = {"com.xreal.evapro.nebula", "ai.nreal.evapro.nebula"};
            for (String pkg : evaPkgs) {
                try {
                    ApplicationInfo ai = pm.getApplicationInfo(pkg, 0);
                    if (ai != null) return true;
                } catch (Throwable ignored) {
                }
            }
        }
        String[] privApks = {
                "/system/priv-app/Nebula/Nebula.apk",
                "/product/priv-app/Nebula/Nebula.apk",
                "/system_ext/priv-app/Nebula/Nebula.apk",
                "/vendor/priv-app/Nebula/Nebula.apk"
        };
        for (String p : privApks) {
            try {
                if (new File(p).exists()) return true;
            } catch (Throwable ignored) {
            }
        }
        return false;
    }

    // =========================================================================
    // 2. Strict Virtual / Fake Display Filter & PnP ID ("MRG:" / "NRL:") Scorer
    // =========================================================================

    public static int getDisplayTypeCompat(Display d) {
        if (d == null) return DISPLAY_TYPE_UNKNOWN;
        try {
            Method m = Display.class.getMethod("getType");
            Object res = m.invoke(d);
            if (res instanceof Integer) {
                return (Integer) res;
            }
        } catch (Throwable ignored) {
        }
        return DISPLAY_TYPE_UNKNOWN;
    }

    public static String displayTypeToString(int type) {
        switch (type) {
            case DISPLAY_TYPE_INTERNAL: return "INTERNAL(1)";
            case DISPLAY_TYPE_EXTERNAL: return "EXTERNAL(2)";
            case DISPLAY_TYPE_WIFI:     return "WIFI(3)";
            case DISPLAY_TYPE_OVERLAY:  return "OVERLAY(4)";
            case DISPLAY_TYPE_VIRTUAL:  return "VIRTUAL(5)";
            default:                    return "UNKNOWN(" + type + ")";
        }
    }

    /**
     * Reflectively invokes Display.isRealDisplayConnected() on genuine Beam Pro (EvaDisplay).
     * Returns null if method is absent on standard Android ROMs.
     */
    public static Boolean invokeIsRealDisplayConnected(Display d) {
        if (d == null) return null;
        try {
            Method m;
            try {
                m = Display.class.getMethod("isRealDisplayConnected");
            } catch (NoSuchMethodException e) {
                m = Display.class.getDeclaredMethod("isRealDisplayConnected");
                m.setAccessible(true);
            }
            Object val = m.invoke(d);
            if (val instanceof Boolean) {
                return (Boolean) val;
            }
        } catch (Throwable ignored) {
        }
        return null;
    }

    /**
     * Extracts EDID Manufacturer PnP ID (e.g. "MRG" / "NRL" or "MRG:xxxx") via Display.getDeviceProductInfo()
     * or Display.toString() fallback.
     */
    public static String extractDisplayPnpTag(Display d) {
        if (d == null) return "";
        StringBuilder tag = new StringBuilder();
        if (Build.VERSION.SDK_INT >= 31) {
            try {
                DeviceProductInfo dpi = d.getDeviceProductInfo();
                if (dpi != null) {
                    String mfrPnp = dpi.getManufacturerPnpId();
                    String prodId = dpi.getProductId();
                    String pname = dpi.getName();
                    if (mfrPnp != null && !mfrPnp.isEmpty()) {
                        tag.append(mfrPnp.toUpperCase(Locale.US)).append(':');
                    }
                    if (prodId != null && !prodId.isEmpty()) {
                        tag.append(prodId);
                    }
                    if (pname != null && !pname.isEmpty()) {
                        if (tag.length() > 0) tag.append(" (").append(pname).append(')');
                        else tag.append(pname);
                    }
                }
            } catch (Throwable ignored) {
            }
        }
        if (tag.length() == 0) {
            try {
                String dump = d.toString();
                if (dump != null) {
                    String up = dump.toUpperCase(Locale.US);
                    int idxMrg = up.indexOf("MRG:");
                    if (idxMrg >= 0) {
                        int end = Math.min(dump.length(), idxMrg + 12);
                        return dump.substring(idxMrg, end);
                    }
                    int idxNrl = up.indexOf("NRL:");
                    if (idxNrl >= 0) {
                        int end = Math.min(dump.length(), idxNrl + 12);
                        return dump.substring(idxNrl, end);
                    }
                }
            } catch (Throwable ignored) {
            }
        }
        return tag.toString();
    }

    public static boolean hasXrealPnpId(Display d) {
        String pnp = extractDisplayPnpTag(d).toUpperCase(Locale.US);
        if (pnp.startsWith("MRG:") || pnp.startsWith("NRL:") || pnp.equals("MRG") || pnp.equals("NRL")) {
            return true;
        }
        try {
            String raw = String.valueOf(d).toUpperCase(Locale.US);
            return raw.contains("MRG:") || raw.contains("NRL:")
                    || raw.contains("PNP=MRG") || raw.contains("PNP=NRL")
                    || raw.contains("MANUFACTURERPNPID=MRG") || raw.contains("MANUFACTURERPNPID=NRL");
        } catch (Throwable ignored) {
            return false;
        }
    }

    public static int[] getMaxPhysicalDimensions(Display d) {
        int maxLong = 0;
        int maxShort = 0;
        if (d == null) return new int[]{0, 0};
        try {
            Display.Mode cur = d.getMode();
            if (cur != null) {
                maxLong = Math.max(cur.getPhysicalWidth(), cur.getPhysicalHeight());
                maxShort = Math.min(cur.getPhysicalWidth(), cur.getPhysicalHeight());
            }
            Display.Mode[] modes = d.getSupportedModes();
            if (modes != null) {
                for (Display.Mode m : modes) {
                    if (m == null) continue;
                    int lw = Math.max(m.getPhysicalWidth(), m.getPhysicalHeight());
                    int sw = Math.min(m.getPhysicalWidth(), m.getPhysicalHeight());
                    if (lw > maxLong || (lw == maxLong && sw > maxShort)) {
                        maxLong = lw;
                        maxShort = sw;
                    }
                }
            }
        } catch (Throwable ignored) {
        }
        return new int[]{maxLong, maxShort};
    }

    /**
     * Strictly filters fake/virtual/non-physical secondary displays:
     *  - Rejects DEFAULT_DISPLAY(0), TYPE_INTERNAL(1), TYPE_OVERLAY(4), TYPE_VIRTUAL(5), WIFI(3)
     *  - Rejects FLAG_PRIVATE
     *  - Rejects names containing "virtual", "imagereader", "screencast", "recording", "overlay", "miracast", "wfd"
     *  - Rejects max physical resolution < 1280x720 (blocks 500x500 "XREAL Virtual Display")
     *  - On Genuine Beam Pro, verifies Display.isRealDisplayConnected() != false
     */
    public static String explainVirtualOrNonPhysicalRejection(Display d) {
        if (d == null) return "null";
        if (!d.isValid()) return "invalid";
        int id = d.getDisplayId();
        if (id == Display.DEFAULT_DISPLAY) return "DEFAULT_DISPLAY(0)";

        int type = getDisplayTypeCompat(d);
        if (type == DISPLAY_TYPE_INTERNAL) return "TYPE_INTERNAL(1)";
        if (type == DISPLAY_TYPE_WIFI)     return "TYPE_WIFI(3)";
        if (type == DISPLAY_TYPE_OVERLAY)  return "TYPE_OVERLAY(4)";
        if (type == DISPLAY_TYPE_VIRTUAL)  return "TYPE_VIRTUAL(5)";

        int flags = d.getFlags();
        if ((flags & Display.FLAG_PRIVATE) != 0) return "FLAG_PRIVATE";

        String name = safeLower(d.getName());
        String[] badTokens = {
                "virtual", "imagereader", "screencast", "recording",
                "overlay", "miracast", "wfd", "xrbase", "内置屏幕", "built-in"
        };
        for (String tok : badTokens) {
            if (name.contains(tok)) {
                return "name_filtered(" + tok + ")";
            }
        }

        int[] maxDim = getMaxPhysicalDimensions(d);
        if (maxDim[0] < 1280 || maxDim[1] < 720) {
            return "res_too_small(" + maxDim[0] + "x" + maxDim[1] + "<1280x720)";
        }

        if (isGenuineBeamPro()) {
            Boolean realConn = invokeIsRealDisplayConnected(d);
            if (realConn != null && !realConn) {
                return "BeamPro_isRealDisplayConnected==false";
            }
        }
        return null; // Physical external display accepted!
    }

    public static boolean isVirtualOrNonPhysicalDisplay(Display d) {
        return explainVirtualOrNonPhysicalRejection(d) != null;
    }

    public static int scorePhysicalExternalDisplay(Display d) {
        if (isVirtualOrNonPhysicalDisplay(d)) return -1;
        int score = 100;
        if (hasXrealPnpId(d)) {
            score += 10000; // Highest hardware EDID PnP priority ("MRG:" / "NRL:")
        }
        int type = getDisplayTypeCompat(d);
        if (type == DISPLAY_TYPE_EXTERNAL) {
            score += 500;
        }
        String name = safeLower(d.getName());
        if (name.contains("xreal") || name.contains("nreal")) {
            score += 2500;
        } else if (name.contains("air") || name.contains("one") || name.contains("ultra")) {
            score += 800;
        }
        int[] maxDim = getMaxPhysicalDimensions(d);
        if (maxDim[0] >= 3840 && maxDim[1] >= 1080) {
            score += 1200;
        } else if (maxDim[0] >= 1920 && maxDim[1] >= 1080) {
            score += 600;
        }
        if (isGenuineBeamPro()) {
            Boolean realConn = invokeIsRealDisplayConnected(d);
            if (Boolean.TRUE.equals(realConn)) {
                score += 1500;
            }
        }
        return score;
    }

    public static Display findBestExternalXrealDisplay(Context ctx) {
        if (ctx == null) return null;
        try {
            DisplayManager dm = (DisplayManager) ctx.getSystemService(Context.DISPLAY_SERVICE);
            if (dm == null) return null;
            Display best = null;
            int bestScore = -1;

            Display[] all = dm.getDisplays();
            if (all != null) {
                for (Display d : all) {
                    int sc = scorePhysicalExternalDisplay(d);
                    if (sc > bestScore) {
                        bestScore = sc;
                        best = d;
                    }
                }
            }
            Display[] pres = dm.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION);
            if (pres != null) {
                for (Display d : pres) {
                    int sc = scorePhysicalExternalDisplay(d);
                    if (sc > bestScore) {
                        bestScore = sc;
                        best = d;
                    }
                }
            }
            return best;
        } catch (Throwable t) {
            Log.w(TAG, "findBestExternalXrealDisplay error: " + t.getMessage());
            return null;
        }
    }

    // =========================================================================
    // 3. XREAL USB & XREAL One / One Pro / 1S (Built-in X1 Chip) Detection
    // =========================================================================

    public static final class UsbXrealInfo {
        public boolean hasAnyXrealUsb = false;
        public boolean hasXrealOneX1Chip = false;
        public boolean allPermissionsGranted = true;
        public String summaryText = "none";
        public final List<String> deviceLines = new ArrayList<>();
    }

    public static boolean isXrealOneSeriesDevice(int vid, int pid, String productName) {
        if (vid != XREAL_USB_VID) return false;
        if (pid >= 0x0435 && pid <= 0x043F) {
            return true;
        }
        String p = safeLower(productName);
        return p.contains("xreal one") || p.contains("one pro") || p.contains("xreal 1s");
    }

    public static UsbXrealInfo inspectUsbDevices(Context ctx) {
        UsbXrealInfo out = new UsbXrealInfo();
        if (ctx == null) return out;
        try {
            UsbManager um = (UsbManager) ctx.getSystemService(Context.USB_SERVICE);
            if (um == null) return out;
            Map<String, UsbDevice> map = um.getDeviceList();
            if (map == null || map.isEmpty()) return out;

            StringBuilder sb = new StringBuilder();
            for (UsbDevice dev : map.values()) {
                if (dev == null) continue;
                int vid = dev.getVendorId();
                int pid = dev.getProductId();
                String pname = "";
                String mname = "";
                try { pname = dev.getProductName() != null ? dev.getProductName() : ""; } catch (Throwable ignored) {}
                try { mname = dev.getManufacturerName() != null ? dev.getManufacturerName() : ""; } catch (Throwable ignored) {}
                boolean perm = false;
                try { perm = um.hasPermission(dev); } catch (Throwable ignored) {}

                String line = String.format(Locale.US,
                        "VID=0x%04X PID=0x%04X perm=%s name=\"%s\" mfr=\"%s\" ifaces=%d",
                        vid, pid, perm ? "YES" : "NO", pname, mname, dev.getInterfaceCount());
                out.deviceLines.add(line);

                if (vid == XREAL_USB_VID || vid == NREAL_LEGACY_VID) {
                    out.hasAnyXrealUsb = true;
                    if (!perm) out.allPermissionsGranted = false;
                    boolean isX1 = isXrealOneSeriesDevice(vid, pid, pname);
                    if (isX1) {
                        out.hasXrealOneX1Chip = true;
                    }
                    if (sb.length() > 0) sb.append(", ");
                    sb.append(String.format(Locale.US, "0x%04X:0x%04X(%s%s)",
                            vid, pid, pname.isEmpty() ? "XREAL" : pname, isX1 ? ",X1" : ""));
                }
            }
            if (sb.length() > 0) {
                out.summaryText = sb.toString();
            }
        } catch (Throwable t) {
            Log.w(TAG, "inspectUsbDevices notice: " + t.getMessage());
        }
        return out;
    }

    public static boolean hasXrealUsbConnected(Context ctx) {
        return inspectUsbDevices(ctx).hasAnyXrealUsb;
    }

    /**
     * On non-Beam Pro hosts, checks whether connected glasses have XREAL X1 chip (One / One Pro / 1S)
     * either via USB VID/PID/ProductName OR via runtime "Set Property 37 error" detection.
     */
    public static boolean shouldBypassLegacyNrsdkForX1Chip(Context ctx) {
        if (isGenuineBeamPro()) {
            return false; // Beam Pro NebulaOS 2.0 natively supports XREAL One via system service
        }
        if (sX1RuntimeDetectedByLogcat) {
            return true;
        }
        return inspectUsbDevices(ctx).hasXrealOneX1Chip;
    }

    /**
     * Checks whether phone is in Same-Screen Mirroring Fallback scenario (e.g. Galaxy Z Flip6):
     * USB has XREAL glasses (VID=0x3318) attached, but DisplayManager has NO independent external physical display.
     */
    public static boolean shouldUseMirroringDirectRenderFallback(Context ctx) {
        if (ctx == null || isGenuineBeamPro()) return false;
        Display ext = findBestExternalXrealDisplay(ctx);
        if (ext != null) return false;
        return hasXrealUsbConnected(ctx);
    }

    /**
     * Self-checks current process logcat tail for "Set Property 37 error" (used at +1.7s / +3.8s after NRSDK start).
     */
    public static boolean checkCurrentPidLogcatForProperty37Error() {
        int myPid = Process.myPid();
        java.lang.Process proc = null;
        try {
            proc = new ProcessBuilder("logcat", "-d", "-t", "260", "--pid=" + myPid)
                    .redirectErrorStream(true)
                    .start();
            try (BufferedReader br = new BufferedReader(new InputStreamReader(proc.getInputStream()))) {
                String line;
                while ((line = br.readLine()) != null) {
                    if (line.contains("Set Property 37 error") || line.contains("Set Property 37")) {
                        sX1RuntimeDetectedByLogcat = true;
                        return true;
                    }
                }
            }
        } catch (Throwable ignored) {
        } finally {
            if (proc != null) {
                try { proc.destroy(); } catch (Throwable ignored) {}
            }
        }
        return false;
    }

    // =========================================================================
    // 4. Three-Tier Persisted Glasses Display Mode + Safe Non-72Hz-Locked Setup
    // =========================================================================

    public static int getEffectiveGlassesDisplayMode(Context ctx, Display extDisplay) {
        if (ctx != null) {
            SharedPreferences sp = ctx.getSharedPreferences(PREFS_DISPLAY, Context.MODE_PRIVATE);
            if (sp.getBoolean(KEY_GLASS_DISPLAY_USER_SET, false)) {
                int saved = sp.getInt(KEY_GLASS_DISPLAY_MODE, DISPLAY_MODE_FULL_SBS_3840);
                if (saved >= 0 && saved <= 2) return saved;
            }
        }
        // Smart hardware-aware initial default before user manually toggles:
        if (extDisplay != null) {
            Display.Mode cur = extDisplay.getMode();
            int curW = (cur != null) ? Math.max(cur.getPhysicalWidth(), cur.getPhysicalHeight()) : 0;
            if (curW >= 3840) {
                return DISPLAY_MODE_FULL_SBS_3840;
            }
            // On XREAL One / One Pro / 1S plugged in default 1920x1080 anchor mode, default to 2D Single-Screen
            // so plug-and-play looks immediately crisp without split double-image!
            if (shouldBypassLegacyNrsdkForX1Chip(ctx)) {
                return DISPLAY_MODE_2D_SINGLE_1920;
            }
            // Check if display supports 3840x1080 mode natively
            int[] maxDim = getMaxPhysicalDimensions(extDisplay);
            if (maxDim[0] >= 3840) {
                return DISPLAY_MODE_FULL_SBS_3840;
            }
            return DISPLAY_MODE_2D_SINGLE_1920;
        }
        if (shouldUseMirroringDirectRenderFallback(ctx)) {
            return DISPLAY_MODE_2D_SINGLE_1920;
        }
        return DISPLAY_MODE_FULL_SBS_3840;
    }

    public static int cycleGlassesDisplayMode(Context ctx, Display extDisplay) {
        int cur = getEffectiveGlassesDisplayMode(ctx, extDisplay);
        int next = (cur + 1) % 3;
        setGlassesDisplayModePersisted(ctx, next);
        return next;
    }

    public static void setGlassesDisplayModePersisted(Context ctx, int mode) {
        int clean = (mode >= 0 && mode <= 2) ? mode : DISPLAY_MODE_FULL_SBS_3840;
        if (ctx != null) {
            SharedPreferences sp = ctx.getSharedPreferences(PREFS_DISPLAY, Context.MODE_PRIVATE);
            sp.edit()
                    .putInt(KEY_GLASS_DISPLAY_MODE, clean)
                    .putBoolean(KEY_GLASS_DISPLAY_USER_SET, true)
                    .apply();
        }
        if (StarHandNative.isLoaded()) {
            StarHandNative.nativeSetStereoDisplayMode(clean);
        }
    }

    public static String getGlassesDisplayModeShortLabel(int mode) {
        switch (mode) {
            case DISPLAY_MODE_HALF_SBS_1920:  return "👓 半宽3D(1080p)";
            case DISPLAY_MODE_2D_SINGLE_1920: return "👓 2D单屏(1080p)";
            case DISPLAY_MODE_FULL_SBS_3840:
            default:                          return "👓 全宽3D(3840)";
        }
    }

    public static String getGlassesDisplayModeDetailLabel(int mode) {
        switch (mode) {
            case DISPLAY_MODE_HALF_SBS_1920:  return "1920x1080 半宽3D SBS";
            case DISPLAY_MODE_2D_SINGLE_1920: return "1920x1080 2D空间单屏";
            case DISPLAY_MODE_FULL_SBS_3840:
            default:                          return "3840x1080 全宽3D SBS";
        }
    }

    /**
     * Safely configures Window preferredDisplayModeId & SurfaceHolder fixed backbuffer size
     * WITHOUT ever blindly forcing 72Hz on XREAL One / One Pro (60/90/120Hz) or switching to
     * unsupported Display.Modes (prevents Android 15/16 DP handshake timeout black screens!).
     *
     * @return int[2] {targetSurfaceWidth, targetSurfaceHeight}
     */
    public static int[] applySafeGlassesWindowAndSurfaceMode(
            Context ctx, Window w, SurfaceHolder holder, Display d, int displayModePref) {
        int wantW = (displayModePref == DISPLAY_MODE_FULL_SBS_3840) ? 3840 : 1920;
        int wantH = 1080;

        Display.Mode chosenMode = null;
        boolean supports72Hz = false;

        if (d != null) {
            try {
                Display.Mode cur = d.getMode();
                Display.Mode[] modes = d.getSupportedModes();
                if (modes != null) {
                    for (Display.Mode m : modes) {
                        if (m == null) continue;
                        if (Math.abs(m.getRefreshRate() - 72.0f) < 1.5f) {
                            supports72Hz = true;
                        }
                    }

                    // 1) Find modes matching desired physical resolution (3840x1080 vs 1920x1080)
                    for (Display.Mode m : modes) {
                        if (m == null) continue;
                        int mw = Math.max(m.getPhysicalWidth(), m.getPhysicalHeight());
                        int mh = Math.min(m.getPhysicalWidth(), m.getPhysicalHeight());
                        boolean resMatch = (wantW >= 3840)
                                ? (mw >= 3840 && mh >= 1080)
                                : (mw == 1920 && mh == 1080);
                        if (!resMatch) continue;

                        if (chosenMode == null) {
                            chosenMode = m;
                        } else {
                            // If current active mode already matches desired resolution, prefer keeping
                            // current refresh rate on XREAL One (60/90/120Hz) to avoid unnecessary DP re-train!
                            if (cur != null && m.getModeId() == cur.getModeId() && !supports72Hz) {
                                chosenMode = m;
                                break;
                            }
                            // If hardware genuinely supports 72Hz at 3840x1080 (Air / Air 2 / Ultra), prefer 72Hz+;
                            // otherwise pick highest native refresh rate (60/90/120Hz).
                            if (supports72Hz && Math.abs(m.getRefreshRate() - 72.0f) < 1.5f) {
                                chosenMode = m;
                            } else if (!supports72Hz && m.getRefreshRate() > chosenMode.getRefreshRate()) {
                                chosenMode = m;
                            }
                        }
                    }
                }

                // Fallback: keep current hardware mode if target resolution doesn't exist in EDID
                // (e.g. XREAL One in 1080p EDID mode -> never force non-existent 3840 mode!)
                if (chosenMode == null && cur != null) {
                    chosenMode = cur;
                }

                if (w != null && chosenMode != null) {
                    WindowManager.LayoutParams lp = w.getAttributes();
                    // Only switch preferredDisplayModeId if chosenMode is genuinely in getSupportedModes()
                    lp.preferredDisplayModeId = chosenMode.getModeId();
                    lp.preferredRefreshRate = chosenMode.getRefreshRate();
                    if (Build.VERSION.SDK_INT >= 28) {
                        lp.layoutInDisplayCutoutMode =
                                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
                    }
                    w.setAttributes(lp);
                }
            } catch (Throwable t) {
                Log.w(TAG, "applySafeGlassesWindowAndSurfaceMode window notice: " + t.getMessage());
            }
        }

        if (holder != null) {
            try {
                holder.setFixedSize(wantW, wantH);
                // Strictly guard Surface.setFrameRate: NEVER pass FIXED_SOURCE 72Hz when 72Hz is unsupported!
                if (Build.VERSION.SDK_INT >= 30 && chosenMode != null) {
                    Surface surf = holder.getSurface();
                    if (surf != null && surf.isValid()) {
                        float safeHz = supports72Hz ? 72.0f : chosenMode.getRefreshRate();
                        if (safeHz >= 50.0f) {
                            surf.setFrameRate(safeHz, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
                        }
                    }
                }
            } catch (Throwable t) {
                Log.w(TAG, "applySafeGlassesWindowAndSurfaceMode holder notice: " + t.getMessage());
            }
        }

        if (StarHandNative.isLoaded()) {
            StarHandNative.nativeSetStereoDisplayMode(displayModePref);
        }

        Log.i(TAG, String.format(Locale.US,
                "[DisplayCompat] Mode=%s | surface=%dx%d | chosenDispMode=%s | supports72Hz=%s",
                getGlassesDisplayModeDetailLabel(displayModePref), wantW, wantH,
                chosenMode != null ? (chosenMode.getPhysicalWidth() + "x" + chosenMode.getPhysicalHeight()
                        + "@" + chosenMode.getRefreshRate() + "Hz(id=" + chosenMode.getModeId() + ")") : "none",
                supports72Hz));
        return new int[]{wantW, wantH};
    }

    // =========================================================================
    // 5. Gamepad IMU Filter for SensorManager
    // =========================================================================

    public static boolean isControllerOrGamepadSensor(Sensor s) {
        if (s == null) return true;
        if (Build.VERSION.SDK_INT >= 24) {
            try {
                if (s.isDynamicSensor()) return true;
            } catch (Throwable ignored) {}
        }
        String nm = safeLower(s.getName());
        String vd = safeLower(s.getVendor());
        String combined = nm + " " + vd;
        String[] bad = {
                "controller", "motion", "gamepad", "joystick",
                "dualshock", "dualsense", "xbox", "joy-con", "pro controller", "wireless"
        };
        for (String b : bad) {
            if (combined.contains(b)) return true;
        }
        return false;
    }

    public static Sensor findPhoneBuiltInRotationSensor(SensorManager sm) {
        if (sm == null) return null;
        int[] types = {Sensor.TYPE_GAME_ROTATION_VECTOR, Sensor.TYPE_ROTATION_VECTOR};
        for (int t : types) {
            try {
                List<Sensor> list = sm.getSensorList(t);
                if (list != null) {
                    for (Sensor s : list) {
                        if (!isControllerOrGamepadSensor(s)) {
                            return s;
                        }
                    }
                }
            } catch (Throwable ignored) {}
        }
        return null;
    }

    private static String safeLower(String s) {
        return (s != null) ? s.toLowerCase(Locale.US) : "";
    }
}
