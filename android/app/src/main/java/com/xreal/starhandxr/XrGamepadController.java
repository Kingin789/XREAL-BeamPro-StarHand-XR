package com.xreal.starhandxr;

import android.content.Context;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Unified Bluetooth / Wired Gamepad Controller Router:
 *  - Shared across Phone Main Activity, Secondary GlassActivity, and Presentation so controller events
 *    work seamlessly regardless of which window holds input focus.
 *  - Never triggers startActivity when secondary display is already showing (zero focus stealing).
 *  - Right Stick controls scene/ship/character heading completely decoupled from 6DoF Head Pose.
 */
public final class XrGamepadController {
    private static final float STICK_DEADZONE = 0.14f;
    private static final float TRIGGER_DEADZONE = 0.08f;

    private static volatile long sLastHatStepMs = 0L;

    private XrGamepadController() {}

    public static boolean isGamepadSource(int source) {
        return (source & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                || (source & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
                || (source & InputDevice.SOURCE_DPAD) == InputDevice.SOURCE_DPAD;
    }

    public static boolean isFromPhysicalGamepad(InputDevice dev, int source) {
        if (!isGamepadSource(source)) return false;
        if (dev == null) return (source & (InputDevice.SOURCE_GAMEPAD | InputDevice.SOURCE_JOYSTICK)) != 0;
        if (dev.isVirtual()) return false;
        int devSources = dev.getSources();
        return (devSources & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                || (devSources & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    private static float applyDeadzone(float v, float dz) {
        if (Math.abs(v) <= dz) return 0.0f;
        float sign = v > 0f ? 1f : -1f;
        float norm = (Math.abs(v) - dz) / (1.0f - dz);
        return sign * Math.min(1.0f, norm);
    }

    private static float readCenteredAxis(MotionEvent ev, InputDevice dev, int axis) {
        float raw = ev.getAxisValue(axis);
        if (dev != null) {
            InputDevice.MotionRange range = dev.getMotionRange(axis, ev.getSource());
            if (range != null) {
                float flat = Math.max(STICK_DEADZONE, range.getFlat());
                return applyDeadzone(raw, Math.min(0.30f, flat));
            }
        }
        return applyDeadzone(raw, STICK_DEADZONE);
    }

    public static boolean handleGenericMotionEvent(Context ctx, MotionEvent event) {
        if (event == null || event.getAction() != MotionEvent.ACTION_MOVE) return false;
        InputDevice dev = event.getDevice();
        if (!isFromPhysicalGamepad(dev, event.getSource())) return false;
        if (!StarHandNative.isLoaded()) return false;

        float lx = readCenteredAxis(event, dev, MotionEvent.AXIS_X);
        float ly = readCenteredAxis(event, dev, MotionEvent.AXIS_Y);

        // Standard Android HID Right Stick is AXIS_Z / AXIS_RZ; some Bluetooth controllers map RX / RY
        float rx = readCenteredAxis(event, dev, MotionEvent.AXIS_Z);
        float ry = readCenteredAxis(event, dev, MotionEvent.AXIS_RZ);
        if (Math.abs(rx) < 1e-3f && Math.abs(ry) < 1e-3f) {
            rx = readCenteredAxis(event, dev, MotionEvent.AXIS_RX);
            ry = readCenteredAxis(event, dev, MotionEvent.AXIS_RY);
        }

        float lt = Math.max(event.getAxisValue(MotionEvent.AXIS_LTRIGGER),
                event.getAxisValue(MotionEvent.AXIS_BRAKE));
        float rt = Math.max(event.getAxisValue(MotionEvent.AXIS_RTRIGGER),
                event.getAxisValue(MotionEvent.AXIS_GAS));
        if (lt < TRIGGER_DEADZONE) lt = 0f;
        if (rt < TRIGGER_DEADZONE) rt = 0f;

        // D-Pad Hat discrete planet selection
        float hatX = event.getAxisValue(MotionEvent.AXIS_HAT_X);
        long now = System.currentTimeMillis();
        if (Math.abs(hatX) > 0.65f && (now - sLastHatStepMs) > 220L) {
            sLastHatStepMs = now;
            StarHandNative.nativeSelectBodyDelta(hatX > 0 ? 1 : -1);
            if (ctx != null) {
                StarHandNative.dispatchLocalFeedback(ctx.getApplicationContext(), (2 << 8) | 6);
            }
        }

        StarHandNative.nativeOnGamepadAxes(lx, ly, rx, ry, lt, rt);
        return true;
    }

    public static boolean handleKeyEvent(Context ctx, KeyEvent event) {
        if (event == null) return false;
        int keyCode = event.getKeyCode();
        // Never hijack system volume or raw Back unless it's an explicit gamepad button
        if (keyCode == KeyEvent.KEYCODE_VOLUME_UP
                || keyCode == KeyEvent.KEYCODE_VOLUME_DOWN
                || keyCode == KeyEvent.KEYCODE_VOLUME_MUTE) {
            return false;
        }
        InputDevice dev = event.getDevice();
        boolean isGamepadBtn = KeyEvent.isGamepadButton(keyCode);
        if (!isGamepadBtn && !isFromPhysicalGamepad(dev, event.getSource())) {
            return false;
        }
        if (!StarHandNative.isLoaded()) return false;

        if (event.getAction() != KeyEvent.ACTION_DOWN) {
            return true; // Consume UP of handled gamepad buttons cleanly
        }
        if (event.getRepeatCount() > 0 && keyCode != KeyEvent.KEYCODE_DPAD_LEFT
                && keyCode != KeyEvent.KEYCODE_DPAD_RIGHT) {
            return true;
        }

        Context appCtx = (ctx != null) ? ctx.getApplicationContext() : null;
        int sceneMode = StarHandNative.nativeGetSceneMode();
        boolean handled = true;

        switch (keyCode) {
            case KeyEvent.KEYCODE_BUTTON_A:
            case KeyEvent.KEYCODE_DPAD_CENTER:
                if (sceneMode == 3) {
                    // Earth Launch: confirm next pre-flight checklist item!
                    StarHandNative.nativeTriggerAction(26);
                    if (appCtx != null) StarHandNative.dispatchLocalFeedback(appCtx, (6 << 8) | 2);
                } else {
                    // Toggle planet macro focus closeup
                    StarHandNative.nativeTriggerAction(3);
                    if (appCtx != null) StarHandNative.dispatchLocalFeedback(appCtx, (2 << 8) | 3);
                }
                break;

            case KeyEvent.KEYCODE_BUTTON_B:
                if (sceneMode != 0) {
                    // Return to Solar System from Moon / Detail / Earth Launch / Tokyo
                    int backAct = (sceneMode == 1) ? 15 : (sceneMode == 2 ? 21 : (sceneMode == 3 ? 30 : 38));
                    StarHandNative.nativeTriggerAction(backAct);
                } else {
                    // Gather / Expand Solar System
                    StarHandNative.nativeTriggerAction(0);
                }
                if (appCtx != null) StarHandNative.dispatchLocalFeedback(appCtx, (2 << 8) | 0);
                break;

            case KeyEvent.KEYCODE_BUTTON_X:
                StarHandNative.nativeTriggerAction(1); // Solar Flare
                if (appCtx != null) StarHandNative.dispatchLocalFeedback(appCtx, (2 << 8) | 1);
                break;

            case KeyEvent.KEYCODE_BUTTON_Y:
                if (sceneMode == 1) {
                    StarHandNative.nativeTriggerAction(16); // Toggle Lunar quality
                } else {
                    StarHandNative.nativeTriggerAction(4);  // Meteor storm
                }
                if (appCtx != null) StarHandNative.dispatchLocalFeedback(appCtx, (2 << 8) | 4);
                break;

            case KeyEvent.KEYCODE_BUTTON_L1:
            case KeyEvent.KEYCODE_DPAD_LEFT:
                StarHandNative.nativeSelectBodyDelta(-1);
                if (appCtx != null) StarHandNative.dispatchLocalFeedback(appCtx, (2 << 8) | 6);
                break;

            case KeyEvent.KEYCODE_BUTTON_R1:
            case KeyEvent.KEYCODE_DPAD_RIGHT:
                StarHandNative.nativeSelectBodyDelta(1);
                if (appCtx != null) StarHandNative.dispatchLocalFeedback(appCtx, (2 << 8) | 7);
                break;

            case KeyEvent.KEYCODE_DPAD_UP:
                StarHandNative.nativeAdjustOrbScale(1.10f);
                break;

            case KeyEvent.KEYCODE_DPAD_DOWN:
                StarHandNative.nativeAdjustOrbScale(0.91f);
                break;

            case KeyEvent.KEYCODE_BUTTON_THUMBR:
            case KeyEvent.KEYCODE_BUTTON_SELECT:
                StarHandNative.nativeTriggerAction(7); // Re-center in front of eyes
                if (appCtx != null) StarHandNative.dispatchLocalFeedback(appCtx, (6 << 8) | 3);
                break;

            case KeyEvent.KEYCODE_BUTTON_THUMBL:
                StarHandNative.nativeTriggerAction(10); // Toggle 3D spatial UI bar
                if (appCtx != null) StarHandNative.dispatchLocalFeedback(appCtx, (2 << 8) | 10);
                break;

            case KeyEvent.KEYCODE_BUTTON_START:
                StarHandNative.nativeTriggerAction(5); // Pause / Resume orbit
                if (appCtx != null) StarHandNative.dispatchLocalFeedback(appCtx, (2 << 8) | 5);
                break;

            default:
                handled = false;
                break;
        }

        if (handled && appCtx != null) {
            StarHandNative.pollAndHandleMoonAudio(appCtx);
        }
        return handled;
    }

    public static List<String> listConnectedGamepads() {
        List<String> out = new ArrayList<>();
        try {
            int[] ids = InputDevice.getDeviceIds();
            if (ids != null) {
                for (int id : ids) {
                    InputDevice d = InputDevice.getDevice(id);
                    if (d == null || d.isVirtual()) continue;
                    int src = d.getSources();
                    if ((src & InputDevice.SOURCE_GAMEPAD) != 0 || (src & InputDevice.SOURCE_JOYSTICK) != 0) {
                        out.add(String.format(Locale.US, "id=%d name=\"%s\" vid=0x%04X pid=0x%04X",
                                id, d.getName(), d.getVendorId(), d.getProductId()));
                    }
                }
            }
        } catch (Throwable ignored) {}
        return out;
    }
}
