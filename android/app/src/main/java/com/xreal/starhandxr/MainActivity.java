package com.xreal.starhandxr;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.Presentation;
import android.content.Context;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.Point;
import android.graphics.drawable.GradientDrawable;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.TypedValue;
import android.view.Display;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.webkit.JavascriptInterface;
import android.webkit.WebChromeClient;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;

/**
 * StarHand Universe XR v4.0 — Dual-Mode Spatial Container (com.xreal.starhandxr)
 */
public class MainActivity extends Activity {

    private WebView mainWebView;
    private WebView glassesWebView;
    private GlassesPresentation glassesPresentation;
    private DisplayManager displayManager;
    private boolean isShowingControllerMode = false;
    private final Handler uiHandler = new Handler(Looper.getMainLooper());

    private final DisplayManager.DisplayListener displayListener = new DisplayManager.DisplayListener() {
        @Override
        public void onDisplayAdded(int displayId) {
            uiHandler.postDelayed(MainActivity.this::syncExternalGlassesDisplay, 250);
        }

        @Override
        public void onDisplayRemoved(int displayId) {
            uiHandler.post(MainActivity.this::syncExternalGlassesDisplay);
        }

        @Override
        public void onDisplayChanged(int displayId) {
            uiHandler.postDelayed(MainActivity.this::syncExternalGlassesDisplay, 250);
        }
    };

    @SuppressLint("SetJavaScriptEnabled")
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        StarHandNative.injectHexagonDspEnv(this);
        StarHandNative.ensureLoaded(this);

        super.onCreate(savedInstanceState);

        Intent launchIntent = getIntent();
        String serviceParams = StarHandNative.extractServiceParamsFromIntent(launchIntent);
        boolean forceWeb = (launchIntent != null) && launchIntent.getBooleanExtra("force_web_mode", false);
        boolean forceMr = (launchIntent != null) && launchIntent.getBooleanExtra("force_mr_mode", false);

        if (!serviceParams.isEmpty()) {
            StarHandNative.setServiceParamsCached(serviceParams);
        } else if (launchIntent != null && Intent.ACTION_MAIN.equals(launchIntent.getAction())) {
            StarHandNative.setServiceParamsCached("");
        }

        if (!forceWeb && (!serviceParams.isEmpty()
                || forceMr
                || StarHandEntryActivity.hasExternalXrealDisplay(this)
                || XrDeviceCompat.shouldUseMirroringDirectRenderFallback(this))) {
            StarHandEntryActivity.dispatchNativeMrDualDisplay(this, launchIntent, serviceParams);
            finish();
            overridePendingTransition(0, 0);
            return;
        }

        Window window = getWindow();
        if (window != null) {
            window.setFormat(PixelFormat.RGBA_8888);
            window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            window.getDecorView().setBackgroundColor(Color.BLACK);
            promoteHighRefreshRate(window);
        }

        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);

        mainWebView = createConfiguredWebView(this);
        mainWebView.addJavascriptInterface(new XRBridge(), "XRAndroidBridge");
        mainWebView.addJavascriptInterface(new XRControllerBridge(), "XRControllerBridge");

        root.addView(mainWebView, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT
        ));

        final int initLang = XrI18n.getLang(this);

        final Button mrBtn = new Button(this);
        mrBtn.setAllCaps(false);
        mrBtn.setText(XrI18n.getSwitchBackMrBtn(initLang));
        mrBtn.setTextColor(Color.parseColor("#54F6FF"));
        mrBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        int padH = Math.round(10 * getResources().getDisplayMetrics().density);
        int padV = Math.round(4 * getResources().getDisplayMetrics().density);
        mrBtn.setPadding(padH, padV, padH, padV);
        GradientDrawable mrBg = new GradientDrawable();
        mrBg.setColor(Color.argb(200, 26, 10, 56));
        mrBg.setCornerRadius(Math.round(14 * getResources().getDisplayMetrics().density));
        mrBg.setStroke(Math.round(1 * getResources().getDisplayMetrics().density), Color.parseColor("#B068FF"));
        mrBtn.setBackground(mrBg);
        FrameLayout.LayoutParams mrLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                Math.round(34 * getResources().getDisplayMetrics().density),
                Gravity.BOTTOM | Gravity.START);
        mrLp.leftMargin = Math.round(14 * getResources().getDisplayMetrics().density);
        mrLp.bottomMargin = Math.round(14 * getResources().getDisplayMetrics().density);
        mrBtn.setLayoutParams(mrLp);
        mrBtn.setOnClickListener(v -> {
            dismissGlassesPresentation();
            Intent mrIntent = new Intent();
            mrIntent.putExtra("force_mr_mode", true);
            StarHandEntryActivity.dispatchNativeMrDualDisplay(MainActivity.this, mrIntent, StarHandNative.getServiceParamsCached());
            finish();
        });
        root.addView(mrBtn);

        // Top-Right Quick Feedback, Screenshot & 6-Language Bar
        final LinearLayout topFeedbackBar = new LinearLayout(this);
        topFeedbackBar.setOrientation(LinearLayout.HORIZONTAL);
        topFeedbackBar.setGravity(Gravity.CENTER_VERTICAL);
        FrameLayout.LayoutParams fbBarLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                Math.round(34 * getResources().getDisplayMetrics().density),
                Gravity.TOP | Gravity.END);
        fbBarLp.rightMargin = Math.round(14 * getResources().getDisplayMetrics().density);
        fbBarLp.topMargin = Math.round(14 * getResources().getDisplayMetrics().density);
        topFeedbackBar.setLayoutParams(fbBarLp);

        final Button shotBtn = new Button(this);
        shotBtn.setAllCaps(false);
        shotBtn.setText(XrI18n.getSaveShotBtn(initLang, true));
        shotBtn.setTextColor(Color.parseColor("#D4FFEC"));
        shotBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.0f);
        shotBtn.setPadding(padH, padV, padH, padV);
        GradientDrawable shotBg = new GradientDrawable();
        shotBg.setColor(Color.argb(210, 14, 46, 36));
        shotBg.setCornerRadius(Math.round(14 * getResources().getDisplayMetrics().density));
        shotBg.setStroke(Math.round(1 * getResources().getDisplayMetrics().density), Color.parseColor("#58FFB2"));
        shotBtn.setBackground(shotBg);
        LinearLayout.LayoutParams shotLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.MATCH_PARENT);
        shotLp.rightMargin = Math.round(6 * getResources().getDisplayMetrics().density);
        shotBtn.setLayoutParams(shotLp);
        shotBtn.setOnClickListener(v -> {
            Window targetWin = (glassesPresentation != null && glassesPresentation.isShowing()
                    && glassesPresentation.getWindow() != null)
                    ? glassesPresentation.getWindow()
                    : getWindow();
            StarHandNative.captureWindowToSystemAlbum(MainActivity.this, targetWin, topFeedbackBar);
        });
        topFeedbackBar.addView(shotBtn);

        final Button diagBtn = new Button(this);
        diagBtn.setAllCaps(false);
        diagBtn.setText(XrI18n.getCopyLogBtn(initLang, true));
        diagBtn.setTextColor(Color.parseColor("#FFE898"));
        diagBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.0f);
        diagBtn.setPadding(padH, padV, padH, padV);
        GradientDrawable diagBg = new GradientDrawable();
        diagBg.setColor(Color.argb(210, 32, 22, 12));
        diagBg.setCornerRadius(Math.round(14 * getResources().getDisplayMetrics().density));
        diagBg.setStroke(Math.round(1 * getResources().getDisplayMetrics().density), Color.parseColor("#FFD458"));
        diagBtn.setBackground(diagBg);
        LinearLayout.LayoutParams diagLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.MATCH_PARENT);
        diagLp.rightMargin = Math.round(6 * getResources().getDisplayMetrics().density);
        diagBtn.setLayoutParams(diagLp);
        diagBtn.setOnClickListener(v -> XrDiagnosticLogger.collectAndExportAsync(MainActivity.this));
        topFeedbackBar.addView(diagBtn);

        final Button langBtn = new Button(this);
        langBtn.setAllCaps(false);
        langBtn.setText(XrI18n.getLangShortPill(this));
        langBtn.setTextColor(Color.parseColor("#EAD8FF"));
        langBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.0f);
        langBtn.setPadding(padH, padV, padH, padV);
        GradientDrawable langBg = new GradientDrawable();
        langBg.setColor(Color.argb(210, 28, 14, 52));
        langBg.setCornerRadius(Math.round(14 * getResources().getDisplayMetrics().density));
        langBg.setStroke(Math.round(1 * getResources().getDisplayMetrics().density), Color.parseColor("#C084FF"));
        langBtn.setBackground(langBg);
        langBtn.setLayoutParams(new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
        langBtn.setOnClickListener(v -> XrI18n.showLanguagePickerDialog(MainActivity.this, (newLang, newCode) -> {
            mrBtn.setText(XrI18n.getSwitchBackMrBtn(newLang));
            shotBtn.setText(XrI18n.getSaveShotBtn(newLang, true));
            diagBtn.setText(XrI18n.getCopyLogBtn(newLang, true));
            langBtn.setText(XrI18n.getLangShortPill(MainActivity.this));
            String js = "window.SolarXRI18n&&window.SolarXRI18n.apply('" + newCode + "')";
            if (mainWebView != null) mainWebView.evaluateJavascript(js, null);
            if (glassesWebView != null) glassesWebView.evaluateJavascript(js, null);
        }));
        topFeedbackBar.addView(langBtn);

        root.addView(topFeedbackBar);

        setContentView(root);
        applyImmersiveFullscreen();

        displayManager = (DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
        if (displayManager != null) {
            displayManager.registerDisplayListener(displayListener, uiHandler);
        }

        syncExternalGlassesDisplay();
        if (!isShowingControllerMode) {
            mainWebView.loadUrl("file:///android_asset/www/index.html");
        }
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        if (intent != null) {
            String serviceParams = StarHandNative.extractServiceParamsFromIntent(intent);
            if (!serviceParams.isEmpty()) {
                StarHandNative.setServiceParamsCached(serviceParams);
                dismissGlassesPresentation();
                StarHandEntryActivity.dispatchNativeMrDualDisplay(this, intent, serviceParams);
                finish();
            }
        }
    }

    @SuppressLint("SetJavaScriptEnabled")
    private WebView createConfiguredWebView(Context ctx) {
        WebView wv = new WebView(ctx);
        wv.setBackgroundColor(Color.BLACK);
        wv.setLayerType(View.LAYER_TYPE_HARDWARE, null);
        wv.setOverScrollMode(View.OVER_SCROLL_NEVER);
        wv.setVerticalScrollBarEnabled(false);
        wv.setHorizontalScrollBarEnabled(false);
        wv.setLongClickable(false);
        wv.setOnLongClickListener(v -> true);
        wv.setHapticFeedbackEnabled(true);

        WebSettings settings = wv.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setDomStorageEnabled(true);
        settings.setAllowFileAccess(true);
        settings.setMediaPlaybackRequiresUserGesture(false);
        settings.setBuiltInZoomControls(false);
        settings.setDisplayZoomControls(false);
        settings.setSupportZoom(false);
        settings.setUseWideViewPort(true);
        settings.setLoadWithOverviewMode(true);
        settings.setCacheMode(WebSettings.LOAD_NO_CACHE);

        wv.setWebViewClient(new WebViewClient());
        wv.setWebChromeClient(new WebChromeClient());
        return wv;
    }

    private Display findExternalGlassesDisplay() {
        Display myDisplay = (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R)
                ? getDisplay()
                : getWindowManager().getDefaultDisplay();
        int myDisplayId = (myDisplay != null) ? myDisplay.getDisplayId() : Display.DEFAULT_DISPLAY;
        if (myDisplayId != Display.DEFAULT_DISPLAY) {
            return null;
        }
        return XrDeviceCompat.findBestExternalXrealDisplay(this);
    }

    private void syncExternalGlassesDisplay() {
        if (isFinishing() || isDestroyed()) return;

        Display extDisplay = findExternalGlassesDisplay();
        if (extDisplay != null) {
            if (glassesPresentation != null && glassesPresentation.getDisplay().getDisplayId() != extDisplay.getDisplayId()) {
                dismissGlassesPresentation();
            }

            if (glassesPresentation == null) {
                try {
                    glassesPresentation = new GlassesPresentation(this, extDisplay);
                    glassesPresentation.show();
                } catch (Throwable ignored) {
                    glassesPresentation = null;
                }
            } else {
                Point sz = new Point();
                extDisplay.getRealSize(sz);
                if ((sz.x >= 3000 || sz.y >= 3000) && glassesWebView != null) {
                    glassesWebView.evaluateJavascript("window.SolarXR&&SolarXR.API&&SolarXR.API.setSbs(true)", null);
                }
            }

            if (glassesPresentation != null && !isShowingControllerMode && mainWebView != null) {
                isShowingControllerMode = true;
                mainWebView.loadUrl("file:///android_asset/www/controller.html");
            }
        } else {
            dismissGlassesPresentation();
            if (isShowingControllerMode && mainWebView != null) {
                isShowingControllerMode = false;
                mainWebView.loadUrl("file:///android_asset/www/index.html");
            }
        }
    }

    private void dismissGlassesPresentation() {
        if (glassesWebView != null) {
            try {
                glassesWebView.stopLoading();
                glassesWebView.destroy();
            } catch (Throwable ignored) {}
            glassesWebView = null;
        }
        if (glassesPresentation != null) {
            try {
                glassesPresentation.dismiss();
            } catch (Throwable ignored) {}
            glassesPresentation = null;
        }
    }

    private final class GlassesPresentation extends Presentation {
        GlassesPresentation(Context outerContext, Display display) {
            super(outerContext, display);
        }

        @Override
        protected void onCreate(Bundle savedInstanceState) {
            super.onCreate(savedInstanceState);
            Window w = getWindow();
            if (w != null) {
                w.setFormat(PixelFormat.RGBA_8888);
                w.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
                        | WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED);
                w.getDecorView().setBackgroundColor(Color.BLACK);
            }

            FrameLayout box = new FrameLayout(getContext());
            box.setBackgroundColor(Color.BLACK);

            glassesWebView = createConfiguredWebView(getContext());
            box.addView(glassesWebView, new FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT
            ));
            setContentView(box);

            Point sz = new Point();
            getDisplay().getRealSize(sz);
            String sbsFlag = (sz.x >= 3000 || sz.y >= 3000) ? "1" : "0";
            glassesWebView.loadUrl("file:///android_asset/www/index.html?mode=glasses_external&sbs=" + sbsFlag);
            com.xreal.sparrow.util.XrGameRecorderRelay.attachWebWindow(MainActivity.this.getApplicationContext(), getWindow(), Math.max(1920, sz.x), Math.max(1080, sz.y));
        }
    }

    private void promoteHighRefreshRate(Window window) {
        try {
            Display display = (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R)
                    ? getDisplay()
                    : getWindowManager().getDefaultDisplay();
            if (display == null) return;

            Display.Mode current = display.getMode();
            Display.Mode[] modes = display.getSupportedModes();
            Display.Mode best = current;

            for (Display.Mode m : modes) {
                if (m.getPhysicalWidth() == current.getPhysicalWidth()
                        && m.getPhysicalHeight() == current.getPhysicalHeight()
                        && m.getRefreshRate() > best.getRefreshRate()) {
                    best = m;
                }
            }

            if (best.getModeId() != current.getModeId()) {
                WindowManager.LayoutParams params = window.getAttributes();
                params.preferredDisplayModeId = best.getModeId();
                window.setAttributes(params);
            }
        } catch (Throwable ignored) {
        }
    }

    private void applyImmersiveFullscreen() {
        Window window = getWindow();
        if (window == null) return;

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            window.setDecorFitsSystemWindows(false);
            WindowInsetsController controller = window.getInsetsController();
            if (controller != null) {
                controller.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
                controller.setSystemBarsBehavior(
                        WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                );
            }
        } else {
            @SuppressWarnings("deprecation")
            int flags = View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_FULLSCREEN;
            //noinspection deprecation
            window.getDecorView().setSystemUiVisibility(flags);
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            applyImmersiveFullscreen();
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        applyImmersiveFullscreen();
        if (mainWebView != null) {
            mainWebView.onResume();
            mainWebView.resumeTimers();
        }
        if (glassesWebView != null) {
            glassesWebView.onResume();
        }
        syncExternalGlassesDisplay();
    }

    @Override
    protected void onPause() {
        if (mainWebView != null && !isInMultiWindowMode() && glassesPresentation == null) {
            mainWebView.onPause();
            mainWebView.pauseTimers();
        }
        super.onPause();
    }

    @Override
    public boolean dispatchKeyEvent(android.view.KeyEvent event) {
        if (XrGamepadController.handleKeyEvent(this, event)) {
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(android.view.MotionEvent event) {
        if (XrGamepadController.handleGenericMotionEvent(this, event)) {
            return true;
        }
        return super.dispatchGenericMotionEvent(event);
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (!isShowingControllerMode && mainWebView != null) {
            mainWebView.evaluateJavascript(
                    "(function(){var c=document.getElementById('planet-card');if(c&&c.classList.contains('visible')){document.getElementById('card-close-btn').click();return 'HANDLED';}return 'EXIT';})()",
                    result -> {
                        if (result == null || !result.contains("HANDLED")) {
                            MainActivity.super.onBackPressed();
                        }
                    }
            );
            return;
        }
        super.onBackPressed();
    }

    @Override
    protected void onDestroy() {
        if (displayManager != null) {
            displayManager.unregisterDisplayListener(displayListener);
        }
        dismissGlassesPresentation();
        if (mainWebView != null) {
            mainWebView.stopLoading();
            mainWebView.removeJavascriptInterface("XRAndroidBridge");
            mainWebView.removeJavascriptInterface("XRControllerBridge");
            mainWebView.destroy();
            mainWebView = null;
        }
        super.onDestroy();
    }

    public class XRBridge {
        @JavascriptInterface
        public String getLangCode() {
            return XrI18n.getLangCode(MainActivity.this);
        }

        @JavascriptInterface
        public void hapticTick() {
            if (mainWebView != null) {
                mainWebView.post(() -> mainWebView.performHapticFeedback(
                        HapticFeedbackConstants.CLOCK_TICK,
                        HapticFeedbackConstants.FLAG_IGNORE_GLOBAL_SETTING
                ));
            }
        }
    }

    public class XRControllerBridge {
        @JavascriptInterface
        public String getLangCode() {
            return XrI18n.getLangCode(MainActivity.this);
        }

        @JavascriptInterface
        public void evalOnGlasses(final String jsCode) {
            uiHandler.post(() -> {
                if (glassesWebView != null && jsCode != null) {
                    glassesWebView.evaluateJavascript(jsCode, null);
                }
            });
        }

        @JavascriptInterface
        public void hapticTick() {
            if (mainWebView != null) {
                mainWebView.post(() -> mainWebView.performHapticFeedback(
                        HapticFeedbackConstants.CLOCK_TICK,
                        HapticFeedbackConstants.FLAG_IGNORE_GLOBAL_SETTING
                ));
            }
        }
    }
}
