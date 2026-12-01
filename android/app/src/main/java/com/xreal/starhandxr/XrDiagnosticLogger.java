package com.xreal.starhandxr;

import android.Manifest;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.hardware.Sensor;
import android.hardware.SensorManager;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Debug;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.system.Os;
import android.system.OsConstants;
import android.util.Log;
import android.view.Display;
import android.widget.Toast;

import com.xreal.sparrow.util.ServerNameHelper;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/**
 * Zero-ADB Real-Device One-Click Diagnostic Logger:
 *  - Collects Host Model / SoC / PageSize / RAM, all Displays (resolutions, refresh rates, PnP ID, virtual filter),
 *    USB VID/PID & permissions, installed Nebula versions, Native 6DoF/Hand/Render status,
 *    ApplicationExitInfo historical crash/exit reasons, and current PID logcat tail.
 *  - Automatically copies to system Clipboard AND writes to external private txt file!
 */
public final class XrDiagnosticLogger {
    private static final String TAG = "StarHandXR";
    private static volatile boolean sCrashHookInstalled = false;

    private XrDiagnosticLogger() {}

    public static synchronized void installCrashRecorderOnce(final Context ctx) {
        if (sCrashHookInstalled || ctx == null) return;
        sCrashHookInstalled = true;
        final Context appCtx = ctx.getApplicationContext() != null ? ctx.getApplicationContext() : ctx;
        final Thread.UncaughtExceptionHandler prev = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, throwable) -> {
            try {
                File dir = resolveLogsDir(appCtx);
                File crashFile = new File(dir, "last_java_crash.txt");
                StringWriter sw = new StringWriter();
                sw.write("Time: " + new SimpleDateFormat("yyyy-MM-dd HH:mm:ss.SSS", Locale.US).format(new Date()) + "\n");
                sw.write("Thread: " + (thread != null ? thread.getName() : "unknown") + "\n");
                throwable.printStackTrace(new PrintWriter(sw));
                try (FileOutputStream fos = new FileOutputStream(crashFile)) {
                    fos.write(sw.toString().getBytes(StandardCharsets.UTF_8));
                    fos.flush();
                }
            } catch (Throwable ignored) {
            }
            if (prev != null) {
                prev.uncaughtException(thread, throwable);
            }
        });
    }

    public static void collectAndExportAsync(final Context ctx) {
        if (ctx == null) return;
        final Context appCtx = ctx.getApplicationContext() != null ? ctx.getApplicationContext() : ctx;
        final int lang = XrI18n.getLang(appCtx);
        Toast.makeText(appCtx, XrI18n.getDiagCollectingToast(lang), Toast.LENGTH_SHORT).show();

        new Thread(() -> {
            final String report = buildFullDiagnosticReport(appCtx);
            String savedPath = "";
            try {
                File dir = resolveLogsDir(appCtx);
                String ts = new SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(new Date());
                File tsFile = new File(dir, "xr_diag_" + ts + ".txt");
                File latestFile = new File(dir, "xr_diag_latest.txt");
                byte[] bytes = report.getBytes(StandardCharsets.UTF_8);
                try (FileOutputStream fos = new FileOutputStream(tsFile)) {
                    fos.write(bytes);
                    fos.flush();
                }
                try (FileOutputStream fos2 = new FileOutputStream(latestFile)) {
                    fos2.write(bytes);
                    fos2.flush();
                }
                savedPath = tsFile.getAbsolutePath();
                Log.i(TAG, "[XrDiag] Exported diagnostic log to: " + savedPath + " (" + bytes.length + " bytes)");
            } catch (Throwable t) {
                Log.w(TAG, "[XrDiag] File save warning: " + t.getMessage());
            }

            final String finalSavedPath = savedPath;
            new Handler(Looper.getMainLooper()).post(() -> {
                boolean copied = false;
                try {
                    ClipboardManager cm = (ClipboardManager) appCtx.getSystemService(Context.CLIPBOARD_SERVICE);
                    if (cm != null) {
                        cm.setPrimaryClip(ClipData.newPlainText("StarHandXR_Diagnostic_Log", report));
                        copied = true;
                    }
                } catch (Throwable t) {
                    Log.w(TAG, "[XrDiag] Clipboard copy notice: " + t.getMessage());
                }
                String msg = XrI18n.getDiagCopiedToast(XrI18n.getLang(appCtx), copied, finalSavedPath);
                Toast.makeText(appCtx, msg, Toast.LENGTH_LONG).show();
            });
        }, "StarHand-DiagExport").start();
    }

    private static File resolveLogsDir(Context appCtx) {
        File dir = appCtx.getExternalFilesDir("logs");
        if (dir == null) {
            dir = new File(appCtx.getFilesDir(), "logs");
        }
        if (!dir.exists()) {
            //noinspection ResultOfMethodCallIgnored
            dir.mkdirs();
        }
        return dir;
    }

    public static String buildFullDiagnosticReport(Context ctx) {
        StringBuilder sb = new StringBuilder(16384);
        String nowStr = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss.SSS Z", Locale.US).format(new Date());

        sb.append("====================================================================\n");
        sb.append(" 星际手控宇宙 XR (StarHandXR) · 零 ADB 真机全量兼容性诊断报告\n");
        sb.append("====================================================================\n");
        sb.append("Timestamp      : ").append(nowStr).append('\n');
        sb.append("Package        : ").append(ctx.getPackageName()).append(" (PID=").append(Process.myPid()).append(")\n");
        appendAppVersion(ctx, sb);

        // 1. Device / SoC / PageSize / Memory
        sb.append("\n[1] 机型 / SoC / 内存页 / RAM\n");
        sb.append("  Brand/Mfr    : ").append(Build.BRAND).append(" / ").append(Build.MANUFACTURER).append('\n');
        sb.append("  Model/Device : ").append(Build.MODEL).append(" (device=").append(Build.DEVICE)
          .append(", product=").append(Build.PRODUCT).append(", board=").append(Build.BOARD).append(")\n");
        sb.append("  Hardware     : ").append(Build.HARDWARE).append('\n');
        if (Build.VERSION.SDK_INT >= 31) {
            sb.append("  SoC          : ").append(Build.SOC_MANUFACTURER).append(' ').append(Build.SOC_MODEL).append('\n');
        }
        sb.append("  Android OS   : Android ").append(Build.VERSION.RELEASE)
          .append(" (SDK ").append(Build.VERSION.SDK_INT).append(", ").append(Build.DISPLAY).append(")\n");
        long pageSize = 4096L;
        try {
            pageSize = Os.sysconf(OsConstants._SC_PAGESIZE);
        } catch (Throwable ignored) {}
        sb.append("  Kernel Page  : ").append(pageSize).append(" bytes (")
          .append(pageSize / 1024L).append(" KB)\n");
        sb.append("  Host Class   : genuineBeamPro=").append(XrDeviceCompat.isGenuineBeamPro())
          .append(", perfLite=").append(XrDeviceCompat.shouldEnablePerfLiteMode(ctx))
          .append(", portedEvaNebula=").append(XrDeviceCompat.hasPortedEvaNebulaInstalled(ctx))
          .append(", mirrorFallback=").append(XrDeviceCompat.shouldUseMirroringDirectRenderFallback(ctx)).append('\n');
        sb.append("  Routing Mode : ").append(XrDeviceCompat.getLastRoutingModeDesc()).append('\n');

        Display bestExt = XrDeviceCompat.findBestExternalXrealDisplay(ctx);
        int dispMode = XrDeviceCompat.getEffectiveGlassesDisplayMode(ctx, bestExt);
        sb.append("  Glasses Mode : ").append(dispMode).append(" -> ")
          .append(XrDeviceCompat.getGlassesDisplayModeDetailLabel(dispMode)).append('\n');

        try {
            ActivityManager am = (ActivityManager) ctx.getSystemService(Context.ACTIVITY_SERVICE);
            if (am != null) {
                ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
                am.getMemoryInfo(mi);
                sb.append(String.format(Locale.US,
                        "  System RAM   : avail=%d MB / total=%d MB (lowMemory=%s)\n",
                        mi.availMem / (1024 * 1024), mi.totalMem / (1024 * 1024), mi.lowMemory));
            }
            sb.append(String.format(Locale.US,
                    "  Process Heap : nativeAlloc=%d MB, javaUsed=%d MB / max=%d MB\n",
                    Debug.getNativeHeapAllocatedSize() / (1024 * 1024),
                    (Runtime.getRuntime().totalMemory() - Runtime.getRuntime().freeMemory()) / (1024 * 1024),
                    Runtime.getRuntime().maxMemory() / (1024 * 1024)));
        } catch (Throwable ignored) {}

        // 2. All Displays & Virtual Filter / PnP ID Audit
        sb.append("\n[2] DisplayManager 全屏幕列表与虚拟屏过滤诊断\n");
        try {
            DisplayManager dm = (DisplayManager) ctx.getSystemService(Context.DISPLAY_SERVICE);
            Display[] displays = (dm != null) ? dm.getDisplays() : null;
            if (displays == null || displays.length == 0) {
                sb.append("  (无可用 Display)\n");
            } else {
                sb.append("  Total Display Count = ").append(displays.length)
                  .append(" | Selected Ext DisplayId = ").append(bestExt != null ? bestExt.getDisplayId() : -1).append('\n');
                for (Display d : displays) {
                    if (d == null) continue;
                    int id = d.getDisplayId();
                    int type = XrDeviceCompat.getDisplayTypeCompat(d);
                    Display.Mode cur = d.getMode();
                    String curStr = (cur != null)
                            ? String.format(Locale.US, "%dx%d@%.1fHz(id=%d)",
                                    cur.getPhysicalWidth(), cur.getPhysicalHeight(), cur.getRefreshRate(), cur.getModeId())
                            : "null";
                    String pnp = XrDeviceCompat.extractDisplayPnpTag(d);
                    Boolean realConn = XrDeviceCompat.invokeIsRealDisplayConnected(d);
                    String reject = XrDeviceCompat.explainVirtualOrNonPhysicalRejection(d);
                    int score = XrDeviceCompat.scorePhysicalExternalDisplay(d);

                    sb.append(String.format(Locale.US,
                            "  - Display[%d] name=\"%s\" type=%s flags=0x%X cur=%s pnp=\"%s\" realConn=%s -> %s\n",
                            id, d.getName(), XrDeviceCompat.displayTypeToString(type), d.getFlags(),
                            curStr, pnp, String.valueOf(realConn),
                            reject == null ? ("ACCEPTED(score=" + score + ")") : ("REJECTED:" + reject)));

                    Display.Mode[] modes = d.getSupportedModes();
                    if (modes != null && modes.length > 0) {
                        sb.append("      supportedModes: ");
                        for (int i = 0; i < modes.length; i++) {
                            Display.Mode m = modes[i];
                            if (i > 0) sb.append(", ");
                            sb.append(m.getPhysicalWidth()).append('x').append(m.getPhysicalHeight())
                              .append('@').append(Math.round(m.getRefreshRate() * 10f) / 10f).append("Hz");
                        }
                        sb.append('\n');
                    }
                }
            }
        } catch (Throwable t) {
            sb.append("  Display query error: ").append(t.getMessage()).append('\n');
        }

        // 3. USB VID/PID, X1 Chip & Permissions
        sb.append("\n[3] USB 设备列表 (VID/PID / 权限 / X1 芯片识别)\n");
        XrDeviceCompat.UsbXrealInfo usb = XrDeviceCompat.inspectUsbDevices(ctx);
        sb.append("  hasAnyXrealUsb=").append(usb.hasAnyXrealUsb)
          .append(" | hasXrealOneX1Chip=").append(usb.hasXrealOneX1Chip)
          .append(" | prop37Detected=").append(XrDeviceCompat.isX1DetectedByProperty37())
          .append(" | bypassLegacyNrsdk=").append(XrDeviceCompat.shouldBypassLegacyNrsdkForX1Chip(ctx)).append('\n');
        if (usb.deviceLines.isEmpty()) {
            sb.append("  (当前未枚举到 USB Host 设备)\n");
        } else {
            for (String ul : usb.deviceLines) {
                sb.append("  - ").append(ul).append('\n');
            }
        }

        // 4. Installed Nebula Packages, Permissions & DSP Paths
        sb.append("\n[4] 已装 Nebula 版本 / 权限 / Hexagon DSP 环境\n");
        boolean camGranted = (Build.VERSION.SDK_INT < 23)
                || (ctx.checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED);
        sb.append("  CAMERA Permission : ").append(camGranted ? "GRANTED" : "NOT_GRANTED")
          .append(" (promptInFlight=").append(StarHandNative.isCameraPermissionPromptInFlight()).append(")\n");
        sb.append("  Resolved NrServer : ").append(ServerNameHelper.resolveInstalledNrServerPackage(ctx)).append('\n');
        sb.append("  ADSP_LIBRARY_PATH : ").append(Os.getenv("ADSP_LIBRARY_PATH")).append('\n');
        sb.append("  CDSP_LIBRARY_PATH : ").append(Os.getenv("CDSP_LIBRARY_PATH")).append('\n');

        String[] checkPkgs = {
                "com.xreal.evapro.nebula",
                "ai.nreal.evapro.nebula",
                "ai.nreal.nebula.mainland",
                "ai.nreal.nebula.universal",
                "ai.nreal.nebula",
                "com.xreal.nebula",
                "com.universal.xrbase",
                "com.xreal.companion"
        };
        PackageManager pm = ctx.getPackageManager();
        for (String pkg : checkPkgs) {
            try {
                PackageInfo pi = pm.getPackageInfo(pkg, 0);
                long vcode = (Build.VERSION.SDK_INT >= 28) ? pi.getLongVersionCode() : pi.versionCode;
                String libDir = (pi.applicationInfo != null) ? pi.applicationInfo.nativeLibraryDir : "";
                sb.append(String.format(Locale.US, "  + Installed %-28s : v%s (code=%d) lib=%s\n",
                        pkg, pi.versionName, vcode, libDir));
            } catch (Throwable ignored) {
            }
        }

        // 5. Input Controllers & Sensor Filtering
        sb.append("\n[5] 手柄与传感器隔离状态\n");
        try {
            SensorManager sm = (SensorManager) ctx.getSystemService(Context.SENSOR_SERVICE);
            Sensor safeRot = XrDeviceCompat.findPhoneBuiltInRotationSensor(sm);
            sb.append("  Phone Rot Sensor  : ")
              .append(safeRot != null ? (safeRot.getName() + " (" + safeRot.getVendor() + ")") : "none").append('\n');
        } catch (Throwable ignored) {}
        List<String> pads = XrGamepadController.listConnectedGamepads();
        if (pads.isEmpty()) {
            sb.append("  Connected Gamepad : none\n");
        } else {
            for (String p : pads) {
                sb.append("  Connected Gamepad : ").append(p).append('\n');
            }
        }

        // 6. Native 6DoF / Hand / Render Engine Status
        sb.append("\n[6] Native C++ 6DoF / 裸手追踪 / 立体渲染引擎状态\n");
        sb.append("  GlassActivityShowing=").append(StarHandGlassActivity.isShowingOnGlasses())
          .append(" | PresentationShowing=").append(StarHandMrControlActivity.isPresentationShowingOnGlasses())
          .append(" | ServiceParamsLen=").append(StarHandNative.getServiceParamsCached().length()).append('\n');
        if (StarHandNative.isLoaded()) {
            try {
                sb.append(StarHandNative.nativeGetDiagnosticSummary()).append('\n');
            } catch (Throwable t) {
                sb.append("  nativeGetDiagnosticSummary error: ").append(t.getMessage()).append('\n');
            }
        } else {
            sb.append("  libstarhand_mr.so NOT loaded!\n");
        }

        // 7. Historical Exit / Crash Info (ApplicationExitInfo API 30+ & last_java_crash.txt)
        sb.append("\n[7] ApplicationExitInfo 历史退出 / 崩溃原因\n");
        if (Build.VERSION.SDK_INT >= 30) {
            try {
                ActivityManager am = (ActivityManager) ctx.getSystemService(Context.ACTIVITY_SERVICE);
                if (am != null) {
                    List<ApplicationExitInfo> exits = am.getHistoricalProcessExitReasons(ctx.getPackageName(), 0, 6);
                    if (exits == null || exits.isEmpty()) {
                        sb.append("  (无历史退出记录)\n");
                    } else {
                        SimpleDateFormat df = new SimpleDateFormat("MM-dd HH:mm:ss", Locale.US);
                        for (ApplicationExitInfo e : exits) {
                            sb.append(String.format(Locale.US,
                                    "  - [%s] pid=%d reason=%s(%d) status=%d pss=%dMB rss=%dMB desc=\"%s\"\n",
                                    df.format(new Date(e.getTimestamp())), e.getPid(),
                                    exitReasonToString(e.getReason()), e.getReason(), e.getStatus(),
                                    e.getPss() / 1024, e.getRss() / 1024, e.getDescription()));
                            if (e.getReason() == ApplicationExitInfo.REASON_CRASH_NATIVE
                                    || e.getReason() == ApplicationExitInfo.REASON_CRASH
                                    || e.getReason() == ApplicationExitInfo.REASON_ANR) {
                                try (InputStream tis = e.getTraceInputStream()) {
                                    if (tis != null) {
                                        BufferedReader br = new BufferedReader(new InputStreamReader(tis));
                                        int lines = 0;
                                        String tl;
                                        while ((tl = br.readLine()) != null && lines < 18) {
                                            sb.append("      ").append(tl).append('\n');
                                            lines++;
                                        }
                                    }
                                } catch (Throwable ignored) {}
                            }
                        }
                    }
                }
            } catch (Throwable t) {
                sb.append("  ApplicationExitInfo error: ").append(t.getMessage()).append('\n');
            }
        } else {
            sb.append("  (SDK < 30, ApplicationExitInfo 不可用)\n");
        }

        try {
            File crashFile = new File(resolveLogsDir(ctx), "last_java_crash.txt");
            if (crashFile.isFile() && crashFile.length() > 0) {
                sb.append("  [Saved Java Crash Trace]:\n");
                try (BufferedReader br = new BufferedReader(
                        new InputStreamReader(new FileInputStream(crashFile), StandardCharsets.UTF_8))) {
                    String cl;
                    int n = 0;
                    while ((cl = br.readLine()) != null && n < 25) {
                        sb.append("    ").append(cl).append('\n');
                        n++;
                    }
                }
            }
        } catch (Throwable ignored) {}

        // 8. Current PID Logcat Tail
        sb.append("\n[8] 当前进程 Logcat 尾部 (PID=").append(Process.myPid()).append(")\n");
        appendCurrentPidLogcat(sb, 200);

        return sb.toString();
    }

    private static void appendAppVersion(Context ctx, StringBuilder sb) {
        try {
            PackageInfo pi = ctx.getPackageManager().getPackageInfo(ctx.getPackageName(), 0);
            long vcode = (Build.VERSION.SDK_INT >= 28) ? pi.getLongVersionCode() : pi.versionCode;
            sb.append("App Version    : ").append(pi.versionName).append(" (versionCode=").append(vcode).append(")\n");
        } catch (Throwable ignored) {}
    }

    private static String exitReasonToString(int r) {
        switch (r) {
            case 1:  return "EXIT_SELF";
            case 2:  return "SIGNALED";
            case 3:  return "LOW_MEMORY";
            case 4:  return "CRASH_JAVA";
            case 5:  return "CRASH_NATIVE";
            case 6:  return "ANR";
            case 7:  return "INITIALIZATION_FAILURE";
            case 8:  return "PERMISSION_CHANGE";
            case 9:  return "EXCESSIVE_RESOURCE_USAGE";
            case 10: return "USER_REQUESTED";
            case 11: return "USER_STOPPED";
            case 12: return "DEPENDENCY_DIED";
            case 13: return "OTHER";
            default: return "REASON_" + r;
        }
    }

    private static void appendCurrentPidLogcat(StringBuilder sb, int maxLines) {
        int myPid = Process.myPid();
        java.lang.Process proc = null;
        try {
            proc = new ProcessBuilder("logcat", "-d", "-v", "time", "--pid=" + myPid, "-t", String.valueOf(maxLines))
                    .redirectErrorStream(true)
                    .start();
            try (BufferedReader br = new BufferedReader(new InputStreamReader(proc.getInputStream()))) {
                String line;
                int count = 0;
                while ((line = br.readLine()) != null) {
                    sb.append("  ").append(line).append('\n');
                    count++;
                }
                if (count == 0) {
                    sb.append("  (logcat 输出为空)\n");
                }
            }
        } catch (Throwable t) {
            sb.append("  logcat 执行提示: ").append(t.getMessage()).append('\n');
        } finally {
            if (proc != null) {
                try { proc.destroy(); } catch (Throwable ignored) {}
            }
        }
    }
}
