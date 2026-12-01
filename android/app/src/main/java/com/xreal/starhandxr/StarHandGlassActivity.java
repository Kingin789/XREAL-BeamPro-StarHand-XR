package com.xreal.starhandxr;

import android.app.Activity;
import android.app.ActivityOptions;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.graphics.Color;
import android.opengl.GLSurfaceView;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Display;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;

import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

/**
 * Stereo 3D / 2D Spatial OpenGL ES 3.0 Bare-Hand Gesture Activity
 * running on the physical external XREAL display for non-Beam Pro ported-Nebula phones.
 * (Strictly bounces to Display 0 + Presentation if ever invoked on Genuine XREAL Beam Pro!)
 */
public class StarHandGlassActivity extends Activity implements GLSurfaceView.Renderer {
    private static final String TAG = "StarHandXR";
    private static volatile StarHandGlassActivity sInstance;
    private static volatile boolean sExiting = false;

    private final Handler mUiHandler = new Handler(Looper.getMainLooper());
    private GLSurfaceView mGlView;
    private String mServiceParams = "";
    private int mSurfaceW = 3840;
    private int mSurfaceH = 1080;
    private volatile boolean mWindowStopped = false;

    public static StarHandGlassActivity getActiveInstance() {
        final StarHandGlassActivity inst = sInstance;
        return (inst != null && !sExiting && !inst.isFinishing()) ? inst : null;
    }

    public static boolean isShowingOnGlasses() {
        final StarHandGlassActivity inst = sInstance;
        return inst != null && !sExiting && !inst.isFinishing() && !inst.isDestroyed() && !inst.mWindowStopped;
    }

    public static void refreshDisplayModeIfActive() {
        final StarHandGlassActivity inst = getActiveInstance();
        if (inst != null) {
            inst.runOnUiThread(inst::applyCurrentGlassesDisplayMode);
        }
    }

    public static void reloadLocalizedTexturesIfActive() {
        final StarHandGlassActivity inst = getActiveInstance();
        if (inst != null && inst.mGlView != null && StarHandNative.isLoaded()) {
            inst.mGlView.queueEvent(() -> StarHandNative.reloadLocalizedUiTextures(inst));
        }
    }

    public static void retryInitIfActive() {
        final StarHandGlassActivity inst = sInstance;
        if (inst != null && !sExiting && !inst.isFinishing() && StarHandNative.isLoaded()) {
            try {
                StarHandNative.nativeInitSession(inst, inst.mServiceParams);
            } catch (Throwable t) {
                Log.w(TAG, "retryInitIfActive notice: " + t.getMessage());
            }
            return;
        }
        final StarHandMrControlActivity ctrl = StarHandMrControlActivity.getActiveInstance();
        if (ctrl != null && !sExiting && !ctrl.isFinishing() && StarHandNative.isLoaded()) {
            try {
                StarHandNative.nativeInitSession(ctrl, StarHandNative.getServiceParamsCached());
            } catch (Throwable t) {
                Log.w(TAG, "retryInitIfActive(ctrl) notice: " + t.getMessage());
            }
        }
    }

    public static synchronized void finishGlassSessionAndReturnToAr(Context ctx) {
        if (sExiting) return;
        sExiting = true;
        StarHandMrControlActivity.dismissActivePresentation();

        try {
            if (StarHandNative.isLoaded()) {
                StarHandNative.stopSessionCleanly();
            }
        } catch (Throwable ignored) {
        }

        int glassDisplayId = -1;
        final StarHandGlassActivity inst = sInstance;
        if (inst != null) {
            try {
                if (Build.VERSION.SDK_INT >= 30 && inst.getDisplay() != null) {
                    glassDisplayId = inst.getDisplay().getDisplayId();
                }
                inst.runOnUiThread(() -> {
                    try {
                        inst.finish();
                    } catch (Throwable ignored) {
                    }
                });
            } catch (Throwable ignored) {
            }
        }

        if (glassDisplayId < 0 && ctx != null) {
            glassDisplayId = StarHandEntryActivity.findExternalXrealDisplayId(ctx);
        }

        // On Genuine Beam Pro, NEVER start NRFakeActivity on external display (NRShadowActivity already owns it!)
        if (ctx != null && !XrDeviceCompat.isGenuineBeamPro()) {
            String srv = com.xreal.sparrow.util.ServerNameHelper.resolveInstalledNrServerPackage(ctx);
            if ("com.universal.xrbase".equals(srv)) {
                try {
                    Intent xrb = ctx.getPackageManager().getLaunchIntentForPackage("com.universal.xrbase");
                    if (xrb != null) {
                        xrb.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
                        ctx.startActivity(xrb);
                    }
                } catch (Throwable ignored) {
                }
            } else if ("com.xreal.evapro.nebula".equals(srv) || "ai.nreal.evapro.nebula".equals(srv)) {
                boolean launched = false;
                if (glassDisplayId > 0) {
                    try {
                        Intent arIntent = new Intent();
                        arIntent.setComponent(new ComponentName(srv, "ai.nreal.activitylife.NRFakeActivity"));
                        arIntent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK
                                | Intent.FLAG_ACTIVITY_REORDER_TO_FRONT
                                | Intent.FLAG_ACTIVITY_SINGLE_TOP);
                        if (Build.VERSION.SDK_INT >= 26) {
                            ActivityOptions opts = ActivityOptions.makeBasic();
                            opts.setLaunchDisplayId(glassDisplayId);
                            ctx.startActivity(arIntent, opts.toBundle());
                            launched = true;
                        }
                    } catch (Throwable t) {
                        Log.w(TAG, "Return to NRFakeActivity notice: " + t.getMessage());
                    }
                }

                if (!launched) {
                    try {
                        Intent neb = ctx.getPackageManager().getLaunchIntentForPackage(srv);
                        if (neb != null) {
                            neb.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                            ctx.startActivity(neb);
                        }
                    } catch (Throwable ignored) {
                    }
                }
            }
        }

        StarHandMrControlActivity.finishControllerInstance();
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        StarHandNative.injectHexagonDspEnv(this);
        StarHandNative.ensureLoaded(this);

        super.onCreate(savedInstanceState);

        // Hard safety guard: NEVER run full-screen Activity on external display on Genuine XREAL Beam Pro!
        if (XrDeviceCompat.isGenuineBeamPro()) {
            Log.w(TAG, "[BeamPro-Guard] StarHandGlassActivity invoked on Beam Pro -> redirecting to Display 0 + Presentation!");
            Intent src = getIntent();
            String sp = StarHandNative.extractServiceParamsFromIntent(src);
            if (!sp.isEmpty()) StarHandNative.setServiceParamsCached(sp);
            StarHandMrControlActivity.ensureVisibleOnPhoneDisplay(getApplicationContext(), -1);
            finish();
            overridePendingTransition(0, 0);
            return;
        }

        sInstance = this;
        sExiting = false;
        setVolumeControlStream(android.media.AudioManager.STREAM_MUSIC);

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O_MR1) {
            try {
                setShowWhenLocked(true);
            } catch (Throwable ignored) {
            }
        }
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        try {
            setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE);
        } catch (Throwable ignored) {
        }

        Intent intent = getIntent();
        if (intent != null) {
            String p = StarHandNative.extractServiceParamsFromIntent(intent);
            if (!p.isEmpty()) {
                mServiceParams = p;
                StarHandNative.setServiceParamsCached(p);
            }
        }
        if (mServiceParams == null || mServiceParams.isEmpty()) {
            mServiceParams = StarHandNative.getServiceParamsCached();
        }
        if (StarHandNative.isLoaded()) {
            try {
                StarHandNative.nativeInitSession(this, mServiceParams);
            } catch (Throwable t) {
                Log.w(TAG, "nativeInitSession notice: " + t.getMessage());
            }
        }

        Window w = getWindow();
        if (w != null) {
            w.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
                    | WindowManager.LayoutParams.FLAG_FULLSCREEN
                    | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                    | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS);
            w.getDecorView().setBackgroundColor(Color.BLACK);
            w.setStatusBarColor(Color.BLACK);
            w.setNavigationBarColor(Color.BLACK);
            if (Build.VERSION.SDK_INT >= 29) {
                try {
                    w.setNavigationBarContrastEnforced(false);
                } catch (Throwable ignored) {
                }
            }
            if (Build.VERSION.SDK_INT >= 34) {
                try {
                    w.setFrameRateBoostOnTouchEnabled(false);
                } catch (Throwable ignored) {
                }
            }
        }

        mGlView = new GLSurfaceView(this);
        mGlView.setEGLContextClientVersion(3);
        mGlView.setEGLConfigChooser(8, 8, 8, 8, 24, 8);
        mGlView.setPreserveEGLContextOnPause(true);

        applyCurrentGlassesDisplayMode();

        mGlView.setRenderer(this);
        mGlView.setRenderMode(GLSurfaceView.RENDERMODE_CONTINUOUSLY);
        setContentView(mGlView);

        hideSystemBars();
        final int myDispId = (Build.VERSION.SDK_INT >= 30 && getDisplay() != null)
                ? getDisplay().getDisplayId() : -1;
        Log.i(TAG, "StarHandGlassActivity started on displayId=" + myDispId);

        if (myDispId > 0) {
            mUiHandler.postDelayed(() -> {
                if (!sExiting && !isFinishing()) {
                    StarHandMrControlActivity.ensureVisibleOnPhoneDisplay(getApplicationContext(), myDispId);
                }
            }, 180L);
        }
    }

    private void applyCurrentGlassesDisplayMode() {
        try {
            Display d = (Build.VERSION.SDK_INT >= 30) ? getDisplay() : getWindowManager().getDefaultDisplay();
            int modePref = XrDeviceCompat.getEffectiveGlassesDisplayMode(this, d);
            int[] wh = XrDeviceCompat.applySafeGlassesWindowAndSurfaceMode(
                    this, getWindow(), mGlView != null ? mGlView.getHolder() : null, d, modePref);
            mSurfaceW = wh[0];
            mSurfaceH = wh[1];
        } catch (Throwable t) {
            Log.w(TAG, "applyCurrentGlassesDisplayMode notice: " + t.getMessage());
        }
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        sInstance = this;
        sExiting = false;
        mWindowStopped = false;
        if (intent != null) {
            String p = StarHandNative.extractServiceParamsFromIntent(intent);
            if (!p.isEmpty()) {
                mServiceParams = p;
                StarHandNative.setServiceParamsCached(p);
                StarHandNative.nativeInitSession(this, mServiceParams);
            }
            if (StarHandNative.isLoaded()) {
                int dbgAct = intent.getIntExtra("debug_action", -1);
                if (dbgAct >= 0) {
                    StarHandNative.nativeTriggerAction(dbgAct);
                    StarHandNative.pollAndHandleMoonAudio(getApplicationContext());
                }
                if (intent.getBooleanExtra("debug_shot", false)) {
                    StarHandNative.triggerScreenshotCapture(null);
                }
            }
        }
    }

    @SuppressWarnings("deprecation")
    private void hideSystemBars() {
        try {
            View decor = getWindow().getDecorView();
            decor.setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                            | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_FULLSCREEN);
        } catch (Throwable ignored) {
        }
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (XrGamepadController.handleKeyEvent(this, event)) {
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (XrGamepadController.handleGenericMotionEvent(this, event)) {
            return true;
        }
        return super.dispatchGenericMotionEvent(event);
    }

    @Override
    public void onSurfaceCreated(GL10 gl, EGLConfig config) {
        try {
            Thread.currentThread().setName("StarHand-GL");
            android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_URGENT_DISPLAY);
        } catch (Throwable ignored) {
        }

        if (StarHandNative.isLoaded()) {
            Display d = (Build.VERSION.SDK_INT >= 30) ? getDisplay() : getWindowManager().getDefaultDisplay();
            int modePref = XrDeviceCompat.getEffectiveGlassesDisplayMode(this, d);
            StarHandNative.nativeSetPerfLiteMode(XrDeviceCompat.shouldEnablePerfLiteMode(this));
            StarHandNative.nativeSetStereoDisplayMode(modePref);
            StarHandNative.nativeOnSurfaceCreated(StarHandGlassActivity.this, mServiceParams);
            StarHandNative.generateAndUploadTextures(StarHandGlassActivity.this);
            StarHandNative.nativeInitSession(StarHandGlassActivity.this, mServiceParams);
        }
    }

    @Override
    public void onSurfaceChanged(GL10 gl, int width, int height) {
        if (width > 0 && height > 0) {
            mSurfaceW = width;
            mSurfaceH = height;
        }
        int holderW = -1, holderH = -1, dispId = -1, dispPhysW = -1, dispPhysH = -1;
        try {
            if (mGlView != null && mGlView.getHolder() != null && mGlView.getHolder().getSurfaceFrame() != null) {
                android.graphics.Rect rf = mGlView.getHolder().getSurfaceFrame();
                holderW = rf.width();
                holderH = rf.height();
            }
            Display d = (Build.VERSION.SDK_INT >= 30) ? getDisplay() : getWindowManager().getDefaultDisplay();
            if (d != null) {
                dispId = d.getDisplayId();
                if (d.getMode() != null) {
                    dispPhysW = d.getMode().getPhysicalWidth();
                    dispPhysH = d.getMode().getPhysicalHeight();
                }
            }
        } catch (Throwable ignored) {
        }
        Log.i(TAG, "[EVA-Res-Audit] GlassSurface actual: displayId=" + dispId
                + " displayMode=" + dispPhysW + "x" + dispPhysH
                + " | SurfaceHolderFrame=" + holderW + "x" + holderH
                + " | onSurfaceChanged=" + mSurfaceW + "x" + mSurfaceH);
    }

    @Override
    public void onDrawFrame(GL10 gl) {
        if (!StarHandNative.isLoaded()) return;
        StarHandNative.nativeRenderStereoFrame(mSurfaceW, mSurfaceH);
        com.xreal.sparrow.util.XrGameRecorderRelay.onGlFrameRendered(getApplicationContext(), mSurfaceW, mSurfaceH);
        StarHandNative.pollAndHandleMoonAudio(getApplicationContext());
        StarHandNative.pollAndSaveScreenshotIfReady(getApplicationContext(), null);
        int ev = StarHandNative.nativePollPendingEvent();
        if (ev != 0) {
            int type = (ev >> 8) & 0xFF;
            StarHandNative.dispatchLocalFeedback(getApplicationContext(), ev);
            if (type == 4) {
                runOnUiThread(() -> finishGlassSessionAndReturnToAr(getApplicationContext()));
            }
        }
    }

    @Override
    protected void onStart() {
        super.onStart();
        sInstance = this;
        sExiting = false;
        mWindowStopped = false;
    }

    @Override
    protected void onResume() {
        super.onResume();
        sInstance = this;
        sExiting = false;
        mWindowStopped = false;
        hideSystemBars();
        if (mGlView != null) {
            mGlView.onResume();
        }
    }

    @Override
    protected void onPause() {
        super.onPause();
    }

    @Override
    protected void onStop() {
        mWindowStopped = true;
        super.onStop();
    }

    @Override
    protected void onDestroy() {
        mUiHandler.removeCallbacksAndMessages(null);
        if (sInstance == this) {
            sInstance = null;
        }
        super.onDestroy();
    }
}
