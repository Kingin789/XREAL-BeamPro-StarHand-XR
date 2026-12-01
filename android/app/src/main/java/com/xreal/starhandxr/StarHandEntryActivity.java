package com.xreal.starhandxr;

import android.app.Activity;
import android.app.ActivityOptions;
import android.content.Context;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.Display;

/**
 * Entry Dispatcher Activity for StarHand Universe XR (com.xreal.starhandxr).
 * Smartly routes across:
 *  1) Genuine XREAL Beam Pro -> Display 0 Companion + Presentation on Glasses (NEVER external Activity!)
 *  2) Ported NebulaOS phones (e.g. OnePlus 13) -> External GlassActivity + 800ms BAL Presentation fallback
 *  3) Direct-DP phones -> Display 0 Companion + Presentation on Glasses
 *  4) Screen-Mirroring phones with XREAL USB (e.g. Samsung Z Flip6) -> Single-Screen Direct Render Fallback
 */
public class StarHandEntryActivity extends Activity {
    private static final String TAG = "StarHandXR";

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        StarHandNative.injectHexagonDspEnv(this);
        StarHandNative.ensureLoaded(this);

        super.onCreate(savedInstanceState);

        Intent src = getIntent();
        String serviceParams = StarHandNative.extractServiceParamsFromIntent(src);
        if (serviceParams.isEmpty() && src != null && Intent.ACTION_MAIN.equals(src.getAction())) {
            StarHandNative.setServiceParamsCached("");
        }
        boolean forceMr = (src != null) && src.getBooleanExtra("force_mr_mode", false);
        int extDisplayId = findExternalXrealDisplayId(this);
        boolean mirrorFallback = XrDeviceCompat.shouldUseMirroringDirectRenderFallback(this);

        Log.i(TAG, "StarHandEntryActivity onCreate: common_service_params="
                + (!serviceParams.isEmpty() ? "present(" + serviceParams.length() + ")" : "empty")
                + " forceMr=" + forceMr
                + " extDisplayId=" + extDisplayId
                + " beamPro=" + XrDeviceCompat.isGenuineBeamPro()
                + " mirrorFallback=" + mirrorFallback);

        if (!serviceParams.isEmpty() || forceMr || extDisplayId > 0 || mirrorFallback) {
            dispatchNativeMrDualDisplay(this, src, serviceParams);
        } else {
            Intent webIntent = new Intent(this, MainActivity.class);
            if (src != null && src.getExtras() != null) {
                webIntent.putExtras(src.getExtras());
            }
            startActivity(webIntent);
        }
        finish();
        overridePendingTransition(0, 0);
    }

    public static void dispatchNativeMrDualDisplay(Context ctx, Intent srcIntent, String serviceParams) {
        if (ctx == null) return;
        StarHandNative.injectHexagonDspEnv(ctx);
        StarHandNative.ensureLoaded(ctx);

        if (serviceParams != null && !serviceParams.isEmpty()) {
            StarHandNative.setServiceParamsCached(serviceParams);
        }
        String cachedParams = StarHandNative.getServiceParamsCached();
        Display extDisplay = findBestExternalXrealDisplay(ctx);
        int extDisplayId = (extDisplay != null) ? extDisplay.getDisplayId() : -1;
        Context appCtx = ctx.getApplicationContext();

        boolean isBeamPro = XrDeviceCompat.isGenuineBeamPro();
        boolean hasPortedEvaNebula = XrDeviceCompat.hasPortedEvaNebulaInstalled(appCtx);

        // Sync persisted / hardware-matched stereo display mode before creating surfaces
        int modePref = XrDeviceCompat.getEffectiveGlassesDisplayMode(appCtx, extDisplay);
        if (StarHandNative.isLoaded()) {
            StarHandNative.nativeSetStereoDisplayMode(modePref);
            StarHandNative.nativeSetExternalGlassesConnected(
                    extDisplayId > 0 || XrDeviceCompat.hasXrealUsbConnected(appCtx));
        }

        // 1. Always ensure Phone Companion Controller Activity is running on Display 0 FIRST
        boolean willTryExtActivity = (!isBeamPro && extDisplayId > 0
                && (hasPortedEvaNebula || (cachedParams != null && !cachedParams.isEmpty())));
        StarHandMrControlActivity.ensureVisibleOnPhoneDisplay(
                appCtx, willTryExtActivity ? extDisplayId : -1);

        // 2. Secondary Display Routing:
        //  - Genuine Beam Pro: STRICTLY FORBIDDEN to startActivity on external display!
        //    (StarHandMrControlActivity mounts TYPE_PRESENTATION onto physical glasses display.)
        //  - Non-Beam Pro with Ported EvaPro Nebula: Launch opaque StarHandGlassActivity on extDisplayId
        //    to push LaunchSpaceAcrivity into onStop() (releasing USB Interface 2); StarHandMrControlActivity
        //    arms an 800ms BAL watchdog to seamlessly fall back to Presentation if blocked!
        if (isBeamPro) {
            XrDeviceCompat.setLastRoutingModeDesc(
                    "BeamPro 正牌分流: Display 0 操控台 + 眼镜物理屏 Presentation (禁外部Activity防Sys2038)");
            return;
        }

        if (willTryExtActivity) {
            XrDeviceCompat.setLastRoutingModeDesc(
                    "移植Nebula手机分流: 副屏 GlassActivity 压栈释放USB + 800ms BAL Presentation 无缝兜底");
            if (!StarHandGlassActivity.isShowingOnGlasses()) {
                try {
                    Intent gi = new Intent(appCtx, StarHandGlassActivity.class);
                    if (srcIntent != null && srcIntent.getExtras() != null) {
                        gi.putExtras(srcIntent.getExtras());
                    }
                    if (cachedParams != null && !cachedParams.isEmpty()) {
                        gi.putExtra("common_service_params", cachedParams);
                    }
                    gi.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK
                            | Intent.FLAG_ACTIVITY_REORDER_TO_FRONT
                            | Intent.FLAG_ACTIVITY_SINGLE_TOP);
                    if (Build.VERSION.SDK_INT >= 26) {
                        ActivityOptions opts = ActivityOptions.makeBasic();
                        opts.setLaunchDisplayId(extDisplayId);
                        appCtx.startActivity(gi, opts.toBundle());
                    } else {
                        appCtx.startActivity(gi);
                    }
                } catch (Throwable t) {
                    Log.w(TAG, "dispatchNativeMrDualDisplay glass launch blocked, Presentation watchdog will take over: "
                            + t.getMessage());
                }
            }
        } else if (extDisplayId > 0) {
            XrDeviceCompat.setLastRoutingModeDesc(
                    "直连DP双屏分流: Display 0 操控台 + 物理眼镜屏 Presentation");
        } else if (XrDeviceCompat.shouldUseMirroringDirectRenderFallback(appCtx)) {
            XrDeviceCompat.setLastRoutingModeDesc(
                    "同屏镜像直渲兜底: 已连XREAL USB但无独立副屏 -> 主屏全屏直渲空间画面");
        }
    }

    public static Display findBestExternalXrealDisplay(Context ctx) {
        return XrDeviceCompat.findBestExternalXrealDisplay(ctx);
    }

    public static int findExternalXrealDisplayId(Context ctx) {
        Display d = findBestExternalXrealDisplay(ctx);
        return (d != null) ? d.getDisplayId() : -1;
    }

    public static boolean hasExternalXrealDisplay(Context ctx) {
        return findExternalXrealDisplayId(ctx) > 0;
    }
}
