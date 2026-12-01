package com.xreal.starhandxr;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import com.xreal.sparrow.util.ServerNameHelper;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.SurfaceTexture;
import android.graphics.Typeface;
import android.media.MediaScannerConnection;
import android.net.Uri;
import android.os.Environment;
import android.provider.MediaStore;
import android.view.PixelCopy;
import android.view.Surface;
import android.view.View;
import android.view.Window;
import android.widget.Toast;
import java.io.FileInputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.concurrent.atomic.AtomicInteger;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.FloatBuffer;
import java.nio.ShortBuffer;
import android.content.res.AssetFileDescriptor;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;
import android.media.MediaCodec;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import android.media.MediaPlayer;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.PowerManager;
import android.os.Process;
import android.os.SystemClock;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.system.Os;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.lang.ref.WeakReference;
import java.util.LinkedHashSet;
import java.util.Set;

/**
 * Native OpenGL ES 3.0 + NRSDK 2.2 Full Bare-Hand Gesture Spatial Engine Bridge.
 * Package: com.xreal.starhandxr (100% isolated & coexists with com.xreal.solarorb)
 */
public final class StarHandNative {
    private static final String TAG = "StarHandXR";

    private static volatile boolean sDspEnvInjected = false;
    private static volatile boolean sDspEnvWithCtxInjected = false;
    private static volatile boolean sLoaded = false;
    private static volatile boolean sCameraPermissionPromptInFlight = false;
    private static volatile String sNebulaLibDir = "";
    private static volatile String sNebulaStageDir = "";
    private static volatile String sLastServiceParams = "";

    private static HandlerThread sSessionThread;
    private static Handler sSessionHandler;
    private static volatile WeakReference<Context> sActiveSessionCtxRef = new WeakReference<>(null);
    private static volatile boolean sSessionLoopWanted = false;
    private static volatile int sSessionGeneration = 0;

    // Lunar Surface Single-Play Slow Fade-In PCM Music Engine ("缓慢声音从小到大播放，只放一次")
    // Uses in-process MediaExtractor + MediaCodec -> 16-bit PCM AudioTrack (USAGE_GAME) so it
    // routes directly through AudioFlinger's PCM mixer to XREAL USB-C glasses speakers without
    // Qualcomm compressed-MP3 offload drops or ColorOS Display-0 MediaPlayer muting.
    private static final Object MOON_AUDIO_LOCK = new Object();
    private static final Handler sMusicHandler = new Handler(Looper.getMainLooper());
    private static int sHandledMoonVisitSeq = 0;
    private static volatile int sMoonMusicSessionId = 0;
    private static volatile boolean sMoonMusicActive = false;
    private static volatile boolean sMoonMusicFadeOutRequested = false;
    private static volatile boolean sMoonMusicImmediateStop = false;
    private static volatile AudioTrack sActiveMoonTrack = null;
    private static MediaPlayer sFallbackMoonPlayer = null;
    private static AudioFocusRequest sMoonFocusReq = null;
    private static float sCurrentMoonVol = 0.0f;

    // Right-Side Canopy Glass Real-Time Launch Video Engine (GL_TEXTURE_EXTERNAL_OES + Off-GL MediaPlayer)
    private static final Object LAUNCH_VIDEO_LOCK = new Object();
    private static HandlerThread sLaunchBgThread = null;
    private static volatile Handler sLaunchBgHandler = null;
    private static volatile SurfaceTexture sLaunchSurfaceTex = null;
    private static Surface sLaunchSurface = null;
    private static MediaPlayer sLaunchMediaPlayer = null;
    private static final AtomicInteger sLaunchPendingFrames = new AtomicInteger(0);
    private static final float[] sLaunchStMatrix = new float[]{
            1f, 0f, 0f, 0f,
            0f, 1f, 0f, 0f,
            0f, 0f, 1f, 0f,
            0f, 0f, 0f, 1f
    };
    private static volatile boolean sLaunchVideoPrepared = false;
    private static volatile boolean sLaunchVideoCompleted = false;
    private static volatile boolean sLaunchHasFirstFrame = false;
    private static volatile boolean sLaunchPlaying = false;
    private static volatile float sLaunchBaseSec = 0.0f;
    private static volatile long sLaunchBaseNano = 0L;
    private static volatile Context sLaunchAppCtx = null;

    private StarHandNative() {}

    /**
     * Injects Nebula's arm64 nativeLibraryDir into ADSP_LIBRARY_PATH & CDSP_LIBRARY_PATH
     * before loading native libraries so Snapdragon 8 Elite (V79) & 8 Gen 2 (V73) discover QNN/SNPE skels.
     */
    public static synchronized void injectHexagonDspEnv(Context ctx) {
        if (ctx != null) {
            XrDiagnosticLogger.installCrashRecorderOnce(ctx);
        }
        if (sDspEnvWithCtxInjected || (sDspEnvInjected && ctx == null)) return;
        try {
            Set<String> dirs = new LinkedHashSet<>();
            String bestNebulaArm64 = "";

            if (ctx != null) {
                String[] nebulaPkgs = new String[]{
                        "com.universal.xrbase",
                        "com.xreal.evapro.nebula",
                        "ai.nreal.evapro.nebula",
                        "ai.nreal.nebula.mainland",
                        "ai.nreal.nebula.universal",
                        "ai.nreal.nebula",
                        "com.xreal.nebula",
                        "com.xreal.companion"
                };
                for (String pkg : nebulaPkgs) {
                    try {
                        ApplicationInfo nebInfo = ctx.getPackageManager().getApplicationInfo(pkg, 0);
                        if (nebInfo != null) {
                            if (nebInfo.nativeLibraryDir != null && !nebInfo.nativeLibraryDir.isEmpty()) {
                                File f = new File(nebInfo.nativeLibraryDir);
                                if (f.isDirectory()) {
                                    dirs.add(f.getAbsolutePath());
                                    if (bestNebulaArm64.isEmpty()) bestNebulaArm64 = f.getAbsolutePath();
                                }
                            }
                            if (nebInfo.sourceDir != null && !nebInfo.sourceDir.isEmpty()) {
                                File parent = new File(nebInfo.sourceDir).getParentFile();
                                if (parent != null) {
                                    File arm64 = new File(parent, "lib/arm64");
                                    if (arm64.isDirectory()) {
                                        dirs.add(arm64.getAbsolutePath());
                                        if (bestNebulaArm64.isEmpty()) bestNebulaArm64 = arm64.getAbsolutePath();
                                    }
                                }
                            }
                        }
                    } catch (Throwable ignored) {
                    }
                }

                String[] sysNebulaDirs = new String[]{
                        "/system/app/com.xreal.evapro.nebula/lib/arm64",
                        "/system/priv-app/com.xreal.evapro.nebula/lib/arm64",
                        "/system/priv-app/Nebula/lib/arm64",
                        "/system/app/Nebula/lib/arm64",
                        "/product/app/com.xreal.evapro.nebula/lib/arm64",
                        "/product/priv-app/com.xreal.evapro.nebula/lib/arm64",
                        "/product/priv-app/Nebula/lib/arm64",
                        "/system_ext/app/com.xreal.evapro.nebula/lib/arm64",
                        "/system_ext/priv-app/com.xreal.evapro.nebula/lib/arm64",
                        "/system_ext/priv-app/Nebula/lib/arm64",
                        "/vendor/priv-app/Nebula/lib/arm64"
                };
                for (String sd : sysNebulaDirs) {
                    try {
                        File f = new File(sd);
                        if (f.isDirectory()) {
                            dirs.add(f.getAbsolutePath());
                            if (bestNebulaArm64.isEmpty()) bestNebulaArm64 = f.getAbsolutePath();
                        }
                    } catch (Throwable ignored) {
                    }
                }

                try {
                    File dataApp = new File("/data/app");
                    File[] topDirs = dataApp.listFiles();
                    if (topDirs != null) {
                        outer:
                        for (File d1 : topDirs) {
                            if (!d1.isDirectory()) continue;
                            if (d1.getName().contains("evapro.nebula")) {
                                File arm64 = new File(d1, "lib/arm64");
                                if (arm64.isDirectory()) {
                                    dirs.add(arm64.getAbsolutePath());
                                    if (bestNebulaArm64.isEmpty()) bestNebulaArm64 = arm64.getAbsolutePath();
                                    break;
                                }
                            }
                            File[] subDirs = d1.listFiles();
                            if (subDirs != null) {
                                for (File d2 : subDirs) {
                                    if (d2.isDirectory() && d2.getName().contains("evapro.nebula")) {
                                        File arm64 = new File(d2, "lib/arm64");
                                        if (arm64.isDirectory()) {
                                            dirs.add(arm64.getAbsolutePath());
                                            if (bestNebulaArm64.isEmpty()) bestNebulaArm64 = arm64.getAbsolutePath();
                                            break outer;
                                        }
                                    }
                                }
                            }
                        }
                    }
                } catch (Throwable ignored) {
                }

                String ownLibDir = ctx.getApplicationInfo().nativeLibraryDir;
                if (ownLibDir != null && !ownLibDir.isEmpty()) {
                    dirs.add(ownLibDir);
                }

                try {
                    File stageDir = new File(ctx.getFilesDir(), "nebula_arm64");
                    if (!stageDir.exists()) stageDir.mkdirs();
                    sNebulaStageDir = stageDir.getAbsolutePath();
                    dirs.add(sNebulaStageDir);
                } catch (Throwable ignored) {
                }
            }

            if (!bestNebulaArm64.isEmpty()) {
                sNebulaLibDir = bestNebulaArm64;
            }

            String existing = Os.getenv("ADSP_LIBRARY_PATH");
            if (existing != null && !existing.isEmpty()) {
                for (String part : existing.split(";")) {
                    if (!part.isEmpty()) dirs.add(part);
                }
            }

            String[] stdDspDirs = new String[]{
                    "/vendor/lib/rfsa/adsp",
                    "/vendor/lib64/rfsa/adsp",
                    "/vendor/dsp/cdsp",
                    "/vendor/dsp/adsp",
                    "/vendor/dsp/dsp",
                    "/vendor/dsp/images",
                    "/odm/lib/rfsa/adsp",
                    "/system/lib/rfsa/adsp",
                    "/system/vendor/lib/rfsa/adsp",
                    "/dsp"
            };
            for (String d : stdDspDirs) dirs.add(d);

            StringBuilder sb = new StringBuilder();
            for (String d : dirs) {
                if (sb.length() > 0) sb.append(';');
                sb.append(d);
            }

            String fullDspPath = sb.toString();
            Os.setenv("ADSP_LIBRARY_PATH", fullDspPath, true);
            Os.setenv("CDSP_LIBRARY_PATH", fullDspPath, true);
            sDspEnvInjected = true;
            if (ctx != null) {
                sDspEnvWithCtxInjected = true;
            }
            Log.i(TAG, "Injected Hexagon DSP ADSP_LIBRARY_PATH=" + fullDspPath + " nebulaArm64=" + sNebulaLibDir);
        } catch (Throwable t) {
            Log.w(TAG, "injectHexagonDspEnv notice: " + t.getMessage());
        }
    }

    private static synchronized Handler getSessionHandler() {
        if (sSessionHandler == null) {
            sSessionThread = new HandlerThread("StarHand-NRSDK-Session");
            sSessionThread.start();
            sSessionHandler = new Handler(sSessionThread.getLooper());
        }
        return sSessionHandler;
    }

    public static synchronized boolean ensureLoaded(Context ctx) {
        injectHexagonDspEnv(ctx);
        if (sLoaded) {
            if (ctx != null) {
                nativeSetPerfLiteMode(XrDeviceCompat.shouldEnablePerfLiteMode(ctx));
            }
            return true;
        }
        try {
            if (ctx != null && (sNebulaStageDir == null || sNebulaStageDir.isEmpty())) {
                File stageDir = new File(ctx.getFilesDir(), "nebula_arm64");
                if (!stageDir.exists()) stageDir.mkdirs();
                sNebulaStageDir = stageDir.getAbsolutePath();
            }
            try { System.loadLibrary("c++_shared"); } catch (Throwable ignored) {}
            try { System.loadLibrary("nr_libusb"); } catch (Throwable ignored) {}
            try { System.loadLibrary("nr_loader"); } catch (Throwable ignored) {}
            System.loadLibrary("starhand_mr");
            sLoaded = true;
            boolean perfLite = XrDeviceCompat.shouldEnablePerfLiteMode(ctx);
            nativeSetPerfLiteMode(perfLite);
            Log.i(TAG, "Loaded libstarhand_mr.so v5.5-BeamProSmooth (perfLite=" + perfLite + ") successfully");
            if (sNebulaStageDir != null && !sNebulaStageDir.isEmpty()) {
                nativeSetNebulaStageDir(sNebulaStageDir);
            }
            if (sNebulaLibDir != null && !sNebulaLibDir.isEmpty()) {
                nativeSetNebulaLibDir(sNebulaLibDir);
            }
            if (!sLastServiceParams.isEmpty()) {
                nativeSetServiceParams(sLastServiceParams);
            }
        } catch (Throwable t) {
            Log.e(TAG, "Failed to load libstarhand_mr.so", t);
        }
        return sLoaded;
    }

    public static boolean isLoaded() {
        return sLoaded;
    }

    public static String extractServiceParamsFromIntent(Intent intent) {
        if (intent == null) return "";
        try {
            String p = intent.getStringExtra("common_service_params");
            if (p != null && !p.isEmpty()) return p;
            p = intent.getStringExtra("nr_service_params");
            if (p != null && !p.isEmpty()) return p;
        } catch (Throwable ignored) {
        }
        return "";
    }

    public static void setServiceParamsCached(String params) {
        String clean = (params != null) ? params : "";
        sLastServiceParams = clean;
        if (sLoaded) {
            nativeSetServiceParams(clean);
        }
    }

    public static String getServiceParamsCached() {
        return sLastServiceParams != null ? sLastServiceParams : "";
    }

    public static void setCameraPermissionPromptInFlight(boolean inFlight) {
        sCameraPermissionPromptInFlight = inFlight;
    }

    public static boolean isCameraPermissionPromptInFlight() {
        return sCameraPermissionPromptInFlight;
    }

    public static void nativeInitSession(Context context, String serviceParams) {
        if (context != null && !sLoaded) {
            ensureLoaded(context);
        }
        if (!sLoaded || context == null) return;
        if (serviceParams != null && !serviceParams.isEmpty()) {
            setServiceParamsCached(serviceParams);
        }

        // Sync external glasses connection flag so phone gyroscope fallback is strictly blocked!
        boolean extConnected = (XrDeviceCompat.findBestExternalXrealDisplay(context) != null)
                || XrDeviceCompat.hasXrealUsbConnected(context);
        nativeSetExternalGlassesConnected(extConnected);

        // XREAL One / One Pro / 1S (built-in X1 spatial chip) anti-lockup guard on non-Beam Pro hosts:
        if (XrDeviceCompat.shouldBypassLegacyNrsdkForX1Chip(context)) {
            Log.i(TAG, "[X1-Compat] Detected XREAL One / X1 spatial chip on non-Beam Pro host -> bypassing legacy NRSDK to keep OSD menu unlocked!");
            sSessionLoopWanted = false;
            sSessionGeneration++;
            if (sSessionHandler != null) {
                sSessionHandler.removeCallbacksAndMessages(null);
            }
            nativeAbortNrsdkForX1Chip();
            return;
        }

        StarHandGlassActivity activeGlass = StarHandGlassActivity.getActiveInstance();
        Context sessionCtx = (activeGlass != null) ? activeGlass : context;
        sActiveSessionCtxRef = new WeakReference<>(sessionCtx);
        sSessionLoopWanted = true;
        final int gen = ++sSessionGeneration;
        final String sp = getServiceParamsCached();
        nativePrepareSession(sp);

        Handler h = getSessionHandler();
        h.removeCallbacksAndMessages(null);
        scheduleSessionAttempt(h, gen, 0, 0L);

        // On non-Beam Pro hosts, schedule logcat self-checks at +1.7s and +3.8s for "Set Property 37 error"
        if (!XrDeviceCompat.isGenuineBeamPro()) {
            final Context appCtx = context.getApplicationContext();
            scheduleX1Property37Watchdog(h, gen, appCtx, 1700L);
            scheduleX1Property37Watchdog(h, gen, appCtx, 3800L);
        }
    }

    private static void scheduleX1Property37Watchdog(final Handler h, final int gen, final Context appCtx, long delayMs) {
        h.postDelayed(() -> {
            if (gen != sSessionGeneration || !sLoaded || XrDeviceCompat.isGenuineBeamPro()) return;
            if (XrDeviceCompat.checkCurrentPidLogcatForProperty37Error()) {
                Log.w(TAG, "[X1-Compat] Detected 'Set Property 37 error' in logcat -> releasing NRSDK USB MCU for native X1 chip!");
                sSessionLoopWanted = false;
                sSessionGeneration++;
                h.removeCallbacksAndMessages(null);
                nativeAbortNrsdkForX1Chip();
            }
        }, delayMs);
    }

    private static void scheduleSessionAttempt(final Handler h, final int gen, final int attempt, long delayMs) {
        h.postDelayed(() -> {
            if (!sSessionLoopWanted || gen != sSessionGeneration || !sLoaded) return;
            StarHandGlassActivity activeGlass = StarHandGlassActivity.getActiveInstance();
            Context ctx = (activeGlass != null) ? activeGlass : sActiveSessionCtxRef.get();
            if (ctx == null) return;

            if (XrDeviceCompat.shouldBypassLegacyNrsdkForX1Chip(ctx)) {
                sSessionLoopWanted = false;
                nativeAbortNrsdkForX1Chip();
                return;
            }

            // Suspend NRSDK retry counter while CAMERA permission dialog is awaiting user decision:
            // NEVER increment attempt or clear common_service_params during permission prompt!
            if (sCameraPermissionPromptInFlight) {
                Log.i(TAG, "[PermHold] CAMERA permission dialog active -> suspending NRSDK retry counter (preserving service_params)");
                scheduleSessionAttempt(h, gen, attempt, 500L);
                return;
            }

            // Only clear stale service_params after the 6-second 6DoF warm-up window (attempt == 13 -> ~6.2s)
            if (attempt == 13 && !getServiceParamsCached().isEmpty()) {
                Log.i(TAG, "Clearing stale service_params after 6s warm-up for standalone Nebula Acceptor attach");
                setServiceParamsCached("");
            }
            boolean ok = false;
            try {
                ServerNameHelper.GetServerName(ctx);
                ok = nativeTryStartSessionSync(ctx, getServiceParamsCached());
            } catch (Throwable t) {
                Log.w(TAG, "nativeTryStartSessionSync error: " + t.getMessage());
            }
            if (ok || !sSessionLoopWanted || gen != sSessionGeneration) return;
            long nextDelay = (attempt < 16) ? 480L : 2000L;
            scheduleSessionAttempt(h, gen, attempt + 1, nextDelay);
        }, delayMs);
    }

    public static void stopSessionCleanly() {
        stopMoonMusicImmediate();
        releaseLaunchVideoImmediate();
        sSessionLoopWanted = false;
        sSessionGeneration++;
        sActiveSessionCtxRef = new WeakReference<>(null);
        if (sSessionHandler != null) {
            sSessionHandler.removeCallbacksAndMessages(null);
        }
        if (sLoaded) {
            try {
                nativeStopSession();
            } catch (Throwable ignored) {
            }
        }
    }

    public static void pollAndHandleMoonAudio(Context ctx) {
        if (!sLoaded || ctx == null) return;
        int packedState = nativeGetMoonAudioState();
        int legacyCmd = nativePollMoonAudioCommand();
        boolean wantMoon = (packedState & 1) != 0;
        int visitSeq = packedState >>> 1;

        boolean shouldStart = false;
        boolean shouldFadeOut = false;
        synchronized (MOON_AUDIO_LOCK) {
            if (wantMoon) {
                if (visitSeq > 0 && visitSeq != sHandledMoonVisitSeq) {
                    sHandledMoonVisitSeq = visitSeq;
                    shouldStart = true;
                } else if (legacyCmd == 1 && !sMoonMusicActive) {
                    shouldStart = true;
                }
            } else {
                if (sMoonMusicActive && !sMoonMusicFadeOutRequested) {
                    shouldFadeOut = true;
                } else if (legacyCmd == 2) {
                    shouldFadeOut = true;
                }
            }
        }

        if (shouldStart) {
            startMoonMusicOnceWithFadeIn(ctx.getApplicationContext());
        } else if (shouldFadeOut) {
            stopMoonMusicWithFadeOut();
        }
    }

    public static void startMoonMusicOnceWithFadeIn(final Context appCtx) {
        if (appCtx == null) return;
        final int mySession;
        synchronized (MOON_AUDIO_LOCK) {
            mySession = ++sMoonMusicSessionId;
            sMoonMusicActive = true;
            sMoonMusicFadeOutRequested = false;
            sMoonMusicImmediateStop = false;
            sMusicHandler.removeCallbacksAndMessages(null);
            abortPreviousTracksLocked();
        }

        Thread musicThread = new Thread(() -> runMoonMusicPcmStream(appCtx, mySession), "StarHand-MoonMusic");
        musicThread.setDaemon(true);
        musicThread.start();
    }

    private static void ensureAudibleMusicStreamAndFocus(Context appCtx) {
        try {
            AudioManager am = (AudioManager) appCtx.getSystemService(Context.AUDIO_SERVICE);
            if (am == null) return;
            int cur = am.getStreamVolume(AudioManager.STREAM_MUSIC);
            int max = am.getStreamMaxVolume(AudioManager.STREAM_MUSIC);
            Log.i(TAG, "MoonMusic STREAM_MUSIC volume=" + cur + "/" + max);
            int minAudible = Math.max(2, max / 5);
            if (cur <= minAudible && max > 0) {
                int gentleVol = Math.max(minAudible + 1, (int) Math.round(max * 0.46));
                am.setStreamVolume(AudioManager.STREAM_MUSIC, gentleVol, 0);
                Log.i(TAG, "MoonMusic raised ultra-low STREAM_MUSIC from " + cur + " -> " + gentleVol + "/" + max);
            }
            if (Build.VERSION.SDK_INT >= 26) {
                AudioFocusRequest req = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK)
                        .setAudioAttributes(XrealAudioRouter.newGameAudioAttributes(AudioAttributes.CONTENT_TYPE_SONIFICATION))
                        .setWillPauseWhenDucked(false)
                        .setOnAudioFocusChangeListener(focusChange -> {
                            // Never let Nebula AR Space focus shifts mute our in-app Lunar song
                        })
                        .build();
                synchronized (MOON_AUDIO_LOCK) {
                    sMoonFocusReq = req;
                }
                int focusRes = am.requestAudioFocus(req);
                Log.i(TAG, "MoonMusic requestAudioFocus(MAY_DUCK, USAGE_GAME) result=" + focusRes);
            }
        } catch (Throwable t) {
            Log.w(TAG, "MoonMusic audio stream/focus check notice: " + t.getMessage());
        }
    }

    private static void abandonMoonAudioFocus(Context appCtx) {
        try {
            AudioFocusRequest req;
            synchronized (MOON_AUDIO_LOCK) {
                req = sMoonFocusReq;
                sMoonFocusReq = null;
            }
            if (req != null && appCtx != null && Build.VERSION.SDK_INT >= 26) {
                AudioManager am = (AudioManager) appCtx.getSystemService(Context.AUDIO_SERVICE);
                if (am != null) {
                    am.abandonAudioFocusRequest(req);
                }
            }
        } catch (Throwable ignored) {
        }
    }

    private static AudioTrack createMoonPcmAudioTrack(Context appCtx, int sampleRate, int channels) {
        int chMask = (channels == 1) ? AudioFormat.CHANNEL_OUT_MONO : AudioFormat.CHANNEL_OUT_STEREO;
        int chCount = (channels == 1) ? 1 : 2;
        int minBuf = AudioTrack.getMinBufferSize(sampleRate, chMask, AudioFormat.ENCODING_PCM_16BIT);
        if (minBuf <= 0) {
            minBuf = sampleRate * chCount * 2 / 10;
        }
        int bufBytes = Math.max(minBuf * 4, sampleRate * chCount * 2 / 4); // ~250ms smooth buffer

        for (int attempt = 0; attempt < 3; attempt++) {
            try {
                AudioTrack track = new AudioTrack.Builder()
                        .setAudioAttributes(XrealAudioRouter.newGameAudioAttributes(AudioAttributes.CONTENT_TYPE_SONIFICATION))
                        .setAudioFormat(new AudioFormat.Builder()
                                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                                .setSampleRate(sampleRate)
                                .setChannelMask(chMask)
                                .build())
                        .setBufferSizeInBytes(bufBytes)
                        .setTransferMode(AudioTrack.MODE_STREAM)
                        .build();
                if (track.getState() == AudioTrack.STATE_INITIALIZED) {
                    XrealAudioRouter.bindAudioTrack(appCtx, track);
                    track.setVolume(1.0f);
                    return track;
                }
                track.release();
            } catch (Throwable t) {
                Log.w(TAG, "createMoonPcmAudioTrack attempt " + attempt + " notice: " + t.getMessage());
            }
            try {
                Thread.sleep(120L);
            } catch (InterruptedException ignored) {
                break;
            }
        }
        return null;
    }

    private static void writePcmSubChunks(AudioTrack track, short[] pcm, int totalShorts, int mySession) {
        if (track == null || totalShorts <= 0) return;
        int offset = 0;
        while (offset < totalShorts && mySession == sMoonMusicSessionId && !sMoonMusicImmediateStop) {
            int step = Math.min(2048, totalShorts - offset);
            int written = track.write(pcm, offset, step, AudioTrack.WRITE_BLOCKING);
            if (written <= 0) {
                break;
            }
            offset += written;
        }
    }

    private static void runMoonMusicPcmStream(final Context appCtx, final int mySession) {
        try {
            Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO);
        } catch (Throwable ignored) {
        }

        PowerManager.WakeLock wakeLock = null;
        AssetFileDescriptor afd = null;
        MediaExtractor extractor = null;
        MediaCodec codec = null;
        AudioTrack track = null;
        long renderedFrames = 0L;

        try {
            try {
                PowerManager pm = (PowerManager) appCtx.getSystemService(Context.POWER_SERVICE);
                if (pm != null) {
                    wakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "starhandxr:MoonMusic");
                    wakeLock.setReferenceCounted(false);
                    wakeLock.acquire(240_000L);
                }
            } catch (Throwable ignored) {
            }

            ensureAudibleMusicStreamAndFocus(appCtx);

            afd = appCtx.getAssets().openFd("audio/moon_song.mp3");
            extractor = new MediaExtractor();
            extractor.setDataSource(afd.getFileDescriptor(), afd.getStartOffset(), afd.getLength());

            int audioTrackIdx = -1;
            MediaFormat inputFormat = null;
            String mime = null;
            for (int i = 0; i < extractor.getTrackCount(); i++) {
                MediaFormat fmt = extractor.getTrackFormat(i);
                String m = fmt.getString(MediaFormat.KEY_MIME);
                if (m != null && m.startsWith("audio/")) {
                    audioTrackIdx = i;
                    inputFormat = fmt;
                    mime = m;
                    break;
                }
            }
            if (audioTrackIdx < 0 || inputFormat == null || mime == null) {
                throw new IllegalStateException("No audio track found in assets/audio/moon_song.mp3");
            }
            extractor.selectTrack(audioTrackIdx);

            int sampleRate = inputFormat.containsKey(MediaFormat.KEY_SAMPLE_RATE)
                    ? inputFormat.getInteger(MediaFormat.KEY_SAMPLE_RATE) : 48000;
            int channels = inputFormat.containsKey(MediaFormat.KEY_CHANNEL_COUNT)
                    ? inputFormat.getInteger(MediaFormat.KEY_CHANNEL_COUNT) : 2;
            int pcmEncoding = AudioFormat.ENCODING_PCM_16BIT;
            if (Build.VERSION.SDK_INT >= 24) {
                inputFormat.setInteger(MediaFormat.KEY_PCM_ENCODING, AudioFormat.ENCODING_PCM_16BIT);
            }

            codec = MediaCodec.createDecoderByType(mime);
            codec.configure(inputFormat, null, null, 0);
            codec.start();

            MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
            short[] pcmChunk = new short[8192];
            boolean inputEOS = false;
            boolean outputEOS = false;
            boolean fadedOutComplete = false;
            boolean loggedFullVol = false;

            // Perceptual Slow Fade-In Curve:
            // Starts gently audible right away (0.16) even on XREAL open-ear temple speakers during
            // the song's delicate opening bars, then swells smoothly over 7.5s up to rich 1.15 peak-safe gain!
            final float startGain = 0.16f;
            final float targetGain = 1.15f;
            float fadeInFrames = 7.5f * sampleRate;
            long fadeInFramesLong = (long) fadeInFrames;
            float fadeOutTotalFrames = 0.85f * sampleRate;
            long fadeOutFrames = 0L;
            float fadeOutStartGain = -1.0f;

            while (!outputEOS && !fadedOutComplete
                    && mySession == sMoonMusicSessionId && !sMoonMusicImmediateStop) {
                if (!inputEOS) {
                    int inIdx = codec.dequeueInputBuffer(8_000L);
                    if (inIdx >= 0) {
                        ByteBuffer inBuf = codec.getInputBuffer(inIdx);
                        if (inBuf != null) {
                            inBuf.clear();
                            int sampleSize = extractor.readSampleData(inBuf, 0);
                            if (sampleSize < 0) {
                                codec.queueInputBuffer(inIdx, 0, 0, 0L, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                                inputEOS = true;
                            } else {
                                long ptsUs = Math.max(0L, extractor.getSampleTime());
                                codec.queueInputBuffer(inIdx, 0, sampleSize, ptsUs, 0);
                                extractor.advance();
                            }
                        }
                    }
                }

                int outIdx = codec.dequeueOutputBuffer(info, 10_000L);
                if (outIdx == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    MediaFormat outFmt = codec.getOutputFormat();
                    int newRate = outFmt.containsKey(MediaFormat.KEY_SAMPLE_RATE)
                            ? outFmt.getInteger(MediaFormat.KEY_SAMPLE_RATE) : sampleRate;
                    int newCh = outFmt.containsKey(MediaFormat.KEY_CHANNEL_COUNT)
                            ? outFmt.getInteger(MediaFormat.KEY_CHANNEL_COUNT) : channels;
                    if (Build.VERSION.SDK_INT >= 24 && outFmt.containsKey(MediaFormat.KEY_PCM_ENCODING)) {
                        pcmEncoding = outFmt.getInteger(MediaFormat.KEY_PCM_ENCODING);
                    }
                    if (track == null || newRate != sampleRate || newCh != channels) {
                        if (track != null) {
                            try { track.stop(); } catch (Throwable ignored) {}
                            try { track.release(); } catch (Throwable ignored) {}
                        }
                        sampleRate = newRate;
                        channels = newCh;
                        fadeInFrames = 7.5f * sampleRate;
                        fadeInFramesLong = (long) fadeInFrames;
                        fadeOutTotalFrames = 0.85f * sampleRate;
                        track = createMoonPcmAudioTrack(appCtx, sampleRate, channels);
                        if (track == null) {
                            throw new IllegalStateException("AudioTrack failed to initialize");
                        }
                        sActiveMoonTrack = track;
                        track.play();
                        Log.i(TAG, "MoonMusic PCM AudioTrack started (USAGE_GAME, "
                                + sampleRate + "Hz, ch=" + channels + ", enc=" + pcmEncoding
                                + ", single-play slow fade-in 0.16->1.15 over 7.5s)");
                    }
                } else if (outIdx >= 0) {
                    if ((info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) {
                        outputEOS = true;
                    }
                    ByteBuffer outBuf = codec.getOutputBuffer(outIdx);
                    if (outBuf != null && info.size > 0 && (info.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) == 0) {
                        if (track == null) {
                            track = createMoonPcmAudioTrack(appCtx, sampleRate, channels);
                            if (track == null) {
                                codec.releaseOutputBuffer(outIdx, false);
                                throw new IllegalStateException("AudioTrack failed to initialize");
                            }
                            sActiveMoonTrack = track;
                            track.play();
                            Log.i(TAG, "MoonMusic PCM AudioTrack started (" + sampleRate + "Hz, ch=" + channels + ")");
                        }

                        outBuf.position(info.offset);
                        outBuf.limit(info.offset + info.size);
                        outBuf.order(ByteOrder.nativeOrder());
                        final int ch = Math.max(1, channels);

                        if (pcmEncoding == AudioFormat.ENCODING_PCM_FLOAT) {
                            FloatBuffer fb = outBuf.asFloatBuffer();
                            int totalSamples = fb.remaining();
                            int idx = 0;
                            while (idx < totalSamples && mySession == sMoonMusicSessionId && !sMoonMusicImmediateStop) {
                                int chunkSamples = Math.min(pcmChunk.length, totalSamples - idx);
                                if (ch > 1 && chunkSamples > ch) {
                                    chunkSamples -= (chunkSamples % ch);
                                }
                                boolean stopAfterChunk = false;
                                for (int i = 0; i < chunkSamples; i += ch) {
                                    float u = (renderedFrames >= fadeInFramesLong) ? 1.0f : (renderedFrames / fadeInFrames);
                                    float smooth = u * (0.42f + 0.58f * u * (3.0f - 2.0f * u));
                                    float gain = startGain + (targetGain - startGain) * smooth;
                                    renderedFrames++;
                                    if (sMoonMusicFadeOutRequested) {
                                        if (fadeOutStartGain < 0.0f) fadeOutStartGain = gain;
                                        float rem = 1.0f - (fadeOutFrames / fadeOutTotalFrames);
                                        fadeOutFrames++;
                                        if (rem <= 0.0f) {
                                            gain = 0.0f;
                                            stopAfterChunk = true;
                                        } else {
                                            gain = fadeOutStartGain * rem * rem;
                                        }
                                    }
                                    sCurrentMoonVol = gain;
                                    for (int c = 0; c < ch && (i + c) < chunkSamples; c++) {
                                        int iv = Math.round(fb.get(idx + i + c) * gain * 32767.0f);
                                        if (iv > 32767) iv = 32767;
                                        else if (iv < -32767) iv = -32767;
                                        pcmChunk[i + c] = (short) iv;
                                    }
                                }
                                writePcmSubChunks(track, pcmChunk, chunkSamples, mySession);
                                idx += chunkSamples;
                                if (stopAfterChunk) {
                                    fadedOutComplete = true;
                                    break;
                                }
                            }
                        } else {
                            ShortBuffer sb = outBuf.asShortBuffer();
                            int totalSamples = sb.remaining();
                            int idx = 0;
                            while (idx < totalSamples && mySession == sMoonMusicSessionId && !sMoonMusicImmediateStop) {
                                int chunkSamples = Math.min(pcmChunk.length, totalSamples - idx);
                                if (ch > 1 && chunkSamples > ch) {
                                    chunkSamples -= (chunkSamples % ch);
                                }
                                boolean stopAfterChunk = false;
                                for (int i = 0; i < chunkSamples; i += ch) {
                                    float u = (renderedFrames >= fadeInFramesLong) ? 1.0f : (renderedFrames / fadeInFrames);
                                    float smooth = u * (0.42f + 0.58f * u * (3.0f - 2.0f * u));
                                    float gain = startGain + (targetGain - startGain) * smooth;
                                    renderedFrames++;
                                    if (sMoonMusicFadeOutRequested) {
                                        if (fadeOutStartGain < 0.0f) fadeOutStartGain = gain;
                                        float rem = 1.0f - (fadeOutFrames / fadeOutTotalFrames);
                                        fadeOutFrames++;
                                        if (rem <= 0.0f) {
                                            gain = 0.0f;
                                            stopAfterChunk = true;
                                        } else {
                                            gain = fadeOutStartGain * rem * rem;
                                        }
                                    }
                                    sCurrentMoonVol = gain;
                                    for (int c = 0; c < ch && (i + c) < chunkSamples; c++) {
                                        int iv = Math.round(sb.get(idx + i + c) * gain);
                                        if (iv > 32767) iv = 32767;
                                        else if (iv < -32767) iv = -32767;
                                        pcmChunk[i + c] = (short) iv;
                                    }
                                }
                                writePcmSubChunks(track, pcmChunk, chunkSamples, mySession);
                                idx += chunkSamples;
                                if (stopAfterChunk) {
                                    fadedOutComplete = true;
                                    break;
                                }
                            }
                        }

                        if (!loggedFullVol && renderedFrames >= fadeInFramesLong && !sMoonMusicFadeOutRequested) {
                            loggedFullVol = true;
                            Log.i(TAG, "MoonMusic slow fade-in completed -> full warm volume (frames=" + renderedFrames + ")");
                        }
                    }
                    codec.releaseOutputBuffer(outIdx, false);
                }
            }

            if (outputEOS && !fadedOutComplete && !sMoonMusicImmediateStop && mySession == sMoonMusicSessionId) {
                try {
                    Thread.sleep(240L);
                } catch (InterruptedException ignored) {
                }
                Log.i(TAG, "MoonMusic completed single playback strictly once (frames=" + renderedFrames + ")");
            } else if (fadedOutComplete) {
                Log.i(TAG, "MoonMusic faded out cleanly on return to Solar System.");
            }
        } catch (Throwable t) {
            Log.e(TAG, "MoonMusic PCM stream error after frames=" + renderedFrames + ", invoking USAGE_GAME fallback", t);
            if (renderedFrames < 24000L && mySession == sMoonMusicSessionId && !sMoonMusicImmediateStop) {
                startFallbackMediaPlayerOnce(appCtx, mySession);
                return;
            }
        } finally {
            if (sActiveMoonTrack == track) {
                sActiveMoonTrack = null;
            }
            if (track != null) {
                try { track.pause(); } catch (Throwable ignored) {}
                try { track.flush(); } catch (Throwable ignored) {}
                try { track.release(); } catch (Throwable ignored) {}
            }
            if (codec != null) {
                try { codec.stop(); } catch (Throwable ignored) {}
                try { codec.release(); } catch (Throwable ignored) {}
            }
            if (extractor != null) {
                try { extractor.release(); } catch (Throwable ignored) {}
            }
            if (afd != null) {
                try { afd.close(); } catch (Throwable ignored) {}
            }
            boolean isCurrentSession = false;
            synchronized (MOON_AUDIO_LOCK) {
                if (mySession == sMoonMusicSessionId && sFallbackMoonPlayer == null) {
                    sMoonMusicActive = false;
                    isCurrentSession = true;
                }
            }
            if (isCurrentSession) {
                abandonMoonAudioFocus(appCtx);
            }
            if (wakeLock != null && wakeLock.isHeld()) {
                try { wakeLock.release(); } catch (Throwable ignored) {}
            }
        }
    }

    private static void startFallbackMediaPlayerOnce(final Context appCtx, final int mySession) {
        sMusicHandler.post(() -> {
            synchronized (MOON_AUDIO_LOCK) {
                if (mySession != sMoonMusicSessionId || sMoonMusicImmediateStop) return;
                try {
                    MediaPlayer mp = new MediaPlayer();
                    mp.setAudioAttributes(XrealAudioRouter.newGameAudioAttributes(AudioAttributes.CONTENT_TYPE_SONIFICATION));
                    try (AssetFileDescriptor afd = appCtx.getAssets().openFd("audio/moon_song.mp3")) {
                        mp.setDataSource(afd.getFileDescriptor(), afd.getStartOffset(), afd.getLength());
                    }
                    mp.setLooping(false);
                    mp.setOnCompletionListener(player -> {
                        synchronized (MOON_AUDIO_LOCK) {
                            if (sFallbackMoonPlayer == player) {
                                sFallbackMoonPlayer = null;
                                sMoonMusicActive = false;
                            }
                            try { player.release(); } catch (Throwable ignored) {}
                        }
                    });
                    mp.prepare();
                    XrealAudioRouter.bindMediaPlayer(appCtx, mp);
                    sCurrentMoonVol = 0.18f;
                    mp.setVolume(sCurrentMoonVol, sCurrentMoonVol);
                    mp.start();
                    sFallbackMoonPlayer = mp;
                    Log.i(TAG, "Started fallback USAGE_GAME MediaPlayer for moon_song.mp3 (looping=false)");

                    final long startMs = SystemClock.uptimeMillis();
                    Runnable step = new Runnable() {
                        @Override
                        public void run() {
                            synchronized (MOON_AUDIO_LOCK) {
                                if (mySession != sMoonMusicSessionId || sFallbackMoonPlayer == null) return;
                                if (sMoonMusicFadeOutRequested) {
                                    sCurrentMoonVol *= 0.72f;
                                    if (sCurrentMoonVol < 0.02f) {
                                        try { sFallbackMoonPlayer.stop(); } catch (Throwable ignored) {}
                                        try { sFallbackMoonPlayer.release(); } catch (Throwable ignored) {}
                                        sFallbackMoonPlayer = null;
                                        sMoonMusicActive = false;
                                        return;
                                    }
                                    try { sFallbackMoonPlayer.setVolume(sCurrentMoonVol, sCurrentMoonVol); } catch (Throwable ignored) {}
                                    sMusicHandler.postDelayed(this, 80L);
                                    return;
                                }
                                float u = Math.min(1.0f, (SystemClock.uptimeMillis() - startMs) / 7500.0f);
                                float vol = 0.18f + 0.82f * (u * (0.45f + 0.55f * u * (3.0f - 2.0f * u)));
                                sCurrentMoonVol = vol;
                                try {
                                    if (sFallbackMoonPlayer.isPlaying()) {
                                        sFallbackMoonPlayer.setVolume(vol, vol);
                                    }
                                } catch (Throwable ignored) {
                                }
                                if (u < 1.0f) {
                                    sMusicHandler.postDelayed(this, 100L);
                                }
                            }
                        }
                    };
                    sMusicHandler.postDelayed(step, 100L);
                } catch (Throwable t) {
                    sMoonMusicActive = false;
                    Log.e(TAG, "Fallback MediaPlayer also failed", t);
                }
            }
        });
    }

    private static void abortPreviousTracksLocked() {
        AudioTrack prevTrack = sActiveMoonTrack;
        sActiveMoonTrack = null;
        if (prevTrack != null) {
            try { prevTrack.pause(); } catch (Throwable ignored) {}
            try { prevTrack.flush(); } catch (Throwable ignored) {}
        }
        if (sFallbackMoonPlayer != null) {
            try { sFallbackMoonPlayer.stop(); } catch (Throwable ignored) {}
            try { sFallbackMoonPlayer.release(); } catch (Throwable ignored) {}
            sFallbackMoonPlayer = null;
        }
    }

    public static void stopMoonMusicWithFadeOut() {
        synchronized (MOON_AUDIO_LOCK) {
            if (!sMoonMusicActive) return;
            sMoonMusicFadeOutRequested = true;
        }
    }

    public static void stopMoonMusicImmediate() {
        synchronized (MOON_AUDIO_LOCK) {
            sMoonMusicSessionId++;
            sMoonMusicImmediateStop = true;
            sMoonMusicFadeOutRequested = true;
            sMoonMusicActive = false;
            sMusicHandler.removeCallbacksAndMessages(null);
            abortPreviousTracksLocked();
        }
    }

    // ========================================================================
    // Right-Side Canopy Glass Real-Time Video Sync Engine (earth_launch/launch_video.mp4)
    // Zero-IPC on 72Hz GL Render Thread: MediaPlayer runs 100% on sLaunchBgHandler!
    // ========================================================================
    private static synchronized Handler ensureLaunchBgHandler() {
        if (sLaunchBgThread == null || !sLaunchBgThread.isAlive()) {
            sLaunchBgThread = new HandlerThread("StarHandLaunchVideoBg");
            sLaunchBgThread.start();
            sLaunchBgHandler = new Handler(sLaunchBgThread.getLooper());
        }
        return sLaunchBgHandler;
    }

    private static final Runnable sLaunchDriftSyncTask = new Runnable() {
        @Override
        public void run() {
            synchronized (LAUNCH_VIDEO_LOCK) {
                MediaPlayer mp = sLaunchMediaPlayer;
                if (mp != null && sLaunchVideoPrepared && sLaunchPlaying && !sLaunchVideoCompleted) {
                    try {
                        if (mp.isPlaying()) {
                            float hwSec = Math.max(0.0f, mp.getCurrentPosition() * 0.001f);
                            sLaunchBaseSec = hwSec;
                            sLaunchBaseNano = System.nanoTime();
                        }
                    } catch (Throwable ignored) {}
                }
            }
            Handler h = sLaunchBgHandler;
            if (h != null && sLaunchPlaying && !sLaunchVideoCompleted) {
                h.postDelayed(this, 600L);
            }
        }
    };

    public static void initLaunchVideoSurfaceOnGlThread(Context ctx, int oesTexId) {
        if (ctx != null) {
            sLaunchAppCtx = ctx.getApplicationContext();
        }
        final Handler bg = ensureLaunchBgHandler();
        synchronized (LAUNCH_VIDEO_LOCK) {
            releaseLaunchVideoLocked();
            if (oesTexId <= 0 || sLaunchAppCtx == null) return;
            try {
                sLaunchPendingFrames.set(0);
                sLaunchHasFirstFrame = false;
                sLaunchVideoCompleted = false;
                sLaunchVideoPrepared = false;
                sLaunchPlaying = false;
                sLaunchBaseSec = 0.0f;
                sLaunchBaseNano = System.nanoTime();
                android.opengl.Matrix.setIdentityM(sLaunchStMatrix, 0);

                SurfaceTexture st = new SurfaceTexture(oesTexId);
                st.setDefaultBufferSize(1280, 720);
                st.setOnFrameAvailableListener(surfaceTexture -> sLaunchPendingFrames.incrementAndGet(), bg);
                final Surface surf = new Surface(st);
                sLaunchSurfaceTex = st;
                sLaunchSurface = surf;

                // Prepare MediaPlayer asynchronously on background thread so GL init is instant!
                bg.post(() -> {
                    synchronized (LAUNCH_VIDEO_LOCK) {
                        if (sLaunchSurface != surf || sLaunchAppCtx == null) return;
                        try {
                            MediaPlayer mp = new MediaPlayer();
                            mp.setAudioAttributes(XrealAudioRouter.newGameAudioAttributes(AudioAttributes.CONTENT_TYPE_MOVIE));
                            try (AssetFileDescriptor afd = sLaunchAppCtx.getAssets().openFd("earth_launch/launch_video.mp4")) {
                                mp.setDataSource(afd.getFileDescriptor(), afd.getStartOffset(), afd.getLength());
                            }
                            mp.setSurface(surf);
                            mp.setLooping(false);
                            mp.setOnCompletionListener(player -> {
                                sLaunchPlaying = false;
                                sLaunchBaseSec = 103.03f;
                                sLaunchVideoCompleted = true;
                                Log.i(TAG, "[EarthLaunchVideo] Completed 103.03s launch sequence -> weightless orbital coast");
                            });
                            mp.prepare();
                            XrealAudioRouter.bindMediaPlayer(sLaunchAppCtx, mp);
                            mp.setVolume(1.0f, 1.0f);
                            sLaunchMediaPlayer = mp;
                            sLaunchVideoPrepared = true;
                            Log.i(TAG, "[EarthLaunchVideo] Prepared earth_launch/launch_video.mp4 on OES tex=" + oesTexId);
                        } catch (Throwable t) {
                            Log.e(TAG, "[EarthLaunchVideo] Failed to prepare launch_video.mp4", t);
                            releaseLaunchVideoLocked();
                        }
                    }
                });
            } catch (Throwable t) {
                Log.e(TAG, "[EarthLaunchVideo] Failed to create SurfaceTexture", t);
                releaseLaunchVideoLocked();
            }
        }
    }

    private static void dispatchLaunchVideoCommandAsync(final int cmd) {
        Handler bg = ensureLaunchBgHandler();
        if (cmd == 1) {
            sLaunchVideoCompleted = false;
            sLaunchBaseSec = 0.0f;
            sLaunchBaseNano = System.nanoTime();
            sLaunchPlaying = true;
        } else if (cmd == 2) {
            sLaunchPlaying = false;
            sLaunchVideoCompleted = false;
            sLaunchHasFirstFrame = false;
            sLaunchBaseSec = 0.0f;
        } else if (cmd >= 1000) {
            sLaunchVideoCompleted = false;
            sLaunchBaseSec = (cmd - 1000) * 0.1f;
            sLaunchBaseNano = System.nanoTime();
            sLaunchPlaying = true;
        }
        bg.post(() -> {
            synchronized (LAUNCH_VIDEO_LOCK) {
                MediaPlayer mp = sLaunchMediaPlayer;
                if (mp == null || !sLaunchVideoPrepared) return;
                try {
                    if (cmd == 1) {
                        if (sLaunchAppCtx != null) ensureAudibleMusicStreamAndFocus(sLaunchAppCtx);
                        if (Build.VERSION.SDK_INT >= 26) {
                            mp.seekTo(0L, MediaPlayer.SEEK_CLOSEST);
                        } else {
                            mp.seekTo(0);
                        }
                        mp.setVolume(1.0f, 1.0f);
                        mp.start();
                        sLaunchBaseSec = 0.0f;
                        sLaunchBaseNano = System.nanoTime();
                        bg.removeCallbacks(sLaunchDriftSyncTask);
                        bg.postDelayed(sLaunchDriftSyncTask, 600L);
                        Log.i(TAG, "[EarthLaunchVideo] Pre-flight checklist [3/3] confirmed -> STARTED real-time launch video!");
                    } else if (cmd == 2) {
                        bg.removeCallbacks(sLaunchDriftSyncTask);
                        if (mp.isPlaying()) mp.pause();
                        mp.seekTo(0);
                        Log.i(TAG, "[EarthLaunchVideo] Reset launch video to standby (0.0s)");
                    } else if (cmd >= 1000) {
                        long targetMs = (long) (cmd - 1000) * 100L;
                        if (sLaunchAppCtx != null) ensureAudibleMusicStreamAndFocus(sLaunchAppCtx);
                        if (!mp.isPlaying()) {
                            mp.setVolume(1.0f, 1.0f);
                            mp.start();
                        }
                        if (Build.VERSION.SDK_INT >= 26) {
                            mp.seekTo(targetMs, MediaPlayer.SEEK_CLOSEST);
                        } else {
                            mp.seekTo((int) targetMs);
                        }
                        sLaunchBaseSec = targetMs * 0.001f;
                        sLaunchBaseNano = System.nanoTime();
                        bg.removeCallbacks(sLaunchDriftSyncTask);
                        bg.postDelayed(sLaunchDriftSyncTask, 600L);
                        Log.i(TAG, "[EarthLaunchVideo] Seeked launch video to " + (targetMs * 0.001f) + "s");
                    }
                } catch (Throwable t) {
                    Log.w(TAG, "[EarthLaunchVideo] Bg cmd notice: " + t.getMessage());
                }
            }
        });
    }

    public static void updateLaunchVideoOnGlThread() {
        if (!sLoaded) return;
        int cmd = nativePollLaunchVideoCommand();
        if (cmd != 0) {
            dispatchLaunchVideoCommandAsync(cmd);
        }

        // Lock-free, zero-IPC OES frame latch (runs ONLY when a new 30fps video frame arrived!)
        SurfaceTexture st = sLaunchSurfaceTex;
        if (st != null && sLaunchPendingFrames.getAndSet(0) > 0) {
            try {
                st.updateTexImage();
                st.getTransformMatrix(sLaunchStMatrix);
                sLaunchHasFirstFrame = true;
            } catch (Throwable ignored) {}
        }

        boolean completed = sLaunchVideoCompleted;
        boolean playing = sLaunchPlaying && !completed;
        float posSec;
        if (completed) {
            posSec = 103.03f;
        } else if (playing) {
            float dtSec = Math.max(0.0f, (System.nanoTime() - sLaunchBaseNano) * 1e-9f);
            posSec = Math.min(103.03f, sLaunchBaseSec + dtSec);
        } else {
            posSec = sLaunchBaseSec;
        }
        nativeUpdateLaunchVideoState(playing && sLaunchHasFirstFrame, completed, posSec, sLaunchStMatrix);
    }

    private static void releaseLaunchVideoLocked() {
        sLaunchVideoPrepared = false;
        sLaunchVideoCompleted = false;
        sLaunchHasFirstFrame = false;
        sLaunchPlaying = false;
        sLaunchBaseSec = 0.0f;
        sLaunchPendingFrames.set(0);
        Handler bg = sLaunchBgHandler;
        if (bg != null) {
            bg.removeCallbacks(sLaunchDriftSyncTask);
        }
        if (sLaunchMediaPlayer != null) {
            try { sLaunchMediaPlayer.stop(); } catch (Throwable ignored) {}
            try { sLaunchMediaPlayer.release(); } catch (Throwable ignored) {}
            sLaunchMediaPlayer = null;
        }
        if (sLaunchSurface != null) {
            try { sLaunchSurface.release(); } catch (Throwable ignored) {}
            sLaunchSurface = null;
        }
        if (sLaunchSurfaceTex != null) {
            try { sLaunchSurfaceTex.setOnFrameAvailableListener(null); } catch (Throwable ignored) {}
            try { sLaunchSurfaceTex.release(); } catch (Throwable ignored) {}
            sLaunchSurfaceTex = null;
        }
    }

    public static void releaseLaunchVideoImmediate() {
        synchronized (LAUNCH_VIDEO_LOCK) {
            releaseLaunchVideoLocked();
        }
    }

    // ========================================================================
    // Left-Eye SBS Screenshot Capture (/sdcard/Android/data/com.xreal.starhandxr/files/shots/)
    // ========================================================================
    public interface ScreenshotSavedListener {
        void onSaved(String fullPath, int width, int height);
    }

    private static final Object sScreenshotLock = new Object();
    private static volatile boolean sScreenshotPending = false;
    private static volatile boolean sScreenshotSaving = false;
    private static volatile ScreenshotSavedListener sScreenshotListener = null;

    public static void triggerScreenshotCapture() {
        triggerScreenshotCapture(null);
    }

    public static void triggerScreenshotCapture(ScreenshotSavedListener listener) {
        if (!sLoaded) return;
        synchronized (sScreenshotLock) {
            if (listener != null) {
                sScreenshotListener = listener;
            }
            sScreenshotPending = true;
        }
        nativeRequestScreenshot();
    }

    public static boolean cancelUnconsumedScreenshotRequest() {
        synchronized (sScreenshotLock) {
            if (sScreenshotPending && !sScreenshotSaving) {
                sScreenshotPending = false;
                sScreenshotListener = null;
                return true;
            }
            return false;
        }
    }

    /**
     * Exports a verified PNG file directly into the System Photo Album (DCIM/StarHandXR) via
     * MediaStore (zero permission needed on Android 10–16) so users can immediately view or send
     * screenshots in System Gallery / WeChat / QQ for feedback.
     */
    public static String exportPngToSystemAlbum(Context appCtx, File srcPngFile, String displayName) {
        if (appCtx == null || srcPngFile == null || !srcPngFile.isFile()) return "";
        long nowMs = System.currentTimeMillis();
        long nowSec = nowMs / 1000L;
        if (Build.VERSION.SDK_INT >= 29) {
            ContentResolver resolver = appCtx.getContentResolver();
            if (resolver != null) {
                Uri itemUri = null;
                try {
                    ContentValues values = new ContentValues();
                    values.put(MediaStore.Images.Media.DISPLAY_NAME, displayName);
                    values.put(MediaStore.Images.Media.MIME_TYPE, "image/png");
                    values.put(MediaStore.Images.Media.DATE_ADDED, nowSec);
                    values.put(MediaStore.Images.Media.DATE_MODIFIED, nowSec);
                    values.put(MediaStore.Images.Media.DATE_TAKEN, nowMs);
                    values.put(MediaStore.Images.Media.RELATIVE_PATH, Environment.DIRECTORY_DCIM + "/StarHandXR");
                    values.put(MediaStore.Images.Media.IS_PENDING, 1);

                    itemUri = resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values);
                    if (itemUri != null) {
                        try (OutputStream os = resolver.openOutputStream(itemUri);
                             FileInputStream fis = new FileInputStream(srcPngFile)) {
                            if (os == null) throw new java.io.IOException("MediaStore OutputStream is null");
                            byte[] buf = new byte[131072];
                            int n;
                            while ((n = fis.read(buf)) > 0) {
                                os.write(buf, 0, n);
                            }
                            os.flush();
                        }
                        ContentValues done = new ContentValues();
                        done.put(MediaStore.Images.Media.IS_PENDING, 0);
                        resolver.update(itemUri, done, null, null);
                        Log.i(TAG, "[Screenshot-Album] Exported to MediaStore Album: " + itemUri + " (DCIM/StarHandXR/" + displayName + ")");
                        return "系统相册 DCIM/StarHandXR/" + displayName;
                    }
                } catch (Throwable t) {
                    Log.w(TAG, "[Screenshot-Album] MediaStore export warning: " + t.getMessage());
                    if (itemUri != null) {
                        try { resolver.delete(itemUri, null, null); } catch (Throwable ignored) {}
                    }
                }
            }
        } else {
            try {
                File dcimRoot = Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DCIM);
                File albumDir = new File(dcimRoot, "StarHandXR");
                if (!albumDir.exists()) albumDir.mkdirs();
                File pubFile = new File(albumDir, displayName);
                try (FileInputStream fis = new FileInputStream(srcPngFile);
                     FileOutputStream fos = new FileOutputStream(pubFile)) {
                    byte[] buf = new byte[131072];
                    int n;
                    while ((n = fis.read(buf)) > 0) {
                        fos.write(buf, 0, n);
                    }
                    fos.flush();
                }
                MediaScannerConnection.scanFile(appCtx,
                        new String[]{pubFile.getAbsolutePath()},
                        new String[]{"image/png"},
                        null);
                return "系统相册 DCIM/StarHandXR/" + displayName;
            } catch (Throwable t) {
                Log.w(TAG, "[Screenshot-Album] Legacy DCIM export warning: " + t.getMessage());
            }
        }
        return "";
    }

    private static void saveBitmapToShotsAndAlbumAsync(final Context appCtx, final Bitmap bmp, final String prefix) {
        if (appCtx == null || bmp == null) return;
        new Thread(() -> {
            try {
                File shotsDir = appCtx.getExternalFilesDir("shots");
                if (shotsDir == null) {
                    shotsDir = new File("/sdcard/Android/data/" + appCtx.getPackageName() + "/files/shots");
                }
                if (!shotsDir.exists()) shotsDir.mkdirs();
                String ts = new SimpleDateFormat("yyyyMMdd_HHmmss_SSS", Locale.US).format(new Date());
                File outFile = new File(shotsDir, prefix + "_" + ts + ".png");
                int w = bmp.getWidth();
                int h = bmp.getHeight();
                try (FileOutputStream fos = new FileOutputStream(outFile);
                     java.io.BufferedOutputStream bos = new java.io.BufferedOutputStream(fos, 262144)) {
                    bmp.compress(Bitmap.CompressFormat.PNG, 100, bos);
                    bos.flush();
                    fos.flush();
                } finally {
                    bmp.recycle();
                }
                final String albumDesc = exportPngToSystemAlbum(appCtx, outFile, "StarHandXR_" + ts + ".png");
                final String target = !albumDesc.isEmpty() ? albumDesc : outFile.getAbsolutePath();
                final String msg = XrI18n.getScreenshotSavedToast(XrI18n.getLang(appCtx), w, h, target);
                new Handler(Looper.getMainLooper()).post(() ->
                        Toast.makeText(appCtx, msg, Toast.LENGTH_SHORT).show());
            } catch (Throwable t) {
                Log.e(TAG, "[Screenshot] Window bitmap save failed", t);
                try { bmp.recycle(); } catch (Throwable ignored) {}
                new Handler(Looper.getMainLooper()).post(() ->
                        Toast.makeText(appCtx, "⚠️ 截图保存失败: " + t.getMessage(), Toast.LENGTH_SHORT).show());
            }
        }, "StarHand-WinShot").start();
    }

    /**
     * Captures any live Window (WebView Touch Mode, WebView GlassesPresentation, or Unplugged Phone UI)
     * via hardware PixelCopy (with View Canvas fallback) and saves straight into System Photo Album.
     */
    public static void captureWindowToSystemAlbum(final Activity host, final Window preferredWindow, final View overlayToHideBriefly) {
        if (host == null) return;
        final Context appCtx = host.getApplicationContext() != null ? host.getApplicationContext() : host;
        final Window win = (preferredWindow != null) ? preferredWindow : host.getWindow();
        if (win == null || win.getDecorView() == null) return;

        final View decor = win.getDecorView();
        final int w = Math.max(2, decor.getWidth());
        final int h = Math.max(2, decor.getHeight());
        final Handler ui = new Handler(Looper.getMainLooper());

        final boolean hideOverlay = (overlayToHideBriefly != null && win == host.getWindow()
                && overlayToHideBriefly.getVisibility() == View.VISIBLE);
        if (hideOverlay) {
            overlayToHideBriefly.setVisibility(View.INVISIBLE);
        }

        Runnable doCapture = () -> {
            final Bitmap bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
            if (Build.VERSION.SDK_INT >= 26) {
                try {
                    PixelCopy.request(win, bmp, copyResult -> {
                        if (hideOverlay) {
                            overlayToHideBriefly.setVisibility(View.VISIBLE);
                        }
                        if (copyResult == PixelCopy.SUCCESS) {
                            dispatchLocalFeedback(appCtx, (8 << 8) | 30);
                            saveBitmapToShotsAndAlbumAsync(appCtx, bmp, "winshot");
                        } else {
                            try {
                                Canvas c = new Canvas(bmp);
                                decor.draw(c);
                                dispatchLocalFeedback(appCtx, (8 << 8) | 30);
                                saveBitmapToShotsAndAlbumAsync(appCtx, bmp, "viewshot");
                            } catch (Throwable t) {
                                bmp.recycle();
                                Toast.makeText(appCtx, "⚠️ 截图失败(code=" + copyResult + ")", Toast.LENGTH_SHORT).show();
                            }
                        }
                    }, ui);
                    return;
                } catch (Throwable ignored) {
                }
            }
            if (hideOverlay) {
                overlayToHideBriefly.setVisibility(View.VISIBLE);
            }
            try {
                Canvas c = new Canvas(bmp);
                decor.draw(c);
                dispatchLocalFeedback(appCtx, (8 << 8) | 30);
                saveBitmapToShotsAndAlbumAsync(appCtx, bmp, "viewshot");
            } catch (Throwable t) {
                bmp.recycle();
                Toast.makeText(appCtx, "⚠️ 截图失败: " + t.getMessage(), Toast.LENGTH_SHORT).show();
            }
        };

        if (hideOverlay) {
            decor.postDelayed(doCapture, 36L);
        } else {
            doCapture.run();
        }
    }

    public static void pollAndSaveScreenshotIfReady(final Context ctx, final ScreenshotSavedListener fallbackListener) {
        if (!sScreenshotPending || !sLoaded || ctx == null || sScreenshotSaving) return;
        final int[] dims = new int[2];
        final byte[] rgba;
        final ScreenshotSavedListener activeListener;
        synchronized (sScreenshotLock) {
            if (!sScreenshotPending || sScreenshotSaving) return;
            rgba = nativeConsumeScreenshotRgba(dims);
            if (rgba == null || dims[0] <= 0 || dims[1] <= 0) return;
            sScreenshotPending = false;
            sScreenshotSaving = true;
            activeListener = (sScreenshotListener != null) ? sScreenshotListener : fallbackListener;
            sScreenshotListener = null;
        }

        final int w = dims[0];
        final int h = dims[1];
        final Context appCtx = ctx.getApplicationContext();
        new Thread(() -> {
            try {
                File shotsDir = appCtx.getExternalFilesDir("shots");
                if (shotsDir == null) {
                    shotsDir = new File("/sdcard/Android/data/" + appCtx.getPackageName() + "/files/shots");
                }
                if (!shotsDir.exists()) {
                    shotsDir.mkdirs();
                }
                String ts = new SimpleDateFormat("yyyyMMdd_HHmmss_SSS", Locale.US).format(new Date());
                File tmpFile = new File(shotsDir, ".pending_" + ts + ".tmp");
                File outFile = new File(shotsDir, "shot_" + ts + ".png");

                Bitmap bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
                bmp.copyPixelsFromBuffer(ByteBuffer.wrap(rgba));
                FileOutputStream fos = null;
                java.io.BufferedOutputStream bos = null;
                boolean encodedOk = false;
                try {
                    fos = new FileOutputStream(tmpFile);
                    bos = new java.io.BufferedOutputStream(fos, 262144);
                    encodedOk = bmp.compress(Bitmap.CompressFormat.PNG, 100, bos);
                    bos.flush();
                    fos.flush();
                    fos.getFD().sync();
                } finally {
                    if (bos != null) {
                        try { bos.close(); } catch (Throwable ignored) {}
                    }
                    if (fos != null) {
                        try { fos.close(); } catch (Throwable ignored) {}
                    }
                    bmp.recycle();
                }
                if (!encodedOk) {
                    tmpFile.delete();
                    throw new java.io.IOException("Bitmap.compress(PNG) returned false");
                }

                // Verify PNG header + complete 12-byte IEND trailer AFTER stream is fully closed & synced
                long fileLen = tmpFile.length();
                boolean pngValid = false;
                if (fileLen >= 64L) {
                    try (java.io.RandomAccessFile raf = new java.io.RandomAccessFile(tmpFile, "r")) {
                        byte[] head8 = new byte[8];
                        raf.readFully(head8);
                        byte[] tail12 = new byte[12];
                        raf.seek(fileLen - 12L);
                        raf.readFully(tail12);
                        boolean sigOk = (head8[0] == (byte) 0x89 && head8[1] == 0x50 && head8[2] == 0x4E && head8[3] == 0x47
                                && head8[4] == 0x0D && head8[5] == 0x0A && head8[6] == 0x1A && head8[7] == 0x0A);
                        boolean iendOk = (tail12[0] == 0x00 && tail12[1] == 0x00 && tail12[2] == 0x00 && tail12[3] == 0x00
                                && tail12[4] == 0x49 && tail12[5] == 0x45 && tail12[6] == 0x4E && tail12[7] == 0x44
                                && tail12[8] == (byte) 0xAE && tail12[9] == 0x42 && tail12[10] == 0x60 && tail12[11] == (byte) 0x82);
                        pngValid = sigOk && iendOk;
                    }
                }
                if (!pngValid) {
                    tmpFile.delete();
                    throw new java.io.IOException("Incomplete PNG detected before rename (len=" + fileLen + ")");
                }
                if (outFile.exists()) {
                    outFile.delete();
                }
                if (!tmpFile.renameTo(outFile)) {
                    throw new java.io.IOException("Atomic rename failed: " + tmpFile + " -> " + outFile);
                }

                final String albumDesc = exportPngToSystemAlbum(appCtx, outFile, "StarHandXR_" + ts + ".png");
                final String savedPath = outFile.getAbsolutePath();
                final String displayTarget = !albumDesc.isEmpty() ? albumDesc : savedPath;
                Log.i(TAG, "[Screenshot] COMPLETE_PNG_READY path=" + savedPath + " album=" + albumDesc
                        + " (" + w + "x" + h + ", bytes=" + fileLen + ", IEND=OK)");
                new Handler(Looper.getMainLooper()).post(() -> {
                    if (activeListener != null) {
                        activeListener.onSaved(displayTarget, w, h);
                    } else {
                        Toast.makeText(appCtx,
                                XrI18n.getScreenshotSavedToast(XrI18n.getLang(appCtx), w, h, displayTarget),
                                Toast.LENGTH_SHORT).show();
                    }
                });
            } catch (Throwable t) {
                Log.e(TAG, "[Screenshot] Failed to save PNG", t);
            } finally {
                synchronized (sScreenshotLock) {
                    sScreenshotSaving = false;
                }
            }
        }, "StarHand-Screenshot").start();
    }

    // JNI Methods implemented in starhand_mr.cpp
    public static native void nativeSetNebulaStageDir(String dir);
    public static native void nativeSetNebulaLibDir(String dir);
    public static native void nativeSetServiceParams(String params);
    public static native void nativePrepareSession(String serviceParams);
    public static native boolean nativeTryStartSessionSync(Context context, String serviceParams);
    public static native void nativeOnSurfaceCreated(Context context, String serviceParams);
    public static native void nativeUploadTexture(int category, int index, Bitmap bitmap);
    public static native void nativeRenderStereoFrame(int width, int height);
    public static native void nativeTriggerAction(int actionId);
    public static native void nativeSelectBodyDelta(int delta);
    public static native void nativeAdjustOrbScale(float deltaScale);
    public static native void nativeSetRayGestureEnabled(boolean enabled);
    public static native void nativeSetHandVisMode(int mode);
    public static native void nativeOnSensorQuaternion(float qx, float qy, float qz, float qw);
    public static native void nativeOnTouchpad(int action, float normX, float normY, float dx, float dy);
    public static native int nativePollPendingEvent();
    public static native int nativePollMoonAudioCommand();
    public static native int nativeGetMoonAudioState();
    public static native int nativeGetSceneMode();
    public static native String nativeGetStatusText();
    public static native void nativeStopSession();
    public static native int nativeLoadGaussianSplatFile(String filePath);
    public static native int nativeGetLunarRenderMode();
    public static native String nativeGetSplatInfoText();
    public static native void nativeRequestScreenshot();
    public static native byte[] nativeConsumeScreenshotRgba(int[] outWidthHeight);
    public static native int nativePollLaunchVideoCommand();
    public static native void nativeUpdateLaunchVideoState(boolean playing, boolean completed, float posSec, float[] stMatrix);
    public static native void nativeSetExternalGlassesConnected(boolean connected);
    public static native void nativeSetStereoDisplayMode(int mode);
    public static native void nativeAbortNrsdkForX1Chip();
    public static native void nativeOnGamepadAxes(float lx, float ly, float rx, float ry, float lt, float rt);
    public static native void nativeComputeSpatialAudioGainPan(float wx, float wy, float wz, float[] outLeftRightGain);
    public static native String nativeGetDiagnosticSummary();
    public static native void nativeSetPerfLiteMode(boolean enabled);

    // ========================================================================
    // Ultra-High-Res 3D Info Cards, Spatial Buttons, Planet Textures & Toggle UI
    // ========================================================================
    private static final String[][] BODY_INFO = new String[][]{
        {"太阳 · SUN", "恒星核心 | 表面 5500°C | 占太阳系质量 99.86%", "2K真实光球米粒纹理 · 握拳引力聚拢星系 · 食指挥动发射引力彗星"},
        {"水星 · MERCURY", "铁核岩质行星 | 公转 88 天 | 昼夜温差 600°C", "密集撞击盆地地貌 · 隔空指向捏合或挥手即可锁定"},
        {"金星 · VENUS", "浓密硫酸云层 | 公转 225 天 | 温室表面 465°C", "自转方向相反（太阳西升东落） · 双手捏合可无级放大金黄云带"},
        {"地球 · EARTH", "蔚蓝生命家园 | 4K真实海陆地貌 | 昼夜云层与城市星火", "太平洋与亚洲大陆4K纹理 · 指向捏合可锁定并开启行星环绕特写"},
        {"火星 · MARS", "赤铁峡谷行星 | 公转 687 天 | 太阳系最高火山", "奥林帕斯山与水手号大峡谷4K纹理 · 指向捏合可锁定并开启微距观察"},
        {"木星 · JUPITER", "气态巨行星之王 | 公转 11.86 年 | 质量为地球 318 倍", "高速氨云条带与大红斑超级风暴 · 高速自转巨行星"},
        {"土星 · SATURN", "黄金光环巨星 | 公转 29.46 年 | 真实多层冰晶环", "双手扭转可倾斜星系平面，近距离欣赏真实半透明多层冰晶光环"},
        {"天王星 · URANUS", "青蓝冰巨星 | 公转 84 年 | 自转轴倾角高达 97.8°", "横躺公转的青蓝甲烷冰巨星 · 中指+拇指捏合可切换公转倍速"},
        {"海王星 · NEPTUNE", "深蓝风暴冰巨星 | 公转 164.8 年 | 风速达 2100km/h", "深邃宝石蓝风暴云带 · 太阳系最强超音速风暴"},
        {"冥王星 · PLUTO", "柯伊伯带矮行星 | 公转 248 年 | 氮冰与甲烷冰封平原", "遥远寒冷的柯伊伯带冰封世界 · 握拳引力坍缩可将行星聚拢掌心"},
        {"月球 · 静海松软月壤", "默认省电模式月表 | 仰望2400星与银河 · 4K地球与真阳", "躺看星空沉浸设计 · 可随时切换【⚡初始省电】与【🌕松软高精】"}
    };

    private static final String[] BUTTON_LABELS = new String[]{
        "收拢/展开",
        "耀斑爆发",
        "九星连珠",
        "行星特写",
        "流星风暴",
        "暂停/继续",
        "变速巡航",
        "重置眼前",
        "🚪返回AR",
        "🪐 详细",
        "🌕 月球",
        "🌌 返回星系",
        "⚡ 初始省电",
        "🌕 松软高精",
        "🌍 地球",
        "🗼 东京"
    };

    private static final String[] GESTURE_BANNERS = new String[]{
        "🖐 4K超清全手势模式 · 下1/4视野防误触静息区已开启（躺看放胸口不误触）",
        "🎯 隔空指向已锁定 · 拇指+食指捏合即可点选星球/按钮或拖拽旋转",
        "🤏 近距捏合抓取 · 正在将 3D 太阳系自由移动摆放至视野空中",
        "↻ 远距捏合拖拽 · 360° 自由旋转与俯仰太阳系立体视角",
        "🤏🤏 双手捏合操控 · 拉开无级缩放大小 + 双手扭转旋转星系",
        "✊ 握拳手势识别 · 万有引力坍缩！行星正在向掌心聚拢",
        "🖐 张开手掌识别 · 万有引力解除，完整太阳系已展开！",
        "✌️ V字剪刀手识别 · 启动【九星连珠 · 行星天象对齐】！",
        "👋 隔空挥手切换 · 已顺滑切换锁定目标星球！",
        "☝️ 食指星尘微粒 · 挥指发射真实引力彗星进入太阳系！",
        "🔍 行星环绕特写 · 已放大锁定当前星球进行 4K 微距观察！",
        "👌 中指+拇指捏合 · 已切换宇宙时间公转倍速！",
        "👍 竖大拇指识别 · 已按当前躺姿/坐姿视线重新召唤归中！",
        "⌚ 左手掌心菜单已展开 · 用右手食指轻触掌上快捷按钮！",
        "🌕 已降临静海月表（默认省电清凉模式） · 躺下即可仰望银河与4K地球",
        "🌕 已切换至 67万面静海松软高精月表 · 天鹅绒级细腻粉尘质感已开启！",
        "⚡ 已切换至 最初轻量省电月表 · 4万面低功耗清凉省电模式已开启！",
        "🪐 星球详细模式 · 左右滑动选星（停1秒变大）· 伸手像地球仪一样拨转星球",
        "🚀 飞船发射座舱就绪 · 请依次按下3枚起飞前检查按钮，全绿确认后即刻同步点火！",
        "🗼 东京夜景 6DoF 立体沙盘 · 伸出裸手可直接穿过摩天大楼与东京塔！"
    };

    // Cosmic XR-Style Frameless Sci-Fi Typography Data for all 11 Celestial Bodies:
    // {codeTag, zhName, enName, line1, line2, diamVal, diamUnit, massVal, massUnit, orbVal, orbUnit, dayVal, tempUnit}
    private static final String[][] SCIFI_PLANET_DATA = new String[][]{
        {"SOL-00  //  G2V MAIN-SEQUENCE STAR", "太阳", "SUN",
         "太阳系的引力与能量之源，核心每秒聚变六亿吨氢，",
         "沸腾的磁化等离子日冕照亮八大行星与无垠星海。",
         "1,392,700", "km", "1.99×10³⁰", "kg", "2.3 亿", "年绕银心", "25.4", "天 · 5500°C"},
        {"SOL-01  //  TERRESTRIAL PLANET", "水星", "MERCURY",
         "距离太阳最近的铁核岩质世界，几乎没有大气层遮蔽，",
         "向阳面酷热如熔金、背阳面极寒冰封，遍布古老撞击盆地。",
         "4,879", "km", "3.30×10²³", "kg", "87.97", "天", "58.6", "天 · 167°C"},
        {"SOL-02  //  TERRESTRIAL PLANET", "金星", "VENUS",
         "被浓密硫酸云海笼罩的超级温室行星，自东向西逆向自转，",
         "璀璨金黄云带之下隐藏着火山密布的炽热玄武岩高原。",
         "12,104", "km", "4.87×10²⁴", "kg", "224.7", "天", "243", "天 · 464°C"},
        {"SOL-03  //  HABITABLE OCEAN WORLD", "地球", "EARTH",
         "目前已知唯一孕育生命的蔚蓝绿洲，液态海洋、活跃大陆板块",
         "与全球磁场共同守护着生机盎然的多样生态圈。",
         "12,742", "km", "5.97×10²⁴", "kg", "365.25", "天", "24", "小时 · 15°C"},
        {"SOL-04  //  TERRESTRIAL PLANET", "火星", "MARS",
         "遍布氧化铁赤红沙丘的寒冷荒漠行星，拥有太阳系最高的",
         "奥林帕斯盾状火山与横贯赤道四千公里的水手号大峡谷。",
         "6,779", "km", "6.42×10²³", "kg", "687.0", "天", "24.6", "小时 · -63°C"},
        {"SOL-05  //  JOVIAN GAS GIANT", "木星", "JUPITER",
         "体积与质量冠绝太阳系的氢氦气态巨王，超音速氨云条带",
         "昼夜翻涌，巨大的大红斑反气旋风暴已持续呼啸数百年。",
         "139,820", "km", "1.90×10²⁷", "kg", "11.86", "年", "9.93", "小时 · -110°C"},
        {"SOL-06  //  RINGED GAS GIANT", "土星", "SATURN",
         "环绕着壮丽多层冰晶光环的气态巨星，平均密度低于液态水，",
         "宽达数万公里的卡西尼环缝与冰晶环带折射出柔和金辉。",
         "116,460", "km", "5.68×10²⁶", "kg", "29.46", "年", "10.7", "小时 · -140°C"},
        {"SOL-07  //  ICE GIANT", "天王星", "URANUS",
         "自转轴倾角高达 97.8°、近乎横躺着公转的神秘冰巨星，",
         "高层甲烷冰晶薄雾吸收红光，赋予它静谧冷冽的青蓝色泽。",
         "50,724", "km", "8.68×10²⁵", "kg", "84.01", "年", "17.2", "小时 · -195°C"},
        {"SOL-08  //  SUPERSONIC ICE GIANT", "海王星", "NEPTUNE",
         "太阳系最外侧的深蓝风暴冰巨星，大气中呼啸着时速逾两千公里的",
         "超音速狂风，宝石蓝云海之上飘浮着洁白的高空甲烷卷云。",
         "49,244", "km", "1.02×10²⁶", "kg", "164.8", "年", "16.1", "小时 · -201°C"},
        {"SOL-09  //  KUIPER BELT DWARF PLANET", "冥王星", "PLUTO",
         "游弋于柯伊伯带深处的冰封矮行星，稀薄蓝色大气层之下",
         "舒展着心形的斯普特尼克氮冰平原与高耸的水冰山脉。",
         "2,377", "km", "1.31×10²²", "kg", "248.0", "年", "6.39", "天 · -229°C"},
        {"SOL-03M  //  TIDALLY LOCKED SATELLITE", "月球", "MOON",
         "与地球潮汐锁定的天然岩质卫星，暗色玄武岩静海平原与明亮",
         "高地环形山忠实铭刻了太阳系四十亿年的撞击演化史。",
         "3,474", "km", "7.35×10²²", "kg", "27.32", "天绕地", "27.3", "天 · -23°C"}
    };

    private static final String[] WRIST_LABELS = new String[]{
        "🔍特写",
        "☄️流星",
        "⏩变速",
        "🎯归中"
    };

    private static final String[] PLANET_ASSET_FILES = new String[]{
        "planets/sun.jpg",         // 0: Sun (2K)
        "planets/mercury.jpg",     // 1: Mercury (2K)
        "planets/venus.jpg",       // 2: Venus (2K)
        "planets/earth_day.jpg",   // 3: Earth Day Blue Marble (4K 4096x2048)
        "planets/mars.jpg",        // 4: Mars Viking/MGS (4K 4096x2048)
        "planets/jupiter.jpg",     // 5: Jupiter (2K)
        "planets/saturn.jpg",      // 6: Saturn (2K)
        "planets/uranus.jpg",      // 7: Uranus (2K)
        "planets/neptune.jpg",     // 8: Neptune (2K)
        "planets/pluto.jpg",       // 9: Pluto (2K)
        "planets/moon.jpg",        // 10: Moon LRO (4K 4096x2048)
        "planets/earth_aux.jpg",   // 11: Earth Aux (2K: R=OceanSpec, G=NightLights, B=Clouds)
        "planets/saturn_ring.png"  // 12: Saturn Ring Radial Strip (RGBA)
    };

    public static void generateAndUploadTextures() {
        StarHandGlassActivity glass = StarHandGlassActivity.getActiveInstance();
        Context ctx = (glass != null) ? glass : sActiveSessionCtxRef.get();
        generateAndUploadTextures(ctx);
    }

    /**
     * Hot-reloads all localized 3D Spatial Hologram UI textures (Categories 0,1,2,3,5,6,7,8)
     * in <50ms on the OpenGL thread without re-decoding heavy planetary or scene textures!
     */
    public static void reloadLocalizedUiTextures(Context ctx) {
        if (!sLoaded) return;
        final int lang = XrI18n.getLang(ctx);
        final String[][] bodyInfo = XrI18n.getBodyInfoCards(lang);
        final String[] buttonLabels = XrI18n.getSpatialButtonLabels(lang);
        final String[] gestureBanners = XrI18n.getGestureBanners(lang);
        final String[] wristLabels = XrI18n.getWristLabels(lang);
        final String[][] scifiData = XrI18n.getSciFiPlanetData(lang);
        final String[] scifiFields = XrI18n.getSciFiPanelFieldLabels(lang);
        final String[][] chkDefs = XrI18n.getLaunchChecklistDefs(lang);

        // 0. 11 Ultra-Crisp 2x Supersampled Planet & Moon Info Cards (1024x352)
        for (int i = 0; i < bodyInfo.length; i++) {
            Bitmap bmp = createInfoCardBitmap(bodyInfo[i][0], bodyInfo[i][1], bodyInfo[i][2]);
            nativeUploadTexture(0, i, bmp);
            bmp.recycle();
        }
        // 1. 16 Spatial Action & Planetary Destination Buttons (512x224)
        for (int b = 0; b < buttonLabels.length; b++) {
            Bitmap bmp = createButtonBitmap(buttonLabels[b], b);
            nativeUploadTexture(1, b, bmp);
            bmp.recycle();
        }
        // 2. 20 Live 3D Gesture & Planet Lock Banners (1408x160)
        for (int g = 0; g < gestureBanners.length; g++) {
            Bitmap bmp = createGestureBannerBitmap(gestureBanners[g], g);
            nativeUploadTexture(2, g, bmp);
            bmp.recycle();
        }
        // 3. 4 Left-Wrist Holographic Menu Pills (448x192)
        for (int w = 0; w < wristLabels.length; w++) {
            Bitmap bmp = createWristMenuBitmap(wristLabels[w], w);
            nativeUploadTexture(3, w, bmp);
            bmp.recycle();
        }
        // 5. 2 Small Immersive Triangle Toggle Gems (0 = Collapsed ▼, 1 = Expanded ▲)
        for (int t = 0; t < 2; t++) {
            Bitmap tbmp = createToggleTriBitmap(t == 1);
            nativeUploadTexture(5, t, tbmp);
            tbmp.recycle();
        }
        // 6. 11 Frameless Cosmic XR-Style Sci-Fi Typography Panels (1152x864, pure #000000 transparent space!)
        for (int s = 0; s < scifiData.length; s++) {
            Bitmap sbmp = createSciFiPlanetPanelBitmap(scifiData[s], scifiFields, s);
            nativeUploadTexture(6, s, sbmp);
            sbmp.recycle();
        }
        // 7. 11 Minimal Sci-Fi Carousel Planet Nameplates (640x160)
        for (int s = 0; s < scifiData.length; s++) {
            Bitmap cbmp = createCarouselLabelBitmap(scifiData[s], scifiFields[5], s);
            nativeUploadTexture(7, s, cbmp);
            cbmp.recycle();
        }
        // 8. Earth Launch Pre-Flight Checklist Buttons [0..5], Right-Glass Standby HUD [6] & Header [7..10]
        for (int k = 0; k < 3; k++) {
            Bitmap bUnchecked = createLaunchCheckButtonBitmap(chkDefs[k][0], chkDefs[k][1], chkDefs[k][2], false, k);
            nativeUploadTexture(8, k, bUnchecked);
            bUnchecked.recycle();

            Bitmap bChecked = createLaunchCheckButtonBitmap(chkDefs[k][0], chkDefs[k][3], chkDefs[k][4], true, k);
            nativeUploadTexture(8, k + 3, bChecked);
            bChecked.recycle();
        }
        Bitmap standbyGlass = createRightGlassStandbyBitmap(lang);
        nativeUploadTexture(8, 6, standbyGlass);
        standbyGlass.recycle();

        for (int cnt = 0; cnt <= 3; cnt++) {
            Bitmap hdrBmp = createLaunchCheckHeaderBitmap(lang, cnt);
            nativeUploadTexture(8, 7 + cnt, hdrBmp);
            hdrBmp.recycle();
        }
    }

    public static void generateAndUploadTextures(Context ctx) {
        if (!sLoaded) return;
        reloadLocalizedUiTextures(ctx);
        // 4. 13 Real 4K/2K NASA Equirectangular Planetary & Ring Textures (OOM-safe bounded decode + C++ 256-row strip upload)
        if (ctx != null) {
            sTextureAssetCtxRef = new WeakReference<>(ctx.getApplicationContext() != null ? ctx.getApplicationContext() : ctx);
            final boolean perfLite = XrDeviceCompat.shouldEnablePerfLiteMode(ctx);
            for (int p = 0; p < PLANET_ASSET_FILES.length; p++) {
                // Always keep Moon LRO (10) & Earth Day Blue Marble (3) at full 4096 crispness!
                final int planetCap = (perfLite && p != 3 && p != 10) ? 2048 : 4096;
                Bitmap pbmp = decodeAssetBitmapSafe(ctx, PLANET_ASSET_FILES[p], planetCap);
                if (pbmp != null) {
                    nativeUploadTexture(4, p, pbmp);
                    Log.i(TAG, "Uploaded HD planet texture [" + p + "] " + PLANET_ASSET_FILES[p]
                            + " (" + pbmp.getWidth() + "x" + pbmp.getHeight() + ", perfLite=" + perfLite + ")");
                    pbmp.recycle();
                }
            }
        }
        // Note: Heavy scene-exclusive textures — Category 9 (Earth Launch 2K PBR x3) and
        // Category 10 (Tokyo Night 4K 4096x4096 Atlas = 64MB RGBA) — are loaded ON-DEMAND via
        // ensureSceneHeavyTexturesOnGlThread(sceneId) when entering those scenes to prevent startup OOM!
    }

    private static volatile WeakReference<Context> sTextureAssetCtxRef = new WeakReference<>(null);

    private static Bitmap decodeAssetBitmapSafe(Context ctx, String assetPath, int maxDimCap) {
        if (ctx == null || assetPath == null) return null;
        int sampleSize = 1;
        try {
            BitmapFactory.Options bounds = new BitmapFactory.Options();
            bounds.inJustDecodeBounds = true;
            try (InputStream bis = ctx.getAssets().open(assetPath)) {
                BitmapFactory.decodeStream(bis, null, bounds);
            }
            int w = bounds.outWidth;
            int h = bounds.outHeight;
            int effectiveMax = maxDimCap;
            try {
                android.app.ActivityManager am = (android.app.ActivityManager) ctx.getSystemService(Context.ACTIVITY_SERVICE);
                if (am != null) {
                    android.app.ActivityManager.MemoryInfo mi = new android.app.ActivityManager.MemoryInfo();
                    am.getMemoryInfo(mi);
                    if (mi.lowMemory || mi.availMem < 320L * 1024L * 1024L) {
                        effectiveMax = Math.min(effectiveMax, 2048);
                    }
                }
            } catch (Throwable ignored) {}
            while ((w / sampleSize) > effectiveMax || (h / sampleSize) > effectiveMax) {
                sampleSize *= 2;
            }
        } catch (Throwable ignored) {}

        for (int retry = 0; retry < 3; retry++) {
            try (InputStream is = ctx.getAssets().open(assetPath)) {
                BitmapFactory.Options opts = new BitmapFactory.Options();
                opts.inScaled = false;
                opts.inSampleSize = sampleSize;
                opts.inPreferredConfig = Bitmap.Config.ARGB_8888;
                Bitmap bmp = BitmapFactory.decodeStream(is, null, opts);
                if (bmp != null && bmp.getConfig() != Bitmap.Config.ARGB_8888) {
                    Bitmap conv = bmp.copy(Bitmap.Config.ARGB_8888, false);
                    bmp.recycle();
                    bmp = conv;
                }
                return bmp;
            } catch (OutOfMemoryError oom) {
                sampleSize *= 2;
                System.gc();
                Log.w(TAG, "[OOM-Guard] Retrying decode of " + assetPath + " with inSampleSize=" + sampleSize);
            } catch (Throwable t) {
                Log.w(TAG, "Asset texture load notice (" + assetPath + "): " + t.getMessage());
                break;
            }
        }
        return null;
    }

    /**
     * Invoked automatically from C++ nativeRenderStereoFrame on the GL thread ONLY when the user
     * enters SCENE_EARTH_LAUNCH (3) or SCENE_TOKYO_NIGHT (4).
     */
    public static void ensureSceneHeavyTexturesOnGlThread(int sceneId) {
        if (!sLoaded) return;
        StarHandGlassActivity glass = StarHandGlassActivity.getActiveInstance();
        Context ctx = (glass != null) ? glass : sTextureAssetCtxRef.get();
        if (ctx == null) ctx = sActiveSessionCtxRef.get();
        if (ctx == null) return;

        if (sceneId == 3) {
            final int cockpitCap = XrDeviceCompat.IS_BEAM_PRO_SMOOTH_BUILD ? 1024 : 2048;
            String[] cockpitTexFiles = new String[]{
                    "earth_launch/cockpit_base.jpg",
                    "earth_launch/cockpit_mr.jpg",
                    "earth_launch/cockpit_emissive.jpg"
            };
            for (int ci = 0; ci < cockpitTexFiles.length; ci++) {
                Bitmap cbmp = decodeAssetBitmapSafe(ctx, cockpitTexFiles[ci], cockpitCap);
                if (cbmp != null) {
                    nativeUploadTexture(9, ci, cbmp);
                    Log.i(TAG, "[OnDemandTex] Uploaded cockpit PBR [" + ci + "] " + cockpitTexFiles[ci]
                            + " (" + cbmp.getWidth() + "x" + cbmp.getHeight() + ")");
                    cbmp.recycle();
                }
            }
        } else if (sceneId == 4) {
            final int tokyoCap = XrDeviceCompat.shouldEnablePerfLiteMode(ctx) ? 2048 : 4096;
            Bitmap tbmp = decodeAssetBitmapSafe(ctx, "tokyo_night/tokyo_atlas.jpg", tokyoCap);
            if (tbmp != null) {
                nativeUploadTexture(10, 0, tbmp);
                Log.i(TAG, "[OnDemandTex] Uploaded Tokyo Night atlas (" + tbmp.getWidth() + "x" + tbmp.getHeight() + ")");
                tbmp.recycle();
            }
        }
    }

    private static void fitTextSize(Paint p, String text, float baseSize, float maxWidth) {
        p.setTextSize(baseSize);
        if (text == null || text.isEmpty() || maxWidth <= 0f) return;
        float w = p.measureText(text);
        if (w > maxWidth && w > 1f) {
            p.setTextSize(Math.max(16f, baseSize * (maxWidth / w)));
        }
    }

    private static Bitmap createLaunchCheckButtonBitmap(String code, String mainTitle, String subStatus,
                                                        boolean confirmed, int slotIdx) {
        final int w = 640, h = 236;
        Bitmap bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(bmp);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);

        RectF outer = new RectF(10f, 10f, w - 10f, h - 10f);
        int bgTop = confirmed ? Color.argb(238, 12, 58, 44) : Color.argb(236, 46, 30, 16);
        int bgBot = confirmed ? Color.argb(238, 8, 30, 26)  : Color.argb(236, 24, 18, 14);
        int accent = confirmed ? Color.rgb(72, 252, 172)
                : (slotIdx == 2 ? Color.rgb(255, 138, 84) : Color.rgb(255, 198, 82));

        p.setShader(new LinearGradient(0, 0, 0, h, bgTop, bgBot, Shader.TileMode.CLAMP));
        c.drawRoundRect(outer, 34f, 34f, p);
        p.setShader(null);

        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(confirmed ? 6.2f : 5.2f);
        p.setColor(accent);
        c.drawRoundRect(outer, 34f, 34f, p);

        // Left glowing LED indicator bar
        p.setStyle(Paint.Style.FILL);
        p.setColor(accent);
        c.drawRoundRect(new RectF(28f, 34f, 44f, h - 34f), 8f, 8f, p);

        // Top micro-code
        p.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
        p.setLetterSpacing(0.10f);
        fitTextSize(p, code, 24f, w - 92f);
        p.setColor(accent);
        c.drawText(code, 64f, 54f, p);
        p.setLetterSpacing(0f);

        // Main button action text
        p.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        fitTextSize(p, mainTitle, 54f, w - 92f);
        p.setColor(Color.rgb(252, 254, 255));
        c.drawText(mainTitle, 64f, 132f, p);

        // Bottom status strip
        p.setTypeface(Typeface.create("sans-serif", Typeface.BOLD));
        fitTextSize(p, subStatus, 29f, w - 92f);
        p.setColor(confirmed ? Color.rgb(156, 255, 212) : Color.rgb(255, 218, 146));
        c.drawText(subStatus, 64f, 190f, p);
        return bmp;
    }

    private static Bitmap createLaunchCheckHeaderBitmap(int lang, int doneCount) {
        final int w = 1152, h = 160;
        Bitmap bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(bmp);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);

        RectF r = new RectF(8f, 8f, w - 8f, h - 8f);
        boolean allGo = (doneCount >= 3);
        p.setShader(new LinearGradient(0, 0, w, 0,
                allGo ? Color.argb(232, 10, 56, 44) : Color.argb(228, 22, 30, 46),
                allGo ? Color.argb(232, 12, 38, 52) : Color.argb(228, 16, 22, 34),
                Shader.TileMode.CLAMP));
        c.drawRoundRect(r, 42f, 42f, p);
        p.setShader(null);

        int accent = allGo ? Color.rgb(84, 255, 182) : Color.rgb(106, 218, 255);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(4.5f);
        p.setColor(accent);
        c.drawRoundRect(r, 42f, 42f, p);

        String[] hdr = XrI18n.getLaunchHeaderStrings(lang, doneCount);

        p.setStyle(Paint.Style.FILL);
        p.setTextAlign(Paint.Align.CENTER);
        p.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        fitTextSize(p, hdr[0], 35f, w - 72f);
        p.setColor(Color.rgb(250, 253, 255));
        c.drawText(hdr[0], w * 0.5f, 72f, p);

        p.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.NORMAL));
        fitTextSize(p, hdr[1], 24f, w - 72f);
        p.setColor(accent);
        c.drawText(hdr[1], w * 0.5f, 122f, p);
        return bmp;
    }

    private static Bitmap createRightGlassStandbyBitmap(int lang) {
        final int w = 1280, h = 720;
        Bitmap bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(bmp);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);

        RectF frame = new RectF(10f, 10f, w - 10f, h - 10f);
        p.setShader(new LinearGradient(0, 0, w, h,
                Color.argb(218, 14, 32, 52),
                Color.argb(218, 10, 22, 38),
                Shader.TileMode.CLAMP));
        c.drawRoundRect(frame, 24f, 24f, p);
        p.setShader(null);

        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(4.5f);
        p.setColor(Color.argb(235, 92, 224, 255));
        c.drawRoundRect(frame, 24f, 24f, p);

        p.setStrokeWidth(1.8f);
        p.setColor(Color.argb(60, 110, 220, 255));
        c.drawLine(48f, 116f, w - 48f, 116f, p);
        c.drawLine(48f, h - 112f, w - 48f, h - 112f, p);

        String[] stb = XrI18n.getRightGlassStandbyStrings(lang);

        p.setStyle(Paint.Style.FILL);
        p.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
        p.setTextSize(32f);
        p.setColor(Color.rgb(104, 232, 255));
        c.drawText("PAD-03 OPTICAL FEED  //  PANORAMIC RIGHT CANOPY HUD", 56f, 82f, p);

        p.setTextAlign(Paint.Align.RIGHT);
        p.setColor(Color.rgb(255, 198, 86));
        c.drawText(stb[0], w - 56f, 82f, p);

        p.setTextAlign(Paint.Align.CENTER);
        p.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        fitTextSize(p, stb[1], 72f, w - 120f);
        p.setColor(Color.rgb(248, 253, 255));
        c.drawText(stb[1], w * 0.5f, 300f, p);

        p.setTypeface(Typeface.create("sans-serif", Typeface.NORMAL));
        fitTextSize(p, stb[2], 42f, w - 120f);
        p.setColor(Color.rgb(176, 228, 252));
        c.drawText(stb[2], w * 0.5f, 405f, p);

        p.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        fitTextSize(p, stb[3], 44f, w - 110f);
        p.setColor(Color.rgb(255, 220, 128));
        c.drawText(stb[3], w * 0.5f, 495f, p);

        p.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.NORMAL));
        p.setTextSize(30f);
        p.setColor(Color.argb(215, 134, 214, 248));
        c.drawText("ALL 3 INTERLOCKS CONFIRMED -> AUTO-START LIVE LAUNCH FEED & IGNITION", w * 0.5f, h - 48f, p);
        return bmp;
    }

    private static Bitmap createSciFiPlanetPanelBitmap(String[] d, String[] fields, int bodyIdx) {
        final int w = 1152, h = 864;
        Bitmap bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(bmp);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);

        // Planet-themed subtle sci-fi HUD accent color
        int accentCol;
        if (bodyIdx == 0)      accentCol = Color.rgb(255, 200, 96);   // Sun warm gold
        else if (bodyIdx == 3) accentCol = Color.rgb(110, 224, 255);  // Earth cyan-azure
        else if (bodyIdx == 4) accentCol = Color.rgb(255, 148, 98);   // Mars terracotta-amber
        else if (bodyIdx == 5 || bodyIdx == 6) accentCol = Color.rgb(245, 210, 145); // Jovian champagne
        else if (bodyIdx == 7 || bodyIdx == 8) accentCol = Color.rgb(122, 238, 255); // Ice giant cyan
        else                   accentCol = Color.rgb(198, 222, 245);  // Lunar/rocky silver-ice

        final float leftX = 36f;
        final float rightX = w - 36f;
        final float midX = 584f;
        final float contentW = rightX - leftX;

        // 1. Top Sci-Fi Classification Micro-Header + Glowing Square Pip
        p.setStyle(Paint.Style.FILL);
        p.setColor(accentCol);
        c.drawRect(leftX, 42f, leftX + 12f, 54f, p);

        p.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
        p.setTextSize(26f);
        p.setLetterSpacing(0.14f);
        p.setColor(accentCol);
        c.drawText(d[0], leftX + 26f, 57f, p);
        p.setLetterSpacing(0f);

        // Top precision gradient hairline
        Paint lineP = new Paint(Paint.ANTI_ALIAS_FLAG);
        lineP.setStyle(Paint.Style.STROKE);
        lineP.setStrokeWidth(2.0f);
        lineP.setShader(new LinearGradient(leftX, 74f, rightX, 74f,
                new int[]{accentCol, Color.argb(95, 150, 215, 255), Color.argb(0, 120, 200, 255)},
                new float[]{0.0f, 0.55f, 1.0f}, Shader.TileMode.CLAMP));
        c.drawLine(leftX, 74f, rightX, 74f, lineP);
        lineP.setShader(null);

        // 2. Large Hero Planet Title (Frameless, crisp white + tracked subtitle)
        p.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        fitTextSize(p, d[1], 92f, contentW * 0.68f);
        p.setColor(Color.rgb(250, 253, 255));
        c.drawText(d[1], leftX, 182f, p);
        float zhW = p.measureText(d[1]);

        if (!d[1].equalsIgnoreCase(d[2])) {
            p.setTypeface(Typeface.create("sans-serif-light", Typeface.NORMAL));
            p.setLetterSpacing(0.10f);
            fitTextSize(p, d[2], 50f, Math.max(140f, rightX - (leftX + zhW + 28f)));
            p.setColor(Color.argb(225, 168, 216, 248));
            c.drawText(d[2], leftX + zhW + 28f, 178f, p);
            p.setLetterSpacing(0f);
        }

        // 3. Concise 2-Line Sci-Fi Narrative
        p.setTypeface(Typeface.create("sans-serif", Typeface.NORMAL));
        p.setColor(Color.argb(238, 224, 236, 248));
        fitTextSize(p, d[3], 35f, contentW);
        c.drawText(d[3], leftX, 256f, p);
        fitTextSize(p, d[4], 35f, contentW);
        c.drawText(d[4], leftX, 310f, p);

        // 4. 2x2 Futuristic Telemetry Readout Matrix
        drawSciFiHairlineWithTicks(c, leftX, rightX, midX, 362f, accentCol);

        drawTelemetryCell(c, leftX, 418f, fields[0], d[5],  d[6],  accentCol, midX - leftX - 42f);
        drawTelemetryCell(c, midX,  418f, fields[1], d[7],  d[8],  accentCol, rightX - midX - 10f);

        drawSciFiHairlineWithTicks(c, leftX, rightX, midX, 566f, accentCol);

        drawTelemetryCell(c, leftX, 622f, fields[2], d[9],  d[10], accentCol, midX - leftX - 42f);
        drawTelemetryCell(c, midX,  622f, fields[3], d[11], d[12], accentCol, rightX - midX - 10f);

        drawSciFiHairlineWithTicks(c, leftX, rightX, midX, 770f, accentCol);

        // Subtle vertical divider ticks in center column
        lineP.setColor(Color.argb(68, 160, 220, 255));
        lineP.setStrokeWidth(1.6f);
        c.drawLine(midX - 28f, 386f, midX - 28f, 542f, lineP);
        c.drawLine(midX - 28f, 590f, midX - 28f, 746f, lineP);

        // Bottom minimalist interaction prompt
        p.setTypeface(Typeface.create("sans-serif", Typeface.NORMAL));
        p.setLetterSpacing(0.03f);
        fitTextSize(p, fields[4], 26f, contentW);
        p.setColor(Color.argb(195, 148, 206, 238));
        c.drawText(fields[4], leftX, 818f, p);
        p.setLetterSpacing(0f);

        return bmp;
    }

    private static void drawSciFiHairlineWithTicks(Canvas c, float x0, float x1, float xm, float y, int accentCol) {
        Paint lp = new Paint(Paint.ANTI_ALIAS_FLAG);
        lp.setStyle(Paint.Style.STROKE);
        lp.setStrokeWidth(1.6f);
        lp.setColor(Color.argb(72, 165, 220, 255));
        c.drawLine(x0, y, x1, y, lp);

        // Crisp sci-fi HUD corner & midpoint tick marks
        lp.setStrokeWidth(2.6f);
        lp.setColor(accentCol);
        c.drawLine(x0, y, x0 + 18f, y, lp);
        c.drawLine(x0, y - 5f, x0, y + 5f, lp);
        c.drawLine(xm - 28f, y - 5f, xm - 28f, y + 5f, lp);
    }

    private static void drawTelemetryCell(Canvas c, float x, float labelY,
                                          String label, String bigVal, String unit, int accentCol, float cellW) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        p.setStyle(Paint.Style.FILL);
        p.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        p.setLetterSpacing(0.05f);
        fitTextSize(p, label, 25f, cellW);
        p.setColor(Color.argb(210, 150, 204, 235));
        c.drawText(label, x, labelY, p);
        p.setLetterSpacing(0f);

        p.setTypeface(Typeface.create("sans-serif-light", Typeface.NORMAL));
        fitTextSize(p, bigVal, bigVal.length() >= 8 ? 62f : 72f, cellW * 0.72f);
        p.setColor(Color.rgb(252, 254, 255));
        float valY = labelY + 96f;
        c.drawText(bigVal, x, valY, p);
        float vw = p.measureText(bigVal);

        p.setTypeface(Typeface.create("sans-serif", Typeface.NORMAL));
        fitTextSize(p, unit, 31f, Math.max(80f, cellW - vw - 14f));
        p.setColor(accentCol);
        c.drawText(unit, x + vw + 12f, valY - 4f, p);
    }

    private static Bitmap createCarouselLabelBitmap(String[] d, String swipeHint, int bodyIdx) {
        final int w = 640, h = 160;
        Bitmap bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(bmp);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);

        float cx = w * 0.5f;
        String head = d[1].equalsIgnoreCase(d[2]) ? d[1] : (d[1] + "  " + d[2]);
        p.setStyle(Paint.Style.FILL);
        p.setTextAlign(Paint.Align.CENTER);
        p.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        fitTextSize(p, head, 54f, w - 48f);
        p.setColor(Color.rgb(248, 252, 255));
        c.drawText(head, cx, 72f, p);

        p.setTypeface(Typeface.create("sans-serif", Typeface.NORMAL));
        p.setLetterSpacing(0.05f);
        fitTextSize(p, swipeHint, 28f, w - 40f);
        p.setColor(Color.argb(210, 132, 216, 255));
        c.drawText(swipeHint, cx, 124f, p);
        p.setLetterSpacing(0f);

        // Subtle glowing cyan underline bar
        Paint lp = new Paint(Paint.ANTI_ALIAS_FLAG);
        lp.setStrokeWidth(3.0f);
        lp.setShader(new LinearGradient(cx - 160f, 144f, cx + 160f, 144f,
                new int[]{Color.argb(0, 100, 220, 255), Color.argb(220, 115, 228, 255), Color.argb(0, 100, 220, 255)},
                new float[]{0.0f, 0.5f, 1.0f}, Shader.TileMode.CLAMP));
        c.drawLine(cx - 160f, 144f, cx + 160f, 144f, lp);
        return bmp;
    }

    private static Bitmap createToggleTriBitmap(boolean expanded) {
        final int sz = 256;
        Bitmap bmp = Bitmap.createBitmap(sz, sz, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(bmp);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);

        float cx = sz * 0.5f;
        float cy = sz * 0.5f;

        // Subtle warm starlight aura behind the small crystal triangle
        p.setShader(new RadialGradient(cx, cy, sz * 0.44f,
                new int[]{Color.argb(145, 255, 224, 152), Color.argb(48, 42, 32, 20), Color.argb(0, 0, 0, 0)},
                new float[]{0.0f, 0.62f, 1.0f},
                Shader.TileMode.CLAMP));
        c.drawCircle(cx, cy, sz * 0.44f, p);
        p.setShader(null);

        // Sleek chamfered equilateral crystal triangle (▼ when hidden, ▲ when expanded)
        Path tri = new Path();
        if (!expanded) {
            // Downward triangle ▼ (Click to expand UI)
            tri.moveTo(cx - 66f, cy - 42f);
            tri.lineTo(cx + 66f, cy - 42f);
            tri.lineTo(cx,       cy + 58f);
            tri.close();
        } else {
            // Upward triangle ▲ (Click to hide UI for pure immersion)
            tri.moveTo(cx,       cy - 58f);
            tri.lineTo(cx + 66f, cy + 42f);
            tri.lineTo(cx - 66f, cy + 42f);
            tri.close();
        }

        p.setStyle(Paint.Style.FILL);
        p.setShader(new LinearGradient(cx, cy - 58f, cx, cy + 58f,
                Color.argb(235, 255, 238, 192),
                Color.argb(225, 212, 162, 86),
                Shader.TileMode.CLAMP));
        c.drawPath(tri, p);
        p.setShader(null);

        p.setStyle(Paint.Style.STROKE);
        p.setStrokeJoin(Paint.Join.ROUND);
        p.setStrokeWidth(6.5f);
        p.setColor(Color.argb(248, 255, 250, 232));
        c.drawPath(tri, p);

        return bmp;
    }

    private static Bitmap createInfoCardBitmap(String title, String meta, String desc) {
        final int w = 1024, h = 352;
        Bitmap bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(bmp);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);

        RectF rect = new RectF(12, 12, w - 12, h - 12);
        p.setShader(new LinearGradient(0, 0, w, h,
                Color.argb(222, 22, 18, 16),
                Color.argb(222, 12, 12, 14),
                Shader.TileMode.CLAMP));
        c.drawRoundRect(rect, 48, 48, p);
        p.setShader(null);

        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(5.0f);
        p.setColor(Color.argb(190, 242, 212, 152));
        c.drawRoundRect(rect, 48, 48, p);

        final float maxW = w - 104f;
        p.setStyle(Paint.Style.FILL);
        p.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
        fitTextSize(p, title, 64f, maxW);
        p.setColor(Color.rgb(255, 246, 224));
        c.drawText(title, 52f, 104f, p);

        p.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
        fitTextSize(p, meta, 42f, maxW);
        p.setColor(Color.rgb(248, 206, 122));
        c.drawText(meta, 52f, 190f, p);

        p.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.NORMAL));
        fitTextSize(p, desc, 35f, maxW);
        p.setColor(Color.rgb(228, 224, 218));
        c.drawText(desc, 52f, 276f, p);
        return bmp;
    }

    private static Bitmap createButtonBitmap(String label, int idx) {
        final int w = 512, h = 224;
        Bitmap bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(bmp);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);

        RectF rect = new RectF(12, 12, w - 12, h - 12);
        int topCol, botCol, strokeCol;
        if (idx == 9) { // 🪐 详细
            topCol = Color.argb(236, 16, 48, 76);
            botCol = Color.argb(236, 8, 24, 42);
            strokeCol = Color.argb(245, 108, 228, 255);
        } else if (idx == 10) { // 🌕 月球
            topCol = Color.argb(232, 48, 46, 42);
            botCol = Color.argb(232, 24, 23, 22);
            strokeCol = Color.argb(240, 255, 238, 192);
        } else if (idx == 11) { // 🌌 返回星系
            topCol = Color.argb(236, 36, 24, 72);
            botCol = Color.argb(236, 18, 12, 38);
            strokeCol = Color.argb(242, 182, 224, 255);
        } else if (idx == 12) { // ⚡ 初始省电
            topCol = Color.argb(236, 16, 58, 42);
            botCol = Color.argb(236, 8, 30, 22);
            strokeCol = Color.argb(242, 82, 246, 162);
        } else if (idx == 13) { // 🌕 松软高精
            topCol = Color.argb(236, 52, 44, 28);
            botCol = Color.argb(236, 26, 22, 14);
            strokeCol = Color.argb(242, 255, 232, 168);
        } else if (idx == 14) { // 🌍 地球
            topCol = Color.argb(238, 16, 44, 82);
            botCol = Color.argb(238, 10, 24, 46);
            strokeCol = Color.argb(248, 122, 206, 255);
        } else if (idx == 15) { // 🗼 东京
            topCol = Color.argb(238, 58, 26, 48);
            botCol = Color.argb(238, 24, 12, 30);
            strokeCol = Color.argb(248, 255, 174, 96);
        } else if (idx == 1 || idx == 4) {
            topCol = Color.argb(224, 56, 30, 14);
            botCol = Color.argb(224, 28, 14, 8);
            strokeCol = Color.argb(215, 255, 192, 92);
        } else if (idx == 8) {
            topCol = Color.argb(224, 54, 18, 22);
            botCol = Color.argb(224, 28, 10, 12);
            strokeCol = Color.argb(205, 240, 128, 128);
        } else {
            topCol = Color.argb(220, 26, 24, 22);
            botCol = Color.argb(220, 14, 13, 12);
            strokeCol = Color.argb(185, 228, 206, 168);
        }
        p.setShader(new LinearGradient(0, 0, 0, h, topCol, botCol, Shader.TileMode.CLAMP));
        c.drawRoundRect(rect, 56, 56, p);
        p.setShader(null);

        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(idx >= 9 ? 6.4f : 5.4f);
        p.setColor(strokeCol);
        c.drawRoundRect(rect, 56, 56, p);

        p.setStyle(Paint.Style.FILL);
        p.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
        float baseSz = (idx == 9 || idx == 10 || idx == 14 || idx == 15) ? 74f : (idx >= 11 ? 60f : 68f);
        fitTextSize(p, label, baseSz, w - 58f);
        p.setTextAlign(Paint.Align.CENTER);
        p.setColor(Color.rgb(254, 248, 238));
        Paint.FontMetrics fm = p.getFontMetrics();
        float cy = h * 0.5f - (fm.ascent + fm.descent) * 0.5f;
        c.drawText(label, w * 0.5f, cy, p);
        return bmp;
    }

    private static Bitmap createGestureBannerBitmap(String text, int idx) {
        final int w = 1408, h = 160;
        Bitmap bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(bmp);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);

        RectF rect = new RectF(8, 8, w - 8, h - 8);
        boolean activeSpecial = (idx >= 5);
        p.setShader(new LinearGradient(0, 0, w, 0,
                activeSpecial ? Color.argb(226, 42, 28, 14) : Color.argb(212, 20, 19, 18),
                activeSpecial ? Color.argb(226, 28, 18, 12) : Color.argb(212, 14, 14, 14),
                Shader.TileMode.CLAMP));
        c.drawRoundRect(rect, 76, 76, p);
        p.setShader(null);

        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(4.6f);
        p.setColor(activeSpecial ? Color.argb(228, 255, 206, 98) : Color.argb(175, 224, 204, 170));
        c.drawRoundRect(rect, 76, 76, p);

        p.setStyle(Paint.Style.FILL);
        p.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
        fitTextSize(p, text, 44f, w - 72f);
        p.setTextAlign(Paint.Align.CENTER);
        p.setColor(activeSpecial ? Color.rgb(255, 242, 190) : Color.rgb(242, 236, 226));
        Paint.FontMetrics fm = p.getFontMetrics();
        float cy = h * 0.5f - (fm.ascent + fm.descent) * 0.5f;
        c.drawText(text, w * 0.5f, cy, p);
        return bmp;
    }

    private static Bitmap createWristMenuBitmap(String label, int idx) {
        final int w = 448, h = 192;
        Bitmap bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(bmp);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);

        RectF rect = new RectF(10, 10, w - 10, h - 10);
        p.setShader(new LinearGradient(0, 0, w, h,
                Color.argb(230, 28, 24, 20),
                Color.argb(230, 16, 14, 12),
                Shader.TileMode.CLAMP));
        c.drawRoundRect(rect, 64, 64, p);
        p.setShader(null);

        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(5.5f);
        int[] cols = {
                Color.rgb(245, 212, 148),
                Color.rgb(255, 190, 92),
                Color.rgb(232, 218, 192),
                Color.rgb(240, 200, 140)
        };
        p.setColor(cols[idx % cols.length]);
        c.drawRoundRect(rect, 64, 64, p);

        p.setStyle(Paint.Style.FILL);
        p.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
        fitTextSize(p, label, 66f, w - 54f);
        p.setTextAlign(Paint.Align.CENTER);
        p.setColor(Color.rgb(252, 246, 236));
        Paint.FontMetrics fm = p.getFontMetrics();
        float cy = h * 0.5f - (fm.ascent + fm.descent) * 0.5f;
        c.drawText(label, w * 0.5f, cy, p);
        return bmp;
    }

    // ========================================================================
    // Audio Isolation: Local-Only UI/BGM vs 3D Distance-Attenuated Remote Events
    // ========================================================================
    public static void dispatchLocalFeedback(final Context ctx, final int packedEvent) {
        dispatchFeedback(ctx, packedEvent);
    }

    /**
     * Strict Multiplayer / Remote Peer Event Audio Isolation:
     *  - Blocks ALL peer-exclusive UI chimes, menu clicks, checklist prompts, and remote BGM triggers!
     *  - Applies pure 3D inverse-distance attenuation + equal-power stereo ear panning relative to
     *    local player's 6DoF head_pose for remote world-space physical events (e.g. comet / flare).
     */
    public static void dispatchRemoteSpatialEventAudio(
            final Context ctx, final int packedEvent,
            final float worldX, final float worldY, final float worldZ,
            final boolean isPeerUiExclusive) {
        if (packedEvent == 0 || ctx == null || isPeerUiExclusive) return;
        final int type = (packedEvent >> 8) & 0xFF;
        final int arg = packedEvent & 0xFF;

        // Strictly mute remote UI clicks (type 2), exit/menu prompts (type 4), gesture HUD chimes (type 6), and haptics (type 8)
        if (type == 2 || type == 4 || type == 6 || type == 8) {
            return;
        }

        final float[] lrGains = new float[]{0f, 0f};
        if (sLoaded) {
            nativeComputeSpatialAudioGainPan(worldX, worldY, worldZ, lrGains);
        }
        if (lrGains[0] < 0.005f && lrGains[1] < 0.005f) {
            return; // Beyond 3D audible radius
        }

        new Thread(() -> {
            try {
                final int sampleRate = 24000;
                final float durationSec = 0.22f;
                final int numFrames = (int) (sampleRate * durationSec);
                short[] stereoPcm = new short[numFrames * 2];

                double baseFreq = (type == 5) ? 680.0 : 392.0 + (arg % 7) * 45.0;
                for (int i = 0; i < numFrames; i++) {
                    double t = (double) i / sampleRate;
                    double freq = (type == 5) ? (baseFreq * (1.0 + t * 1.6)) : baseFreq;
                    double env = Math.exp(-t * 12.5) * Math.min(1.0, t * 120.0);
                    double wave = (0.62 * Math.sin(2.0 * Math.PI * freq * t)
                            + 0.38 * Math.sin(2.0 * Math.PI * (freq * 1.5) * t)) * env * 11500.0;
                    stereoPcm[i * 2]     = (short) Math.max(-32767, Math.min(32767, Math.round(wave * lrGains[0])));
                    stereoPcm[i * 2 + 1] = (short) Math.max(-32767, Math.min(32767, Math.round(wave * lrGains[1])));
                }

                AudioTrack track = new AudioTrack.Builder()
                        .setAudioAttributes(XrealAudioRouter.newGameAudioAttributes(AudioAttributes.CONTENT_TYPE_SONIFICATION))
                        .setAudioFormat(new AudioFormat.Builder()
                                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                                .setSampleRate(sampleRate)
                                .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO)
                                .build())
                        .setBufferSizeInBytes(stereoPcm.length * 2)
                        .setTransferMode(AudioTrack.MODE_STATIC)
                        .build();
                XrealAudioRouter.bindAudioTrack(ctx, track);
                track.write(stereoPcm, 0, stereoPcm.length);
                track.play();
                Thread.sleep((long) (durationSec * 1000) + 60L);
                track.release();
            } catch (Throwable ignored) {
            }
        }, "StarHandRemote3DAudio").start();
    }

    @SuppressWarnings("deprecation")
    public static void dispatchFeedback(final Context ctx, final int packedEvent) {
        if (packedEvent == 0 || ctx == null) return;
        final int type = (packedEvent >> 8) & 0xFF;
        final int arg = packedEvent & 0xFF;

        // Type 9 = Seamless C++ 6DoF PerceptionGroup upgrade request (if active PID output exact (0,0,0) HeadPos)
        if (type == 9) {
            Handler h = getSessionHandler();
            h.post(() -> {
                StarHandGlassActivity activeGlass = StarHandGlassActivity.getActiveInstance();
                Context sCtx = (activeGlass != null) ? activeGlass : sActiveSessionCtxRef.get();
                if (sCtx == null) sCtx = ctx;
                if (sLoaded && sCtx != null) {
                    try {
                        ServerNameHelper.GetServerName(sCtx);
                        nativeTryStartSessionSync(sCtx, getServiceParamsCached());
                    } catch (Throwable t) {
                        Log.w(TAG, "Auto-6DoF PerceptionGroup upgrade notice: " + t.getMessage());
                    }
                }
            });
            return;
        }

        // 1. Tactile Haptic Pulse
        try {
            Vibrator vib = (Vibrator) ctx.getSystemService(Context.VIBRATOR_SERVICE);
            if (vib != null && vib.hasVibrator()) {
                if (type == 8 && arg >= 100) {
                    // Synchronized Rocket Engine Rumble / Separation Haptics (arg 100..220)
                    long rDur = Math.min(72L, 26L + (arg - 100) / 2L);
                    int amp = Math.min(255, Math.max(55, (arg - 100) * 2 + 55));
                    if (Build.VERSION.SDK_INT >= 26) {
                        vib.vibrate(VibrationEffect.createOneShot(rDur, amp));
                    } else {
                        vib.vibrate(rDur);
                    }
                } else {
                    long dur = (type == 3) ? 18L : (type == 6 ? 42L : 30L);
                    if (Build.VERSION.SDK_INT >= 26) {
                        vib.vibrate(VibrationEffect.createOneShot(dur, VibrationEffect.DEFAULT_AMPLITUDE));
                    } else {
                        vib.vibrate(dur);
                    }
                }
            }
        } catch (Throwable ignored) {
        }

        // Type 8 = Pure tactile haptics without synthetic chime over BGM
        if (type == 8) return;

        // 2. Synthesized Sci-Fi Harmonic Chime
        new Thread(() -> {
            try {
                final int sampleRate = 24000;
                final float durationSec = (type == 3) ? 0.14f : (type == 6 ? 0.30f : 0.22f);
                final int numSamples = (int) (sampleRate * durationSec);
                short[] pcm = new short[numSamples];

                double baseFreq;
                if (type == 1) {
                    double[] notes = {261.63, 293.66, 329.63, 392.00, 440.00, 523.25, 587.33, 659.25, 783.99, 880.00, 987.77};
                    baseFreq = notes[arg % notes.length];
                } else if (type == 2) {
                    baseFreq = 493.88 + (arg * 42.0);
                } else if (type == 5) {
                    baseFreq = 680.0; // Comet launch sweep
                } else if (type == 6) {
                    baseFreq = 440.0 + (arg * 55.0); // Gesture recognized arpeggio
                } else {
                    baseFreq = 360.0;
                }

                for (int i = 0; i < numSamples; i++) {
                    double t = (double) i / sampleRate;
                    double freq = (type == 5) ? (baseFreq * (1.0 + t * 1.6))
                            : ((type == 6 && t > 0.12) ? baseFreq * 1.25 : baseFreq);
                    double env = Math.exp(-t * 12.5) * Math.min(1.0, t * 120.0);
                    double wave = 0.58 * Math.sin(2.0 * Math.PI * freq * t)
                            + 0.30 * Math.sin(2.0 * Math.PI * (freq * 1.5) * t)
                            + 0.12 * Math.sin(2.0 * Math.PI * (freq * 2.0) * t);
                    pcm[i] = (short) (wave * env * 12000.0);
                }

                AudioTrack track = new AudioTrack.Builder()
                        .setAudioAttributes(XrealAudioRouter.newGameAudioAttributes(AudioAttributes.CONTENT_TYPE_SONIFICATION))
                        .setAudioFormat(new AudioFormat.Builder()
                                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                                .setSampleRate(sampleRate)
                                .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
                                .build())
                        .setBufferSizeInBytes(pcm.length * 2)
                        .setTransferMode(AudioTrack.MODE_STATIC)
                        .build();
                XrealAudioRouter.bindAudioTrack(ctx, track);
                track.write(pcm, 0, pcm.length);
                track.play();
                Thread.sleep((long) (durationSec * 1000) + 60L);
                track.release();
            } catch (Throwable ignored) {
            }
        }, "StarHandChime").start();
    }
}
