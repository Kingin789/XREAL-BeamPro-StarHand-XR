package com.xreal.starhandxr;

import android.Manifest;
import android.app.Activity;
import android.app.ActivityManager;
import android.app.ActivityOptions;
import android.app.PendingIntent;
import android.app.Presentation;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.hardware.display.DisplayManager;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbManager;
import android.net.Uri;
import android.opengl.GLSurfaceView;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.OpenableColumns;
import android.util.Log;
import android.util.TypedValue;
import android.view.Display;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.GridLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import com.xreal.sparrow.util.ServerNameHelper;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.Map;

import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

/**
 * Companion Controller Activity on Display 0 (Phone Screen) for StarHand Universe XR.
 * Supports:
 *  - Genuine XREAL Beam Pro: Display 0 Companion + Presentation on physical glasses (no external Activity!)
 *  - Ported NebulaOS phones: Secondary GlassActivity + 800ms BAL seamless Presentation fallback
 *  - Direct-DP phones: Display 0 Companion + Presentation on physical glasses
 *  - Mirroring phones (e.g. Samsung Z Flip6): Single-Screen Direct Render Fallback right on Display 0!
 */
public class StarHandMrControlActivity extends Activity implements SensorEventListener, DisplayManager.DisplayListener {
    private static final String TAG = "StarHandXR";
    private static final String ACTION_USB_PERMISSION = "com.xreal.starhandxr.USB_PERMISSION";
    private static final int XREAL_USB_VENDOR_ID = 0x3318;
    private static final int REQ_CAMERA_PERM = 1001;
    private static final int REQ_IMPORT_SPLAT = 1002;
    private static final String PREFS_SPLAT = "starhand_3dgs_prefs";
    private static final String KEY_LAST_SPLAT_PATH = "last_splat_path";
    private static volatile boolean sPreloadAttempted = false;

    private static volatile StarHandMrControlActivity sControlInstance;

    private DisplayManager mDisplayManager;
    private SensorManager mSensorManager;
    private Sensor mRotSensor;
    private boolean mPhoneSensorRegistered = false;

    private FrameLayout mRootFrame;
    private LinearLayout mCompanionPanel;
    private LinearLayout mMirrorMiniBar;
    private GLSurfaceView mMirrorGlView;
    private boolean mMirrorDirectRenderActive = false;
    private boolean mMirrorOverlayExpanded = false;
    private int mMirrorSurfaceW = 1920;
    private int mMirrorSurfaceH = 1080;

    private TextView mStatusView;
    private Button mDisplayModeBtn;
    private Button mMirrorToggleBtn;
    private Button mDetailDestBtn;
    private Button mLaunchDestBtn;
    private Button mMoonDestBtn;
    private Button mTokyoDestBtn;
    private Button mLunarEngineBtn;

    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private int mLastLaunchedDisplayId = -1;
    private boolean mBalFallbackLatched = false;
    private boolean mResumed = false;
    private boolean mReceiversRegistered = false;
    private boolean mUsbPromptInFlight = false;
    private int mHandVisMode = 0;

    private float mLastTouchX = 0f;
    private float mLastTouchY = 0f;
    private float mPinchStartSpan = 0f;
    private long mLastTapMs = 0L;
    private StarHandGlassPresentation mGlassPresentation;

    private final Runnable mBalWatchdogTask = new Runnable() {
        @Override
        public void run() {
            if (isFinishing() || isDestroyed()) return;
            if (StarHandGlassActivity.isShowingOnGlasses()) return;
            Display target = StarHandEntryActivity.findBestExternalXrealDisplay(StarHandMrControlActivity.this);
            if (target != null && target.isValid()) {
                Log.w(TAG, "[BAL-Fallback] GlassActivity did not surface within 800ms -> seamlessly mounting StarHandGlassPresentation!");
                mBalFallbackLatched = true;
                XrDeviceCompat.setLastRoutingModeDesc(
                        "BAL自动回退: 副屏Activity被拦截 -> 已800ms内无缝切换至 Presentation 立体直驱");
                mountOrRefreshPresentation(target);
            }
        }
    };

    public static StarHandMrControlActivity getActiveInstance() {
        final StarHandMrControlActivity inst = sControlInstance;
        return (inst != null && !inst.isFinishing()) ? inst : null;
    }

    public static boolean isPresentationShowingOnGlasses() {
        final StarHandMrControlActivity inst = sControlInstance;
        return inst != null && inst.mGlassPresentation != null && inst.mGlassPresentation.isShowing();
    }

    public static void dismissActivePresentation() {
        final StarHandMrControlActivity inst = sControlInstance;
        if (inst != null) {
            try { inst.runOnUiThread(inst::dismissPresentationCleanly); } catch (Throwable ignored) {}
        }
    }

    private final BroadcastReceiver mUsbReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            if (intent == null) return;
            String action = intent.getAction();
            if (ACTION_USB_PERMISSION.equals(action)) {
                mUsbPromptInFlight = false;
                boolean granted = intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false);
                Log.i(TAG, "XREAL USB 0x3318 permission result: granted=" + granted);
                if (granted) ensureXrealUsbPermissionsAndRetry();
            } else if (UsbManager.ACTION_USB_DEVICE_ATTACHED.equals(action)) {
                mHandler.postDelayed(() -> {
                    syncSensorAndExtGlassesFlag();
                    ensureGlassActivityOnExternalDisplay(false);
                    ensureXrealUsbPermissionsAndRetry();
                }, 350L);
            } else if (UsbManager.ACTION_USB_DEVICE_DETACHED.equals(action)) {
                mHandler.postDelayed(() -> {
                    syncSensorAndExtGlassesFlag();
                    ensureGlassActivityOnExternalDisplay(false);
                }, 250L);
            }
        }
    };

    public static void ensureVisibleOnPhoneDisplay(Context ctx, int alreadyLaunchedExtDisplayId) {
        if (ctx == null) return;
        StarHandMrControlActivity inst = sControlInstance;
        if (inst != null && !inst.isFinishing()) {
            if (alreadyLaunchedExtDisplayId > 0) {
                inst.mLastLaunchedDisplayId = alreadyLaunchedExtDisplayId;
                inst.armBalWatchdogIfNeeded();
            }
            int dispId = Display.DEFAULT_DISPLAY;
            if (Build.VERSION.SDK_INT >= 30 && inst.getDisplay() != null) {
                dispId = inst.getDisplay().getDisplayId();
            }
            if (dispId == Display.DEFAULT_DISPLAY && inst.mResumed) {
                // If secondary display is already active, DO NOT move task or steal focus!
                if (!StarHandGlassActivity.isShowingOnGlasses() && !isPresentationShowingOnGlasses()) {
                    try {
                        ActivityManager am = (ActivityManager) ctx.getSystemService(Context.ACTIVITY_SERVICE);
                        if (am != null) {
                            am.moveTaskToFront(inst.getTaskId(), ActivityManager.MOVE_TASK_NO_USER_ACTION);
                        }
                    } catch (Throwable ignored) {
                    }
                }
                return;
            }
        }

        try {
            Context appCtx = ctx.getApplicationContext();
            Intent ci = new Intent(appCtx, StarHandMrControlActivity.class);
            ci.putExtra("common_service_params", StarHandNative.getServiceParamsCached());
            if (alreadyLaunchedExtDisplayId > 0) {
                ci.putExtra("glass_already_launched_display", alreadyLaunchedExtDisplayId);
            }
            ci.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_REORDER_TO_FRONT);
            if (Build.VERSION.SDK_INT >= 26) {
                ActivityOptions opts = ActivityOptions.makeBasic();
                opts.setLaunchDisplayId(Display.DEFAULT_DISPLAY);
                appCtx.startActivity(ci, opts.toBundle());
            } else {
                appCtx.startActivity(ci);
            }
        } catch (Throwable t) {
            Log.w(TAG, "ensureVisibleOnPhoneDisplay notice: " + t.getMessage());
        }
    }

    public static void finishControllerInstance() {
        StarHandMrControlActivity inst = sControlInstance;
        if (inst != null) {
            try {
                inst.runOnUiThread(() -> {
                    try {
                        inst.finish();
                    } catch (Throwable ignored) {
                    }
                });
            } catch (Throwable ignored) {
            }
        }
    }

    private int mLastDetailBtnMode = -1;
    private int mLastLaunchBtnMode = -1;
    private int mLastMoonBtnMode = -1;
    private int mLastTokyoBtnMode = -1;
    private int mLastLunarEngineMode = -1;

    private void syncMoonButtonVisualState() {
        if (!StarHandNative.isLoaded()) return;
        int mode = StarHandNative.nativeGetSceneMode();
        int lang = XrI18n.getLang(this);
        String[] destDefaults = XrI18n.getDestBarLabels(lang);
        String retLbl = XrI18n.getReturnSolarLabel(lang);
        if (mDetailDestBtn != null) {
            String wantD = (mode == 2) ? retLbl : destDefaults[0];
            if (!wantD.contentEquals(mDetailDestBtn.getText())) {
                mDetailDestBtn.setText(wantD);
            }
            if (mode != mLastDetailBtnMode) {
                mLastDetailBtnMode = mode;
                GradientDrawable dbg = new GradientDrawable();
                dbg.setColor(Color.parseColor(mode == 2 ? "#14344F" : "#1D103D"));
                dbg.setCornerRadius(dp(10));
                dbg.setStroke(dp(mode == 2 ? 2 : 1), Color.parseColor(mode == 2 ? "#6CE4FF" : "#58D8FF"));
                mDetailDestBtn.setBackground(dbg);
            }
        }
        if (mLaunchDestBtn != null) {
            String wantL = (mode == 3) ? retLbl : destDefaults[1];
            if (!wantL.contentEquals(mLaunchDestBtn.getText())) {
                mLaunchDestBtn.setText(wantL);
            }
            if (mode != mLastLaunchBtnMode) {
                mLastLaunchBtnMode = mode;
                GradientDrawable lbg = new GradientDrawable();
                lbg.setColor(Color.parseColor(mode == 3 ? "#123456" : "#1D103D"));
                lbg.setCornerRadius(dp(10));
                lbg.setStroke(dp(mode == 3 ? 2 : 1), Color.parseColor(mode == 3 ? "#7AD0FF" : "#72C8FF"));
                mLaunchDestBtn.setBackground(lbg);
            }
        }
        if (mMoonDestBtn != null) {
            String want = (mode == 1) ? retLbl : destDefaults[2];
            if (!want.contentEquals(mMoonDestBtn.getText())) {
                mMoonDestBtn.setText(want);
            }
            if (mode != mLastMoonBtnMode) {
                mLastMoonBtnMode = mode;
                GradientDrawable bg = new GradientDrawable();
                bg.setColor(Color.parseColor(mode == 1 ? "#173B4D" : "#1D103D"));
                bg.setCornerRadius(dp(10));
                bg.setStroke(dp(mode == 1 ? 2 : 1), Color.parseColor(mode == 1 ? "#54F6FF" : "#FFE8A2"));
                mMoonDestBtn.setBackground(bg);
            }
        }
        if (mTokyoDestBtn != null) {
            String wantT = (mode == 4) ? retLbl : destDefaults[3];
            if (!wantT.contentEquals(mTokyoDestBtn.getText())) {
                mTokyoDestBtn.setText(wantT);
            }
            if (mode != mLastTokyoBtnMode) {
                mLastTokyoBtnMode = mode;
                GradientDrawable tbg = new GradientDrawable();
                tbg.setColor(Color.parseColor(mode == 4 ? "#3A1C32" : "#1D103D"));
                tbg.setCornerRadius(dp(10));
                tbg.setStroke(dp(mode == 4 ? 2 : 1), Color.parseColor(mode == 4 ? "#FFC478" : "#FFA85C"));
                mTokyoDestBtn.setBackground(tbg);
            }
        }
        if (mLunarEngineBtn != null) {
            int eng = (mode == 3) ? 99 : StarHandNative.nativeGetLunarRenderMode();
            String wantEng = XrI18n.getLunarEngineBtnLabel(lang, eng);
            if (!wantEng.contentEquals(mLunarEngineBtn.getText())) {
                mLunarEngineBtn.setText(wantEng);
            }
            if (eng != mLastLunarEngineMode) {
                mLastLunarEngineMode = eng;
                GradientDrawable ebg = new GradientDrawable();
                ebg.setColor(Color.parseColor(eng == 99 ? "#124232" : (eng == 1 ? "#113829" : (eng == 2 ? "#123A46" : "#22183E"))));
                ebg.setCornerRadius(dp(10));
                ebg.setStroke(dp(eng != 0 ? 2 : 1),
                        Color.parseColor(eng == 99 ? "#58FFB2" : (eng == 1 ? "#46F098" : (eng == 2 ? "#48F8FF" : "#F6DF9E"))));
                mLunarEngineBtn.setBackground(ebg);
            }
        }
    }

    private void updateDisplayModeButtonLabel() {
        if (mDisplayModeBtn == null) return;
        Display ext = StarHandEntryActivity.findBestExternalXrealDisplay(this);
        int dm = XrDeviceCompat.getEffectiveGlassesDisplayMode(this, ext);
        String want = XrI18n.getDisplayModeShortLabel(XrI18n.getLang(this), dm);
        if (!want.contentEquals(mDisplayModeBtn.getText())) {
            mDisplayModeBtn.setText(want);
        }
    }

    private String mLastStatusText = "";

    private final Runnable mStatusUpdater = new Runnable() {
        @Override
        public void run() {
            if (StarHandNative.isLoaded()) {
                final Context appCtx = getApplicationContext();
                final int lang = XrI18n.getLang(appCtx);
                StarHandNative.pollAndHandleMoonAudio(appCtx);
                StarHandNative.pollAndSaveScreenshotIfReady(appCtx,
                        (albumTarget, w, h) -> Toast.makeText(appCtx,
                                XrI18n.getScreenshotSavedToast(XrI18n.getLang(appCtx), w, h, albumTarget),
                                Toast.LENGTH_SHORT).show());
                if (mStatusView != null) {
                    String rawSt = StarHandNative.nativeGetStatusText();
                    String st = XrI18n.localizeNativeStatusLine(lang, rawSt);
                    if (st != null && !st.equals(mLastStatusText)) {
                        mLastStatusText = st;
                        mStatusView.setText(st);
                    }
                }
                syncMoonButtonVisualState();
            }
            mHandler.postDelayed(this, XrDeviceCompat.isGenuineBeamPro() ? 600L : 350L);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        StarHandNative.injectHexagonDspEnv(this);
        StarHandNative.ensureLoaded(this);

        super.onCreate(savedInstanceState);

        if (Build.VERSION.SDK_INT >= 30 && getDisplay() != null && getDisplay().getDisplayId() != Display.DEFAULT_DISPLAY) {
            Log.i(TAG, "StarHandMrControlActivity landed on display " + getDisplay().getDisplayId() + " -> bouncing to Display 0!");
            try {
                Context appCtxBounce = getApplicationContext();
                Intent ci = new Intent(appCtxBounce, StarHandMrControlActivity.class);
                if (getIntent() != null && getIntent().getExtras() != null) {
                    ci.putExtras(getIntent().getExtras());
                }
                ci.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                ActivityOptions opts = ActivityOptions.makeBasic();
                opts.setLaunchDisplayId(Display.DEFAULT_DISPLAY);
                appCtxBounce.startActivity(ci, opts.toBundle());
            } catch (Throwable ignored) {
            }
            finish();
            overridePendingTransition(0, 0);
            return;
        }

        sControlInstance = this;
        setVolumeControlStream(android.media.AudioManager.STREAM_MUSIC);
        requestWindowFeature(Window.FEATURE_NO_TITLE);

        Window w = getWindow();
        if (w != null) {
            w.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
                    | WindowManager.LayoutParams.FLAG_SHOW_WHEN_LOCKED);
            w.setStatusBarColor(Color.parseColor("#0D051F"));
            w.setNavigationBarColor(Color.parseColor("#0D051F"));
        }

        Intent intent = getIntent();
        if (intent != null) {
            int preLaunched = intent.getIntExtra("glass_already_launched_display", -1);
            if (preLaunched > 0) {
                mLastLaunchedDisplayId = preLaunched;
            }
            String params = StarHandNative.extractServiceParamsFromIntent(intent);
            if (!params.isEmpty()) {
                StarHandNative.setServiceParamsCached(params);
            }
        }

        registerUsbReceivers();

        mDisplayManager = (DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
        if (mDisplayManager != null) {
            mDisplayManager.registerDisplayListener(this, mHandler);
        }

        mSensorManager = (SensorManager) getSystemService(Context.SENSOR_SERVICE);
        if (mSensorManager != null) {
            // Strictly filter out Bluetooth/wired controller built-in IMUs ("controller" / "motion" / "gamepad")
            mRotSensor = XrDeviceCompat.findPhoneBuiltInRotationSensor(mSensorManager);
        }

        buildCompanionUi();
        syncSensorAndExtGlassesFlag();
        preloadSavedOrDroppedSplatAsync();
        requestCameraAndUsbPermissions();
        ensureGlassActivityOnExternalDisplay(false);
        if (mLastLaunchedDisplayId > 0) {
            armBalWatchdogIfNeeded();
        }
    }

    private void armBalWatchdogIfNeeded() {
        if (XrDeviceCompat.isGenuineBeamPro() || mBalFallbackLatched) return;
        mHandler.removeCallbacks(mBalWatchdogTask);
        mHandler.postDelayed(mBalWatchdogTask, 800L);
    }

    private void syncSensorAndExtGlassesFlag() {
        boolean extConnected = (StarHandEntryActivity.findBestExternalXrealDisplay(this) != null)
                || XrDeviceCompat.hasXrealUsbConnected(this);
        if (StarHandNative.isLoaded()) {
            StarHandNative.nativeSetExternalGlassesConnected(extConnected);
        }
        // Whenever physical external glasses are connected, strictly disable phone gyroscope listener!
        if (extConnected) {
            if (mPhoneSensorRegistered && mSensorManager != null) {
                try { mSensorManager.unregisterListener(this); } catch (Throwable ignored) {}
                mPhoneSensorRegistered = false;
            }
        } else if (mResumed && !mPhoneSensorRegistered && mSensorManager != null && mRotSensor != null) {
            try {
                mSensorManager.registerListener(this, mRotSensor, SensorManager.SENSOR_DELAY_GAME);
                mPhoneSensorRegistered = true;
            } catch (Throwable ignored) {}
        }
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        if (intent != null) {
            int preLaunched = intent.getIntExtra("glass_already_launched_display", -1);
            if (preLaunched > 0) {
                mLastLaunchedDisplayId = preLaunched;
                armBalWatchdogIfNeeded();
            }
            String params = StarHandNative.extractServiceParamsFromIntent(intent);
            if (!params.isEmpty()) {
                StarHandNative.setServiceParamsCached(params);
            }
            if (StarHandNative.isLoaded()) {
                int dbgAct = intent.getIntExtra("debug_action", -1);
                if (dbgAct >= 0) {
                    StarHandNative.nativeTriggerAction(dbgAct);
                    StarHandNative.pollAndHandleMoonAudio(getApplicationContext());
                }
                if (intent.getBooleanExtra("debug_shot", false)) {
                    StarHandNative.triggerScreenshotCapture((fullPath, w, h) ->
                            Toast.makeText(getApplicationContext(),
                                    "📸 已保存截图 (" + w + "x" + h + "):\n" + fullPath,
                                    Toast.LENGTH_SHORT).show());
                }
            }
        }
        syncSensorAndExtGlassesFlag();
        ensureGlassActivityOnExternalDisplay(false);
        syncMoonButtonVisualState();
    }

    private void registerUsbReceivers() {
        if (mReceiversRegistered) return;
        try {
            IntentFilter filter = new IntentFilter();
            filter.addAction(ACTION_USB_PERMISSION);
            filter.addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED);
            filter.addAction(UsbManager.ACTION_USB_DEVICE_DETACHED);
            if (Build.VERSION.SDK_INT >= 33) {
                registerReceiver(mUsbReceiver, filter, Context.RECEIVER_NOT_EXPORTED);
            } else {
                registerReceiver(mUsbReceiver, filter);
            }
            mReceiversRegistered = true;
        } catch (Throwable ignored) {
        }
    }

    private void requestCameraAndUsbPermissions() {
        try {
            if (Build.VERSION.SDK_INT >= 23
                    && checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) {
                // Suspend NRSDK retry counter & preserve common_service_params while system CAMERA dialog is shown!
                StarHandNative.setCameraPermissionPromptInFlight(true);
                requestPermissions(new String[]{Manifest.permission.CAMERA}, REQ_CAMERA_PERM);
                return;
            }
        } catch (Throwable ignored) {
            StarHandNative.setCameraPermissionPromptInFlight(false);
        }
        StarHandNative.setCameraPermissionPromptInFlight(false);
        onCameraReadyCheckUsbOrRetry();
    }

    private void onCameraReadyCheckUsbOrRetry() {
        if (XrDeviceCompat.shouldBypassLegacyNrsdkForX1Chip(this)) {
            StarHandGlassActivity.retryInitIfActive();
            return;
        }
        String nrServerPkg = ServerNameHelper.resolveInstalledNrServerPackage(this);
        if (nrServerPkg == null || nrServerPkg.isEmpty()) {
            ensureXrealUsbPermissionsAndRetry();
        } else {
            StarHandGlassActivity.retryInitIfActive();
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == REQ_CAMERA_PERM) {
            StarHandNative.setCameraPermissionPromptInFlight(false);
            onCameraReadyCheckUsbOrRetry();
        }
    }

    private void ensureXrealUsbPermissionsAndRetry() {
        if (XrDeviceCompat.shouldBypassLegacyNrsdkForX1Chip(this)) {
            StarHandGlassActivity.retryInitIfActive();
            return;
        }
        String nrServerPkg = ServerNameHelper.resolveInstalledNrServerPackage(this);
        if (nrServerPkg != null && !nrServerPkg.isEmpty()) {
            StarHandGlassActivity.retryInitIfActive();
            return;
        }
        try {
            UsbManager usbMgr = (UsbManager) getSystemService(Context.USB_SERVICE);
            if (usbMgr == null) return;
            Map<String, UsbDevice> devList = usbMgr.getDeviceList();
            if (devList == null || devList.isEmpty()) return;

            boolean allGranted = true;
            for (UsbDevice dev : devList.values()) {
                if (dev != null && dev.getVendorId() == XREAL_USB_VENDOR_ID) {
                    if (!usbMgr.hasPermission(dev)) {
                        allGranted = false;
                        if (!mUsbPromptInFlight) {
                            mUsbPromptInFlight = true;
                            int flags = (Build.VERSION.SDK_INT >= 31) ? PendingIntent.FLAG_MUTABLE : 0;
                            Intent piIntent = new Intent(ACTION_USB_PERMISSION);
                            piIntent.setPackage(getPackageName());
                            PendingIntent pi = PendingIntent.getBroadcast(this, 0, piIntent, flags);
                            usbMgr.requestPermission(dev, pi);
                        }
                        break;
                    }
                }
            }
            if (allGranted) {
                StarHandGlassActivity.retryInitIfActive();
            }
        } catch (Throwable t) {
            Log.w(TAG, "ensureXrealUsbPermissionsAndRetry notice: " + t.getMessage());
        }
    }

    private void handleCycleGlassesDisplayMode() {
        Display ext = StarHandEntryActivity.findBestExternalXrealDisplay(this);
        int nextMode = XrDeviceCompat.cycleGlassesDisplayMode(this, ext);
        updateDisplayModeButtonLabel();
        StarHandGlassActivity.refreshDisplayModeIfActive();
        if (mGlassPresentation != null && mGlassPresentation.isShowing()) {
            mGlassPresentation.reapplyDisplayMode();
        }
        Toast.makeText(this, XrI18n.getDisplayModeSwitchedToast(XrI18n.getLang(this), nextMode),
                Toast.LENGTH_SHORT).show();
    }

    private void handleOpenLanguageSelector() {
        XrI18n.showLanguagePickerDialog(this, (newLang, newCode) -> {
            // 1. Live-reload 3D Spatial Hologram UI textures on active OpenGL surface (<50ms, zero interruption!)
            StarHandGlassActivity.reloadLocalizedTexturesIfActive();
            if (mGlassPresentation != null && mGlassPresentation.isShowing()) {
                mGlassPresentation.reloadLocalizedTextures();
            }
            if (mMirrorGlView != null && StarHandNative.isLoaded()) {
                mMirrorGlView.queueEvent(() -> StarHandNative.reloadLocalizedUiTextures(StarHandMrControlActivity.this));
            }
            // 2. Rebuild Phone Companion panels in-place without disturbing mMirrorGlView!
            mLastDetailBtnMode = -1;
            mLastLaunchBtnMode = -1;
            mLastMoonBtnMode = -1;
            mLastTokyoBtnMode = -1;
            mLastLunarEngineMode = -1;
            mLastStatusText = "";
            if (mRootFrame != null) {
                if (mCompanionPanel != null) {
                    mRootFrame.removeView(mCompanionPanel);
                    mCompanionPanel = null;
                }
                if (mMirrorMiniBar != null) {
                    mRootFrame.removeView(mMirrorMiniBar);
                    mMirrorMiniBar = null;
                }
            }
            populateCompanionPanelsIntoRoot();
            syncMirrorOverlayVisibility();
            syncMoonButtonVisualState();
        });
    }

    private void setMirrorDirectRenderMode(boolean enable) {
        if (mMirrorDirectRenderActive == enable && (enable ? (mMirrorGlView != null) : (mMirrorGlView == null))) {
            return;
        }
        mMirrorDirectRenderActive = enable;
        if (enable) {
            if (mMirrorGlView == null && mRootFrame != null) {
                GLSurfaceView glv = new GLSurfaceView(this);
                glv.setEGLContextClientVersion(3);
                glv.setEGLConfigChooser(8, 8, 8, 8, 24, 8);
                glv.setPreserveEGLContextOnPause(true);
                glv.setRenderer(new GLSurfaceView.Renderer() {
                    @Override
                    public void onSurfaceCreated(GL10 gl, EGLConfig config) {
                        if (StarHandNative.isLoaded()) {
                            int dm = XrDeviceCompat.getEffectiveGlassesDisplayMode(StarHandMrControlActivity.this, null);
                            StarHandNative.nativeSetPerfLiteMode(XrDeviceCompat.shouldEnablePerfLiteMode(StarHandMrControlActivity.this));
                            StarHandNative.nativeSetStereoDisplayMode(dm);
                            String sp = StarHandNative.getServiceParamsCached();
                            StarHandNative.nativeOnSurfaceCreated(StarHandMrControlActivity.this, sp);
                            StarHandNative.generateAndUploadTextures(StarHandMrControlActivity.this);
                            StarHandNative.nativeInitSession(StarHandMrControlActivity.this, sp);
                        }
                    }

                    @Override
                    public void onSurfaceChanged(GL10 gl, int width, int height) {
                        if (width > 0 && height > 0) {
                            mMirrorSurfaceW = width;
                            mMirrorSurfaceH = height;
                        }
                    }

                    @Override
                    public void onDrawFrame(GL10 gl) {
                        if (!StarHandNative.isLoaded()) return;
                        Context appCtx = getApplicationContext();
                        StarHandNative.nativeRenderStereoFrame(mMirrorSurfaceW, mMirrorSurfaceH);
                        StarHandNative.pollAndHandleMoonAudio(appCtx);
                        StarHandNative.pollAndSaveScreenshotIfReady(appCtx, null);
                        int ev = StarHandNative.nativePollPendingEvent();
                        if (ev != 0) {
                            StarHandNative.dispatchLocalFeedback(appCtx, ev);
                        }
                    }
                });
                glv.setRenderMode(GLSurfaceView.RENDERMODE_CONTINUOUSLY);
                glv.setOnTouchListener(this::handleTrackpadTouch);
                mMirrorGlView = glv;
                mRootFrame.addView(glv, 0, new FrameLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            }
            mMirrorOverlayExpanded = false;
            syncMirrorOverlayVisibility();
        } else {
            if (mMirrorGlView != null && mRootFrame != null) {
                try { mMirrorGlView.onPause(); } catch (Throwable ignored) {}
                mRootFrame.removeView(mMirrorGlView);
                mMirrorGlView = null;
            }
            if (mCompanionPanel != null) {
                mCompanionPanel.setVisibility(View.VISIBLE);
                mCompanionPanel.setBackgroundColor(Color.parseColor("#0D051F"));
            }
            if (mMirrorMiniBar != null) {
                mMirrorMiniBar.setVisibility(View.GONE);
            }
        }
        if (mMirrorToggleBtn != null) {
            mMirrorToggleBtn.setText(XrI18n.getMirrorToggleBtn(XrI18n.getLang(this), mMirrorDirectRenderActive));
        }
    }

    private void syncMirrorOverlayVisibility() {
        if (!mMirrorDirectRenderActive) return;
        if (mCompanionPanel != null) {
            if (mMirrorOverlayExpanded) {
                mCompanionPanel.setVisibility(View.VISIBLE);
                mCompanionPanel.setBackgroundColor(Color.argb(215, 13, 5, 31));
            } else {
                mCompanionPanel.setVisibility(View.GONE);
            }
        }
        if (mMirrorMiniBar != null) {
            mMirrorMiniBar.setVisibility(View.VISIBLE);
        }
    }

    private void triggerPhoneOrGlassesScreenshotToAlbum() {
        final Context appCtx = getApplicationContext();
        if (!StarHandNative.isLoaded()) {
            StarHandNative.captureWindowToSystemAlbum(this, getWindow(), null);
            return;
        }
        ensureGlassDisplayReadyIfNotShowing();
        boolean glActive = StarHandGlassActivity.isShowingOnGlasses()
                || isPresentationShowingOnGlasses()
                || mMirrorDirectRenderActive;
        if (!glActive) {
            StarHandNative.captureWindowToSystemAlbum(this, getWindow(),
                    mMirrorDirectRenderActive ? mMirrorMiniBar : null);
            return;
        }
        StarHandNative.triggerScreenshotCapture((albumTarget, w, h) ->
                Toast.makeText(appCtx,
                        XrI18n.getScreenshotSavedToast(XrI18n.getLang(appCtx), w, h, albumTarget),
                        Toast.LENGTH_SHORT).show());
        StarHandNative.dispatchLocalFeedback(appCtx, (8 << 8) | 30);
        // Safety fallback: if external glasses screen is asleep and no GL frame consumes within 1.2s,
        // automatically capture the active phone window to System Album so the button always works!
        mHandler.postDelayed(() -> {
            if (!isFinishing() && StarHandNative.cancelUnconsumedScreenshotRequest()) {
                StarHandNative.captureWindowToSystemAlbum(StarHandMrControlActivity.this, getWindow(),
                        mMirrorDirectRenderActive ? mMirrorMiniBar : null);
            }
        }, 1200L);
    }

    private void buildCompanionUi() {
        mRootFrame = new FrameLayout(this);
        mRootFrame.setBackgroundColor(Color.BLACK);
        populateCompanionPanelsIntoRoot();
        setContentView(mRootFrame);
    }

    private void populateCompanionPanelsIntoRoot() {
        final int lang = XrI18n.getLang(this);

        LinearLayout root = new LinearLayout(this);
        mCompanionPanel = root;
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.parseColor("#0D051F"));
        int pad = dp(12);
        root.setPadding(pad, dp(12), pad, dp(8));

        // Header Row: Localized Title + 6-Language Switcher Pill ("🌐 简中 / 繁中 / EN / 日本語 / FR / 한국어")
        LinearLayout headerRow = new LinearLayout(this);
        headerRow.setOrientation(LinearLayout.HORIZONTAL);
        headerRow.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams hdrLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        hdrLp.bottomMargin = dp(4);
        headerRow.setLayoutParams(hdrLp);

        TextView title = new TextView(this);
        title.setText(XrI18n.getConsoleTitle(lang));
        title.setTextColor(Color.parseColor("#54F6FF"));
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14.5f);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        LinearLayout.LayoutParams titleLp = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1.0f);
        title.setLayoutParams(titleLp);
        headerRow.addView(title);

        Button btnLang = createStyledButton(XrI18n.getLangShortPill(this), "#C084FF");
        btnLang.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.2f);
        btnLang.setPadding(dp(9), dp(2), dp(9), dp(2));
        LinearLayout.LayoutParams langLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(30));
        btnLang.setLayoutParams(langLp);
        btnLang.setOnClickListener(v -> handleOpenLanguageSelector());
        headerRow.addView(btnLang);

        root.addView(headerRow);

        // Prominent 2-Button Feedback & Troubleshooting Bar: Copy Log + Save Screenshot to Album
        LinearLayout feedbackRow = new LinearLayout(this);
        feedbackRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams fbLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(38));
        fbLp.bottomMargin = dp(4);
        feedbackRow.setLayoutParams(fbLp);

        Button btnCopyDiag = createStyledButton(XrI18n.getCopyLogBtn(lang, false), "#FFD458");
        btnCopyDiag.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        GradientDrawable diagCardBg = new GradientDrawable();
        diagCardBg.setColor(Color.parseColor("#2A1E10"));
        diagCardBg.setCornerRadius(dp(10));
        diagCardBg.setStroke(dp(1), Color.parseColor("#FFD458"));
        btnCopyDiag.setBackground(diagCardBg);
        btnCopyDiag.setTextColor(Color.parseColor("#FFF0B8"));
        LinearLayout.LayoutParams diagLp = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1.0f);
        diagLp.rightMargin = dp(4);
        btnCopyDiag.setLayoutParams(diagLp);
        btnCopyDiag.setOnClickListener(v -> XrDiagnosticLogger.collectAndExportAsync(this));
        feedbackRow.addView(btnCopyDiag);

        Button btnShotAlbum = createStyledButton(XrI18n.getSaveShotBtn(lang, false), "#58FFB2");
        btnShotAlbum.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        GradientDrawable shotCardBg = new GradientDrawable();
        shotCardBg.setColor(Color.parseColor("#102E24"));
        shotCardBg.setCornerRadius(dp(10));
        shotCardBg.setStroke(dp(1), Color.parseColor("#58FFB2"));
        btnShotAlbum.setBackground(shotCardBg);
        btnShotAlbum.setTextColor(Color.parseColor("#D4FFEC"));
        LinearLayout.LayoutParams bShotLp = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1.0f);
        btnShotAlbum.setLayoutParams(bShotLp);
        btnShotAlbum.setOnClickListener(v -> triggerPhoneOrGlassesScreenshotToAlbum());
        feedbackRow.addView(btnShotAlbum);

        root.addView(feedbackRow);

        // Top System Action Row (Rebind + Touch Web + Exit to AR)
        LinearLayout topSysRow = new LinearLayout(this);
        topSysRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams brLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(36));
        brLp.bottomMargin = dp(3);
        topSysRow.setLayoutParams(brLp);

        Button btnRebind = createStyledButton(XrI18n.getRebindBtn(lang), "#46F098");
        LinearLayout.LayoutParams b1Lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1.05f);
        b1Lp.rightMargin = dp(4);
        btnRebind.setLayoutParams(b1Lp);
        btnRebind.setOnClickListener(v -> {
            mLastLaunchedDisplayId = -1;
            mBalFallbackLatched = false;
            syncSensorAndExtGlassesFlag();
            ensureGlassActivityOnExternalDisplay(true);
            if (StarHandNative.isLoaded()) {
                StarHandNative.nativeTriggerAction(39);
            }
            StarHandGlassActivity.retryInitIfActive();
        });
        topSysRow.addView(btnRebind);

        Button btnWeb = createStyledButton(XrI18n.getTouchModeBtn(lang), "#98B8FF");
        LinearLayout.LayoutParams b2Lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 0.95f);
        b2Lp.rightMargin = dp(4);
        btnWeb.setLayoutParams(b2Lp);
        btnWeb.setOnClickListener(v -> {
            Intent wi = new Intent(this, MainActivity.class);
            wi.putExtra("force_web_mode", true);
            startActivity(wi);
        });
        topSysRow.addView(btnWeb);

        Button btnExit = createStyledButton(XrI18n.getExitArBtn(lang), "#FF5874");
        LinearLayout.LayoutParams b3Lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 0.95f);
        btnExit.setLayoutParams(b3Lp);
        btnExit.setOnClickListener(v -> StarHandGlassActivity.finishGlassSessionAndReturnToAr(StarHandMrControlActivity.this));
        topSysRow.addView(btnExit);

        root.addView(topSysRow);

        // Multi-Glasses Display Mode & Mirroring Direct-Render Fallback Row
        LinearLayout compatRow = new LinearLayout(this);
        compatRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams crLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(36));
        crLp.bottomMargin = dp(3);
        compatRow.setLayoutParams(crLp);

        mDisplayModeBtn = createStyledButton(XrI18n.getDisplayModeShortLabel(lang, 0), "#54F6FF");
        mDisplayModeBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.4f);
        LinearLayout.LayoutParams dmLp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1.45f);
        dmLp.rightMargin = dp(4);
        mDisplayModeBtn.setLayoutParams(dmLp);
        mDisplayModeBtn.setOnClickListener(v -> handleCycleGlassesDisplayMode());
        compatRow.addView(mDisplayModeBtn);

        mMirrorToggleBtn = createStyledButton(XrI18n.getMirrorToggleBtn(lang, mMirrorDirectRenderActive), "#B898FF");
        mMirrorToggleBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.4f);
        LinearLayout.LayoutParams mrLp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1.0f);
        mMirrorToggleBtn.setLayoutParams(mrLp);
        mMirrorToggleBtn.setOnClickListener(v -> setMirrorDirectRenderMode(!mMirrorDirectRenderActive));
        compatRow.addView(mMirrorToggleBtn);

        root.addView(compatRow);
        updateDisplayModeButtonLabel();

        // Lunar Surface Destination & Immersive Triangle UI Toggle Bar
        LinearLayout destRow = new LinearLayout(this);
        destRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams drLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(38));
        drLp.bottomMargin = dp(3);
        destRow.setLayoutParams(drLp);

        String[] destLabels = XrI18n.getDestBarLabels(lang);
        String[] destColors = {"#58D8FF", "#72C8FF", "#FFE8A2", "#FFA85C", "#D8B4FF"};
        int[] destActions   = {11, 13, 12, 36, 10};
        for (int d = 0; d < destLabels.length; d++) {
            final int actId = destActions[d];
            Button db = createStyledButton(destLabels[d], destColors[d]);
            db.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.2f);
            db.setPadding(dp(2), 0, dp(2), 0);
            if (d == 0) mDetailDestBtn = db;
            else if (d == 1) mLaunchDestBtn = db;
            else if (d == 2) mMoonDestBtn = db;
            else if (d == 3) mTokyoDestBtn = db;
            LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1.0f);
            if (d < destLabels.length - 1) dlp.rightMargin = dp(3);
            db.setLayoutParams(dlp);
            db.setOnClickListener(v -> {
                if (!StarHandNative.isLoaded()) return;
                ensureGlassDisplayReadyIfNotShowing();
                int curMode = StarHandNative.nativeGetSceneMode();
                if (actId == 11) {
                    StarHandNative.nativeTriggerAction(curMode == 2 ? 21 : 20);
                    syncMoonButtonVisualState();
                    StarHandNative.pollAndHandleMoonAudio(getApplicationContext());
                    StarHandNative.dispatchLocalFeedback(getApplicationContext(), (2 << 8) | 11);
                } else if (actId == 13) {
                    StarHandNative.nativeTriggerAction(curMode == 3 ? 30 : 25);
                    syncMoonButtonVisualState();
                    StarHandNative.pollAndHandleMoonAudio(getApplicationContext());
                    StarHandNative.dispatchLocalFeedback(getApplicationContext(), (2 << 8) | 13);
                } else if (actId == 12) {
                    StarHandNative.nativeTriggerAction(curMode == 1 ? 15 : 14);
                    syncMoonButtonVisualState();
                    StarHandNative.pollAndHandleMoonAudio(getApplicationContext());
                    StarHandNative.dispatchLocalFeedback(getApplicationContext(), (8 << 8) | 12);
                } else if (actId == 36) {
                    StarHandNative.nativeTriggerAction(curMode == 4 ? 38 : 37);
                    syncMoonButtonVisualState();
                    StarHandNative.pollAndHandleMoonAudio(getApplicationContext());
                    StarHandNative.dispatchLocalFeedback(getApplicationContext(), (2 << 8) | 36);
                } else {
                    StarHandNative.nativeTriggerAction(actId);
                    syncMoonButtonVisualState();
                    StarHandNative.pollAndHandleMoonAudio(getApplicationContext());
                    StarHandNative.dispatchLocalFeedback(getApplicationContext(), (2 << 8) | actId);
                }
            });
            destRow.addView(db);
        }
        root.addView(destRow);

        // Lunar Ground Quality Switch (or Pre-Flight Checklist Button when in Earth Launch!)
        LinearLayout gsRow = new LinearLayout(this);
        gsRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams gsLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(36));
        gsLp.bottomMargin = dp(3);
        gsRow.setLayoutParams(gsLp);

        mLunarEngineBtn = createStyledButton(XrI18n.getLunarEngineBtnLabel(lang, 1), "#46F098");
        LinearLayout.LayoutParams geLp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1.45f);
        geLp.rightMargin = dp(4);
        mLunarEngineBtn.setLayoutParams(geLp);
        mLunarEngineBtn.setOnClickListener(v -> {
            if (!StarHandNative.isLoaded()) return;
            ensureGlassDisplayReadyIfNotShowing();
            if (StarHandNative.nativeGetSceneMode() == 3) {
                StarHandNative.nativeTriggerAction(26);
                syncMoonButtonVisualState();
                StarHandNative.dispatchLocalFeedback(getApplicationContext(), (6 << 8) | 2);
            } else {
                StarHandNative.nativeTriggerAction(16);
                syncMoonButtonVisualState();
                StarHandNative.pollAndHandleMoonAudio(getApplicationContext());
                StarHandNative.dispatchLocalFeedback(getApplicationContext(), (8 << 8) | 16);
            }
        });
        gsRow.addView(mLunarEngineBtn);

        Button btnImportSplat = createStyledButton(XrI18n.getImport3dgsBtn(lang), "#48F8FF");
        LinearLayout.LayoutParams giLp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1.05f);
        giLp.rightMargin = dp(4);
        btnImportSplat.setLayoutParams(giLp);
        btnImportSplat.setOnClickListener(v -> openGaussianSplatFilePicker());
        gsRow.addView(btnImportSplat);

        Button btnFlipSplat = createStyledButton(XrI18n.t(lang, "🔄翻转", "🔄翻轉", "🔄Flip", "🔄反転", "🔄Flip", "🔄반전"), "#A6E2FF");
        LinearLayout.LayoutParams gfLp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 0.72f);
        gfLp.rightMargin = dp(4);
        btnFlipSplat.setLayoutParams(gfLp);
        btnFlipSplat.setOnClickListener(v -> {
            if (!StarHandNative.isLoaded()) return;
            StarHandNative.nativeTriggerAction(18);
            StarHandNative.dispatchLocalFeedback(getApplicationContext(), (2 << 8) | 18);
        });
        gsRow.addView(btnFlipSplat);

        Button btnScaleSplat = createStyledButton(XrI18n.t(lang, "🔍比例", "🔍比例", "🔍Scale", "🔍倍率", "🔍Éch.", "🔍배율"), "#A6E2FF");
        LinearLayout.LayoutParams gscLp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 0.72f);
        btnScaleSplat.setLayoutParams(gscLp);
        btnScaleSplat.setOnClickListener(v -> {
            if (!StarHandNative.isLoaded()) return;
            StarHandNative.nativeTriggerAction(19);
            StarHandNative.dispatchLocalFeedback(getApplicationContext(), (2 << 8) | 19);
        });
        gsRow.addView(btnScaleSplat);

        root.addView(gsRow);
        syncMoonButtonVisualState();

        // 11 Spatial Action Buttons (4 rows x 3 cols; Solar Flare slot 1 removed, Orb Morph spans 2 cols)
        GridLayout grid = new GridLayout(this);
        grid.setColumnCount(3);
        String[] labels = XrI18n.getGridButtonLabels(lang, mHandVisMode);
        for (int i = 0; i < labels.length; i++) {
            if (i == 1) continue; // Solar Flare removed per user request
            final int idx = i;
            String stroke = (i == 4 || i == 5) ? "#FFA630" : (i == 3 ? "#D078FF" : "#36E8FF");
            final Button btn = createStyledButton(labels[i], stroke);
            GridLayout.LayoutParams glp = new GridLayout.LayoutParams();
            glp.width = 0;
            glp.height = dp(38);
            int colSpan = (i == 0) ? 2 : 1;
            glp.columnSpec = GridLayout.spec(GridLayout.UNDEFINED, colSpan, (float) colSpan);
            glp.setMargins(dp(3), dp(2), dp(3), dp(2));
            btn.setLayoutParams(glp);
            btn.setOnClickListener(v -> {
                if (!StarHandNative.isLoaded()) return;
                ensureGlassDisplayReadyIfNotShowing();
                switch (idx) {
                    case 0: StarHandNative.nativeTriggerAction(0); break;
                    case 1: StarHandNative.nativeTriggerAction(1); break;
                    case 2: StarHandNative.nativeTriggerAction(2); break;
                    case 3: StarHandNative.nativeTriggerAction(3); break;
                    case 4: StarHandNative.nativeTriggerAction(4); break;
                    case 5:
                        mHandVisMode = (mHandVisMode + 1) % 3;
                        StarHandNative.nativeSetHandVisMode(mHandVisMode);
                        btn.setText(XrI18n.getHandVisLabel(XrI18n.getLang(StarHandMrControlActivity.this), mHandVisMode));
                        break;
                    case 6: StarHandNative.nativeSelectBodyDelta(-1); break;
                    case 7: StarHandNative.nativeSelectBodyDelta(1); break;
                    case 8: StarHandNative.nativeTriggerAction(7); break;
                    case 9: StarHandNative.nativeTriggerAction(5); break;
                    case 10: StarHandNative.nativeTriggerAction(6); break;
                    case 11: StarHandNative.nativeTriggerAction(9); break;
                }
                syncMoonButtonVisualState();
                StarHandNative.pollAndHandleMoonAudio(getApplicationContext());
                StarHandNative.dispatchLocalFeedback(getApplicationContext(), (2 << 8) | idx);
            });
            grid.addView(btn);
        }
        root.addView(grid);

        // Live Telemetry Status Box
        mStatusView = new TextView(this);
        mStatusView.setText(XrI18n.getInitialStatusConnecting(lang));
        mStatusView.setTextColor(Color.parseColor("#FFE27A"));
        mStatusView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        mStatusView.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        mStatusView.setPadding(dp(10), dp(6), dp(10), dp(6));
        LinearLayout.LayoutParams stLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        stLp.topMargin = dp(4);
        mStatusView.setLayoutParams(stLp);
        GradientDrawable statusBg = new GradientDrawable();
        statusBg.setColor(Color.parseColor("#1B0E38"));
        statusBg.setCornerRadius(dp(10));
        statusBg.setStroke(dp(1), Color.parseColor("#9D5CFF"));
        mStatusView.setBackground(statusBg);
        root.addView(mStatusView);

        // Bare-Hand 3D Gesture & Gamepad Cheat Sheet
        TextView sub = new TextView(this);
        sub.setText(XrI18n.getGestureCheatSheet(lang));
        sub.setTextColor(Color.parseColor("#D5C8FA"));
        sub.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.5f);
        sub.setLineSpacing(dp(2), 1.0f);
        sub.setPadding(0, dp(3), 0, dp(2));
        root.addView(sub);

        // Multi-touch 3D Trackpad Area
        FrameLayout trackpad = new FrameLayout(this);
        LinearLayout.LayoutParams tpLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1.0f);
        tpLp.topMargin = dp(4);
        tpLp.bottomMargin = dp(2);
        trackpad.setLayoutParams(tpLp);

        GradientDrawable tpBg = new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{Color.parseColor("#1A0D36"), Color.parseColor("#0B071C")});
        tpBg.setCornerRadius(dp(16));
        tpBg.setStroke(dp(2), Color.parseColor("#38F6FF"));
        trackpad.setBackground(tpBg);

        TextView tpHint = new TextView(this);
        tpHint.setGravity(Gravity.CENTER);
        tpHint.setText(XrI18n.getTrackpadHint(lang));
        tpHint.setTextColor(Color.parseColor("#8ED8F8"));
        tpHint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.2f);
        tpHint.setPadding(dp(8), dp(4), dp(8), dp(4));
        trackpad.addView(tpHint, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        trackpad.setOnTouchListener(this::handleTrackpadTouch);
        root.addView(trackpad);

        mRootFrame.addView(root, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        // Floating Mini Top-Right Bar for Same-Screen Mirroring Direct Render Fallback Mode
        mMirrorMiniBar = new LinearLayout(this);
        mMirrorMiniBar.setOrientation(LinearLayout.HORIZONTAL);
        mMirrorMiniBar.setVisibility(View.GONE);
        FrameLayout.LayoutParams miniLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(34), Gravity.TOP | Gravity.END);
        miniLp.topMargin = dp(12);
        miniLp.rightMargin = dp(12);
        mMirrorMiniBar.setLayoutParams(miniLp);

        Button miniPanelBtn = createStyledButton(XrI18n.getMirrorMiniPanelBtn(lang, mMirrorOverlayExpanded), "#54F6FF");
        miniPanelBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.8f);
        miniPanelBtn.setPadding(dp(7), 0, dp(7), 0);
        LinearLayout.LayoutParams mpLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT);
        mpLp.rightMargin = dp(4);
        miniPanelBtn.setLayoutParams(mpLp);
        miniPanelBtn.setOnClickListener(v -> {
            mMirrorOverlayExpanded = !mMirrorOverlayExpanded;
            miniPanelBtn.setText(XrI18n.getMirrorMiniPanelBtn(XrI18n.getLang(this), mMirrorOverlayExpanded));
            syncMirrorOverlayVisibility();
        });
        mMirrorMiniBar.addView(miniPanelBtn);

        Button miniModeBtn = createStyledButton("👓 3D/2D", "#46F098");
        miniModeBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.8f);
        miniModeBtn.setPadding(dp(6), 0, dp(6), 0);
        LinearLayout.LayoutParams mmLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT);
        mmLp.rightMargin = dp(4);
        miniModeBtn.setLayoutParams(mmLp);
        miniModeBtn.setOnClickListener(v -> handleCycleGlassesDisplayMode());
        mMirrorMiniBar.addView(miniModeBtn);

        Button miniShotBtn = createStyledButton(XrI18n.getSaveShotBtn(lang, true), "#58FFB2");
        miniShotBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.8f);
        miniShotBtn.setPadding(dp(6), 0, dp(6), 0);
        LinearLayout.LayoutParams msLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT);
        msLp.rightMargin = dp(4);
        miniShotBtn.setLayoutParams(msLp);
        miniShotBtn.setOnClickListener(v -> triggerPhoneOrGlassesScreenshotToAlbum());
        mMirrorMiniBar.addView(miniShotBtn);

        Button miniDiagBtn = createStyledButton(XrI18n.getCopyLogBtn(lang, true), "#FFD458");
        miniDiagBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.8f);
        miniDiagBtn.setPadding(dp(6), 0, dp(6), 0);
        LinearLayout.LayoutParams mdLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT);
        mdLp.rightMargin = dp(4);
        miniDiagBtn.setLayoutParams(mdLp);
        miniDiagBtn.setOnClickListener(v -> XrDiagnosticLogger.collectAndExportAsync(this));
        mMirrorMiniBar.addView(miniDiagBtn);

        Button miniLangBtn = createStyledButton(XrI18n.getLangShortPill(this), "#C084FF");
        miniLangBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.8f);
        miniLangBtn.setPadding(dp(6), 0, dp(6), 0);
        miniLangBtn.setLayoutParams(new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT));
        miniLangBtn.setOnClickListener(v -> handleOpenLanguageSelector());
        mMirrorMiniBar.addView(miniLangBtn);

        mRootFrame.addView(mMirrorMiniBar);
    }

    private boolean handleTrackpadTouch(View v, MotionEvent ev) {
        if (!StarHandNative.isLoaded()) return true;
        float w = Math.max(1f, v.getWidth());
        float h = Math.max(1f, v.getHeight());
        int count = ev.getPointerCount();
        int act = ev.getActionMasked();

        if (act == MotionEvent.ACTION_POINTER_DOWN && count >= 2) {
            float dx = ev.getX(0) - ev.getX(1);
            float dy = ev.getY(0) - ev.getY(1);
            mPinchStartSpan = (float) Math.hypot(dx, dy);
            return true;
        }
        if (act == MotionEvent.ACTION_MOVE && count >= 2) {
            float dx = ev.getX(0) - ev.getX(1);
            float dy = ev.getY(0) - ev.getY(1);
            float span = (float) Math.hypot(dx, dy);
            if (mPinchStartSpan > 12f && span > 12f) {
                float ratio = span / mPinchStartSpan;
                mPinchStartSpan = span;
                StarHandNative.nativeAdjustOrbScale(ratio);
            }
            return true;
        }
        if (act == MotionEvent.ACTION_POINTER_UP) {
            mPinchStartSpan = 0f;
            if (count - 1 >= 1) {
                int rem = (ev.getActionIndex() == 0) ? 1 : 0;
                mLastTouchX = ev.getX(rem);
                mLastTouchY = ev.getY(rem);
            }
            return true;
        }

        float nx = (ev.getX() / w) * 2.0f - 1.0f;
        float ny = 1.0f - (ev.getY() / h) * 2.0f;
        if (act == MotionEvent.ACTION_DOWN) {
            mLastTouchX = ev.getX();
            mLastTouchY = ev.getY();
            long now = System.currentTimeMillis();
            if (now - mLastTapMs < 300L) {
                StarHandNative.nativeTriggerAction(7);
                StarHandNative.dispatchLocalFeedback(getApplicationContext(), (6 << 8) | 3);
            }
            mLastTapMs = now;
            StarHandNative.nativeOnTouchpad(0, nx, ny, 0f, 0f);
        } else if (act == MotionEvent.ACTION_MOVE) {
            float dx = (ev.getX() - mLastTouchX) / w;
            float dy = (ev.getY() - mLastTouchY) / h;
            mLastTouchX = ev.getX();
            mLastTouchY = ev.getY();
            StarHandNative.nativeOnTouchpad(2, nx, ny, dx, dy);
        } else if (act == MotionEvent.ACTION_UP || act == MotionEvent.ACTION_CANCEL) {
            mPinchStartSpan = 0f;
            StarHandNative.nativeOnTouchpad(1, nx, ny, 0f, 0f);
        }
        return true;
    }

    private void openGaussianSplatFilePicker() {
        try {
            Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            pick.addCategory(Intent.CATEGORY_OPENABLE);
            pick.setType("*/*");
            startActivityForResult(Intent.createChooser(pick, "选择 3D 高斯泼溅 (.ply / .splat) 场景文件"), REQ_IMPORT_SPLAT);
        } catch (Throwable t) {
            Log.e(TAG, "openGaussianSplatFilePicker failed", t);
            Toast.makeText(this, "无法打开文件选择器: " + t.getMessage(), Toast.LENGTH_SHORT).show();
        }
    }

    private String queryDisplayName(Uri uri) {
        if (uri == null) return "";
        try (Cursor c = getContentResolver().query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                String n = c.getString(0);
                if (n != null) return n;
            }
        } catch (Throwable ignored) {
        }
        String last = uri.getLastPathSegment();
        return last != null ? last : "";
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQ_IMPORT_SPLAT && resultCode == Activity.RESULT_OK && data != null && data.getData() != null) {
            final Uri uri = data.getData();
            final String dispName = queryDisplayName(uri).toLowerCase();
            final String ext = dispName.endsWith(".splat") ? ".splat" : ".ply";
            Toast.makeText(this, "⏳ 正在高速加载 3DGS 高斯场景 (" + dispName + ")...", Toast.LENGTH_SHORT).show();

            final Context appCtx = getApplicationContext();
            new Thread(() -> {
                try {
                    File splatDir = new File(appCtx.getFilesDir(), "splats");
                    if (!splatDir.exists()) splatDir.mkdirs();
                    File destFile = new File(splatDir, "imported_scene" + ext);
                    try (InputStream is = appCtx.getContentResolver().openInputStream(uri);
                         FileOutputStream fos = new FileOutputStream(destFile)) {
                        if (is == null) throw new IllegalStateException("无法读取所选文件流");
                        byte[] buf = new byte[262144];
                        int n;
                        while ((n = is.read(buf)) > 0) {
                            fos.write(buf, 0, n);
                        }
                        fos.flush();
                    }
                    final int count = StarHandNative.nativeLoadGaussianSplatFile(destFile.getAbsolutePath());
                    if (count > 0) {
                        SharedPreferences sp = appCtx.getSharedPreferences(PREFS_SPLAT, Context.MODE_PRIVATE);
                        sp.edit().putString(KEY_LAST_SPLAT_PATH, destFile.getAbsolutePath()).apply();
                    }
                    mHandler.post(() -> {
                        if (count > 0) {
                            ensureGlassDisplayReadyIfNotShowing();
                            StarHandNative.nativeTriggerAction(17);
                            syncMoonButtonVisualState();
                            StarHandNative.pollAndHandleMoonAudio(appCtx);
                            Toast.makeText(appCtx,
                                    String.format("✅ 已加载 %.1f 万高斯点！已在眼镜开启 3DGS 空间", count / 10000f),
                                    Toast.LENGTH_LONG).show();
                        } else {
                            Toast.makeText(appCtx,
                                    "⚠️ 解析失败 (错误码 " + count + ")，请选择有效的 3DGS .ply 或 .splat 文件",
                                    Toast.LENGTH_LONG).show();
                        }
                    });
                } catch (Throwable t) {
                    Log.e(TAG, "Import 3DGS failed", t);
                    mHandler.post(() -> Toast.makeText(appCtx, "导入失败: " + t.getMessage(), Toast.LENGTH_LONG).show());
                }
            }, "StarHand-3DGS-Import").start();
        }
    }

    private void preloadSavedOrDroppedSplatAsync() {
        if (sPreloadAttempted) return;
        sPreloadAttempted = true;
        final Context appCtx = getApplicationContext();
        new Thread(() -> {
            try {
                File extDir = appCtx.getExternalFilesDir("splats");
                if (extDir != null && !extDir.exists()) {
                    extDir.mkdirs();
                }
                File candidate = null;
                if (extDir != null && extDir.isDirectory()) {
                    File[] files = extDir.listFiles();
                    if (files != null) {
                        for (File f : files) {
                            if (f != null && f.isFile() && f.length() > 64) {
                                String nm = f.getName().toLowerCase();
                                if (nm.endsWith(".ply") || nm.endsWith(".splat")) {
                                    candidate = f;
                                    break;
                                }
                            }
                        }
                    }
                }
                if (candidate == null) {
                    SharedPreferences sp = appCtx.getSharedPreferences(PREFS_SPLAT, Context.MODE_PRIVATE);
                    String saved = sp.getString(KEY_LAST_SPLAT_PATH, "");
                    if (saved != null && !saved.isEmpty()) {
                        File sf = new File(saved);
                        if (sf.isFile() && sf.length() > 64) {
                            candidate = sf;
                        }
                    }
                }
                if (candidate != null && StarHandNative.isLoaded()) {
                    int n = StarHandNative.nativeLoadGaussianSplatFile(candidate.getAbsolutePath());
                    Log.i(TAG, "Preloaded saved/dropped 3DGS scene (" + candidate.getName() + "): count=" + n);
                }
            } catch (Throwable t) {
                Log.w(TAG, "preloadSavedOrDroppedSplatAsync notice: " + t.getMessage());
            }
        }, "StarHand-3DGS-Preload").start();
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
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (mMirrorDirectRenderActive && mMirrorOverlayExpanded) {
            mMirrorOverlayExpanded = false;
            syncMirrorOverlayVisibility();
            return;
        }
        StarHandGlassActivity.finishGlassSessionAndReturnToAr(this);
    }

    private Button createStyledButton(String text, String strokeHex) {
        Button b = new Button(this);
        b.setAllCaps(false);
        b.setText(text);
        b.setTextColor(Color.WHITE);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.2f);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(Color.parseColor("#1D103D"));
        bg.setCornerRadius(dp(10));
        bg.setStroke(dp(1), Color.parseColor(strokeHex));
        b.setBackground(bg);
        return b;
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private void dismissPresentationCleanly() {
        mHandler.removeCallbacks(mBalWatchdogTask);
        if (mGlassPresentation != null) {
            try {
                if (mGlassPresentation.isShowing()) mGlassPresentation.dismiss();
            } catch (Throwable ignored) {}
            mGlassPresentation = null;
        }
    }

    /**
     * Zero-focus-stealing guard: only mounts/starts secondary display if nothing is currently showing on glasses!
     */
    private void ensureGlassDisplayReadyIfNotShowing() {
        if (StarHandGlassActivity.isShowingOnGlasses()
                || isPresentationShowingOnGlasses()
                || mMirrorDirectRenderActive) {
            return;
        }
        ensureGlassActivityOnExternalDisplay(false);
    }

    private void mountOrRefreshPresentation(Display target) {
        if (target == null || !target.isValid()) return;
        int extId = target.getDisplayId();
        if (mGlassPresentation != null) {
            if (mGlassPresentation.isShowing() && mGlassPresentation.getDisplay() != null
                    && mGlassPresentation.getDisplay().getDisplayId() == extId) {
                return;
            }
            dismissPresentationCleanly();
        }
        mGlassPresentation = new StarHandGlassPresentation(this, target);
        mGlassPresentation.show();
        mLastLaunchedDisplayId = extId;
        Log.i(TAG, "[Presentation] Mounted StarHand Spatial MR Presentation on physical displayId=" + extId);
    }

    private void ensureGlassActivityOnExternalDisplay(boolean forceBringToFront) {
        if (isFinishing() || isDestroyed()) return;
        try {
            syncSensorAndExtGlassesFlag();
            Display target = StarHandEntryActivity.findBestExternalXrealDisplay(this);
            if (target == null || !target.isValid()) {
                dismissPresentationCleanly();
                // Same-Screen Mirroring Fallback (e.g. Samsung Galaxy Z Flip6: USB 0x3318 connected, DisplayCount==1)
                if (XrDeviceCompat.shouldUseMirroringDirectRenderFallback(this)) {
                    XrDeviceCompat.setLastRoutingModeDesc(
                            "同屏镜像直渲兜底: USB已连XREAL眼镜但无独立副屏 -> 主屏全屏直渲空间画面");
                    setMirrorDirectRenderMode(true);
                }
                return;
            }

            // Physical secondary glasses display is available -> disable single-screen mirroring fallback
            if (mMirrorDirectRenderActive) {
                setMirrorDirectRenderMode(false);
            }

            int extId = target.getDisplayId();

            // 1. Genuine XREAL Beam Pro: STRICTLY FORBIDDEN to startActivity on external display!
            //    Always mount TYPE_PRESENTATION onto physical glasses display from Display 0 Activity!
            if (XrDeviceCompat.isGenuineBeamPro()) {
                XrDeviceCompat.setLastRoutingModeDesc(
                        "BeamPro 正牌分流: Display 0 操控台 + 眼镜物理屏 Presentation (禁外部Activity防Sys2038)");
                mountOrRefreshPresentation(target);
                return;
            }

            // 2. If secondary GlassActivity is already showing, keep it undisturbed (zero focus stealing!)
            if (StarHandGlassActivity.isShowingOnGlasses()) {
                dismissPresentationCleanly();
                return;
            }

            // 3. Non-Beam Pro phone with Ported EvaPro Nebula (e.g. OnePlus 13):
            //    Try ActivityOptions.setLaunchDisplayId(extId) first to push LaunchSpaceAcrivity into onStop()
            //    (releasing USB Interface 2), and arm 800ms BAL watchdog to auto-fallback to Presentation!
            String sp = StarHandNative.getServiceParamsCached();
            boolean shouldTryExtActivity = !mBalFallbackLatched
                    && (XrDeviceCompat.hasPortedEvaNebulaInstalled(this) || (sp != null && !sp.isEmpty()));
            if (shouldTryExtActivity) {
                if (forceBringToFront || extId != mLastLaunchedDisplayId) {
                    mLastLaunchedDisplayId = extId;
                    try {
                        Intent gi = new Intent(this, StarHandGlassActivity.class);
                        if (sp != null && !sp.isEmpty()) {
                            gi.putExtra("common_service_params", sp);
                        }
                        gi.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK
                                | Intent.FLAG_ACTIVITY_REORDER_TO_FRONT
                                | Intent.FLAG_ACTIVITY_SINGLE_TOP);
                        ActivityOptions opts = ActivityOptions.makeBasic();
                        if (Build.VERSION.SDK_INT >= 26) {
                            opts.setLaunchDisplayId(extId);
                        }
                        startActivity(gi, opts.toBundle());
                        XrDeviceCompat.setLastRoutingModeDesc(
                                "移植Nebula手机分流: 副屏 GlassActivity 压栈释放USB + 800ms BAL 监控中");
                        armBalWatchdogIfNeeded();
                        return;
                    } catch (Throwable launchErr) {
                        Log.w(TAG, "[BAL-Fallback] Immediate GlassActivity launch exception -> falling back to Presentation: "
                                + launchErr.getMessage());
                        mBalFallbackLatched = true;
                    }
                } else {
                    // Launch already in flight within 800ms watchdog window
                    armBalWatchdogIfNeeded();
                    return;
                }
            }

            // 4. Direct-DP Phone or BAL-Fallback: Mount zero-permission Presentation on physical glasses display!
            if (!mBalFallbackLatched) {
                XrDeviceCompat.setLastRoutingModeDesc(
                        "直连DP双屏分流: Display 0 操控台 + 物理眼镜屏 Presentation");
            }
            mountOrRefreshPresentation(target);
        } catch (Throwable t) {
            Log.e(TAG, "ensureGlassActivityOnExternalDisplay failed", t);
            dismissPresentationCleanly();
        }
    }

    private static final class StarHandGlassPresentation extends Presentation implements GLSurfaceView.Renderer {
        private final StarHandMrControlActivity mHost;
        private GLSurfaceView mGlView;
        private int mSurfaceW = 3840;
        private int mSurfaceH = 1080;

        StarHandGlassPresentation(StarHandMrControlActivity host, Display display) {
            super(host, display, android.R.style.Theme_Black_NoTitleBar_Fullscreen);
            mHost = host;
        }

        void reapplyDisplayMode() {
            if (mHost == null) return;
            try {
                Display d = getDisplay();
                int modePref = XrDeviceCompat.getEffectiveGlassesDisplayMode(mHost, d);
                int[] wh = XrDeviceCompat.applySafeGlassesWindowAndSurfaceMode(
                        mHost, getWindow(), mGlView != null ? mGlView.getHolder() : null, d, modePref);
                mSurfaceW = wh[0];
                mSurfaceH = wh[1];
            } catch (Throwable ignored) {}
        }

        void reloadLocalizedTextures() {
            if (mGlView != null && mHost != null && StarHandNative.isLoaded()) {
                mGlView.queueEvent(() -> StarHandNative.reloadLocalizedUiTextures(mHost));
            }
        }

        @Override
        protected void onCreate(Bundle savedInstanceState) {
            super.onCreate(savedInstanceState);
            requestWindowFeature(Window.FEATURE_NO_TITLE);
            setCancelable(false);
            setCanceledOnTouchOutside(false);
            Window w = getWindow();
            if (w != null) {
                w.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
                        | WindowManager.LayoutParams.FLAG_FULLSCREEN
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                        | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS
                        | WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED
                        | WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL);
                w.getDecorView().setBackgroundColor(Color.BLACK);
            }
            mGlView = new GLSurfaceView(getContext());
            mGlView.setEGLContextClientVersion(3);
            mGlView.setEGLConfigChooser(8, 8, 8, 8, 24, 8);
            mGlView.setPreserveEGLContextOnPause(true);

            reapplyDisplayMode();

            mGlView.setRenderer(this);
            mGlView.setRenderMode(GLSurfaceView.RENDERMODE_CONTINUOUSLY);
            setContentView(mGlView);
            try {
                if (w != null) {
                    //noinspection deprecation
                    w.getDecorView().setSystemUiVisibility(
                            View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN);
                }
            } catch (Throwable ignored) {}
        }

        @Override
        public boolean dispatchKeyEvent(KeyEvent event) {
            if (mHost != null && XrGamepadController.handleKeyEvent(mHost, event)) {
                return true;
            }
            return super.dispatchKeyEvent(event);
        }

        @Override
        public boolean dispatchGenericMotionEvent(MotionEvent event) {
            if (mHost != null && XrGamepadController.handleGenericMotionEvent(mHost, event)) {
                return true;
            }
            return super.dispatchGenericMotionEvent(event);
        }

        @Override
        public void onSurfaceCreated(GL10 gl, EGLConfig config) {
            try {
                Thread.currentThread().setName("StarHand-PresGL");
                android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_URGENT_DISPLAY);
            } catch (Throwable ignored) {}
            if (StarHandNative.isLoaded() && mHost != null) {
                int modePref = XrDeviceCompat.getEffectiveGlassesDisplayMode(mHost, getDisplay());
                StarHandNative.nativeSetPerfLiteMode(XrDeviceCompat.shouldEnablePerfLiteMode(mHost));
                StarHandNative.nativeSetStereoDisplayMode(modePref);
                String sp = StarHandNative.getServiceParamsCached();
                StarHandNative.nativeOnSurfaceCreated(mHost, sp);
                StarHandNative.generateAndUploadTextures(mHost);
                StarHandNative.nativeInitSession(mHost, sp);
            }
        }

        @Override
        public void onSurfaceChanged(GL10 gl, int width, int height) {
            if (width > 0 && height > 0) { mSurfaceW = width; mSurfaceH = height; }
        }

        @Override
        public void onDrawFrame(GL10 gl) {
            if (!StarHandNative.isLoaded() || mHost == null) return;
            Context appCtx = mHost.getApplicationContext();
            StarHandNative.nativeRenderStereoFrame(mSurfaceW, mSurfaceH);
            com.xreal.sparrow.util.XrGameRecorderRelay.onGlFrameRendered(appCtx, mSurfaceW, mSurfaceH);
            StarHandNative.pollAndHandleMoonAudio(appCtx);
            StarHandNative.pollAndSaveScreenshotIfReady(appCtx, null);
            int ev = StarHandNative.nativePollPendingEvent();
            if (ev != 0) {
                int type = (ev >> 8) & 0xFF;
                StarHandNative.dispatchLocalFeedback(appCtx, ev);
                if (type == 4) {
                    mHost.runOnUiThread(() -> StarHandGlassActivity.finishGlassSessionAndReturnToAr(appCtx));
                }
            }
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        mResumed = true;
        syncSensorAndExtGlassesFlag();
        if (mMirrorGlView != null) {
            mMirrorGlView.onResume();
        }
        mHandler.removeCallbacks(mStatusUpdater);
        mHandler.post(mStatusUpdater);
        ensureGlassActivityOnExternalDisplay(false);
        updateDisplayModeButtonLabel();
    }

    @Override
    protected void onPause() {
        mResumed = false;
        super.onPause();
        if (mPhoneSensorRegistered && mSensorManager != null) {
            try { mSensorManager.unregisterListener(this); } catch (Throwable ignored) {}
            mPhoneSensorRegistered = false;
        }
        mHandler.removeCallbacks(mStatusUpdater);
    }

    @Override
    protected void onStop() {
        super.onStop();
        if (!StarHandGlassActivity.isShowingOnGlasses()) {
            dismissPresentationCleanly();
            StarHandNative.stopMoonMusicImmediate();
            StarHandNative.releaseLaunchVideoImmediate();
        }
    }

    @Override
    protected void onDestroy() {
        mHandler.removeCallbacks(mBalWatchdogTask);
        StarHandNative.stopMoonMusicImmediate();
        StarHandNative.releaseLaunchVideoImmediate();
        dismissPresentationCleanly();
        if (mReceiversRegistered) {
            try {
                unregisterReceiver(mUsbReceiver);
            } catch (Throwable ignored) {
            }
            mReceiversRegistered = false;
        }
        if (mDisplayManager != null) {
            mDisplayManager.unregisterDisplayListener(this);
        }
        if (sControlInstance == this) {
            sControlInstance = null;
        }
        super.onDestroy();
    }

    @Override
    public void onSensorChanged(SensorEvent event) {
        if (event == null || !StarHandNative.isLoaded()) return;
        // Double-guard: NEVER push phone IMU when external glasses are connected or from controller IMU!
        if ((StarHandEntryActivity.findBestExternalXrealDisplay(this) != null)
                || XrDeviceCompat.hasXrealUsbConnected(this)
                || XrDeviceCompat.isControllerOrGamepadSensor(event.sensor)) {
            return;
        }
        if (event.sensor.getType() == Sensor.TYPE_GAME_ROTATION_VECTOR
                || event.sensor.getType() == Sensor.TYPE_ROTATION_VECTOR) {
            float[] q = new float[4];
            SensorManager.getQuaternionFromVector(q, event.values);
            StarHandNative.nativeOnSensorQuaternion(q[1], q[2], q[3], q[0]);
        }
    }

    @Override
    public void onAccuracyChanged(Sensor sensor, int accuracy) {
    }

    @Override
    public void onDisplayAdded(int displayId) {
        mBalFallbackLatched = false;
        syncSensorAndExtGlassesFlag();
        ensureGlassActivityOnExternalDisplay(false);
        updateDisplayModeButtonLabel();
    }

    @Override
    public void onDisplayRemoved(int displayId) {
        if (displayId == mLastLaunchedDisplayId) {
            mLastLaunchedDisplayId = -1;
            mBalFallbackLatched = false;
            dismissPresentationCleanly();
        }
        syncSensorAndExtGlassesFlag();
        ensureGlassActivityOnExternalDisplay(false);
        updateDisplayModeButtonLabel();
    }

    @Override
    public void onDisplayChanged(int displayId) {
        syncSensorAndExtGlassesFlag();
        ensureGlassActivityOnExternalDisplay(false);
        updateDisplayModeButtonLabel();
    }
}
