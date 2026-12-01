package com.xreal.starhandxr;

import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;

import java.util.Locale;

/**
 * Unified 6-Language Localization Manager (XrI18n):
 *  0: 简体中文 (zh-CN)
 *  1: 繁體中文 (zh-TW)
 *  2: English (en)
 *  3: 日本語 (ja)
 *  4: Français (fr)
 *  5: 한국어 (ko)
 *
 * Auto-detects Android system locale on first launch, persists manual selection,
 * and drives both Phone UI, WebView Touch UI, and live OpenGL 3D Spatial Holograms.
 */
public final class XrI18n {
    public static final int LANG_ZH_CN = 0;
    public static final int LANG_ZH_TW = 1;
    public static final int LANG_EN    = 2;
    public static final int LANG_JA    = 3;
    public static final int LANG_FR    = 4;
    public static final int LANG_KO    = 5;
    public static final int LANG_COUNT = 6;

    private static final String PREFS_I18N = "starhand_xr_i18n_prefs";
    private static final String KEY_LANG_ID = "selected_lang_id";

    private static volatile int sCachedLang = -1;

    private static final String[] LANG_CODES = {
            "zh-CN", "zh-TW", "en", "ja", "fr", "ko"
    };

    private static final String[] LANG_NATIVE_NAMES = {
            "简体中文 (Simplified Chinese)",
            "繁體中文 (Traditional Chinese)",
            "English",
            "日本語 (Japanese)",
            "Français (French)",
            "한국어 (Korean)"
    };

    private static final String[] LANG_SHORT_PILLS = {
            "🌐 简中",
            "🌐 繁中",
            "🌐 EN",
            "🌐 日本語",
            "🌐 FR",
            "🌐 한국어"
    };

    private XrI18n() {}

    public static int detectSystemDefaultLang() {
        try {
            Locale loc = Locale.getDefault();
            if (loc == null) return LANG_ZH_CN;
            String lang = loc.getLanguage() != null ? loc.getLanguage().toLowerCase(Locale.US) : "";
            String country = loc.getCountry() != null ? loc.getCountry().toUpperCase(Locale.US) : "";
            String script = loc.getScript() != null ? loc.getScript().toLowerCase(Locale.US) : "";
            if ("zh".equals(lang)) {
                if ("TW".equals(country) || "HK".equals(country) || "MO".equals(country)
                        || script.contains("hant")) {
                    return LANG_ZH_TW;
                }
                return LANG_ZH_CN;
            }
            if ("ja".equals(lang)) return LANG_JA;
            if ("fr".equals(lang)) return LANG_FR;
            if ("ko".equals(lang)) return LANG_KO;
            if ("en".equals(lang)) return LANG_EN;
            return LANG_EN;
        } catch (Throwable ignored) {
            return LANG_ZH_CN;
        }
    }

    public static int getLang(Context ctx) {
        int cached = sCachedLang;
        if (cached >= 0 && cached < LANG_COUNT) {
            return cached;
        }
        int detected = detectSystemDefaultLang();
        if (ctx == null) {
            return detected;
        }
        try {
            SharedPreferences sp = ctx.getSharedPreferences(PREFS_I18N, Context.MODE_PRIVATE);
            int saved = sp.getInt(KEY_LANG_ID, -1);
            if (saved >= 0 && saved < LANG_COUNT) {
                sCachedLang = saved;
                return saved;
            }
        } catch (Throwable ignored) {
        }
        sCachedLang = detected;
        return detected;
    }

    public static void setLang(Context ctx, int lang) {
        int clamped = (lang >= 0 && lang < LANG_COUNT) ? lang : LANG_ZH_CN;
        sCachedLang = clamped;
        if (ctx != null) {
            try {
                SharedPreferences sp = ctx.getSharedPreferences(PREFS_I18N, Context.MODE_PRIVATE);
                sp.edit().putInt(KEY_LANG_ID, clamped).apply();
            } catch (Throwable ignored) {
            }
        }
    }

    public static String getLangCode(Context ctx) {
        return LANG_CODES[getLang(ctx)];
    }

    public static String getLangShortPill(Context ctx) {
        return LANG_SHORT_PILLS[getLang(ctx)];
    }

    public static String[] getLanguageNativeNames() {
        return LANG_NATIVE_NAMES.clone();
    }

    public interface OnLanguageChangedListener {
        void onLanguageChanged(int newLang, String newLangCode);
    }

    public static void showLanguagePickerDialog(Context activityCtx, final OnLanguageChangedListener listener) {
        if (activityCtx == null) return;
        final int cur = getLang(activityCtx);
        String dialogTitle = t(cur,
                "🌐 选择界面语言 / Language",
                "🌐 選擇介面語言 / Language",
                "🌐 Select Language",
                "🌐 言語を選択 / Language",
                "🌐 Choisir la langue",
                "🌐 언어 선택 / Language");
        try {
            new AlertDialog.Builder(activityCtx)
                    .setTitle(dialogTitle)
                    .setSingleChoiceItems(LANG_NATIVE_NAMES, cur, (dialog, which) -> {
                        dialog.dismiss();
                        if (which != cur) {
                            setLang(activityCtx, which);
                            if (listener != null) {
                                listener.onLanguageChanged(which, LANG_CODES[which]);
                            }
                        }
                    })
                    .setNegativeButton(t(cur, "取消", "取消", "Cancel", "キャンセル", "Annuler", "취소"), null)
                    .show();
        } catch (Throwable ignored) {
        }
    }

    public static String t(Context ctx, String zhCn, String zhTw, String en, String ja, String fr, String ko) {
        return t(getLang(ctx), zhCn, zhTw, en, ja, fr, ko);
    }

    public static String t(int lang, String zhCn, String zhTw, String en, String ja, String fr, String ko) {
        switch (lang) {
            case LANG_ZH_TW: return zhTw;
            case LANG_EN:    return en;
            case LANG_JA:    return ja;
            case LANG_FR:    return fr;
            case LANG_KO:    return ko;
            case LANG_ZH_CN:
            default:         return zhCn;
        }
    }

    // =========================================================================
    // 1. Phone Companion Console & Toast Strings
    // =========================================================================

    public static String getConsoleTitle(int lang) {
        return t(lang,
                "星际手控宇宙 XR · 空间操控台",
                "星際手控宇宙 XR · 空間操控台",
                "StarHand Universe XR · Spatial Console",
                "スターハンド宇宙 XR · 空間コンソール",
                "Univers StarHand XR · Console Spatiale",
                "스타핸드 유니버스 XR · 공간 콘솔");
    }

    public static String getCopyLogBtn(int lang, boolean compact) {
        if (compact) {
            return t(lang, "📋 复制日志", "📋 複製日誌", "📋 Copy Log", "📋 ログコピー", "📋 Copier Log", "📋 로그 복사");
        }
        return t(lang,
                "📋 复制日志 (报错排查)",
                "📋 複製日誌 (報錯排查)",
                "📋 Copy Log (Debug)",
                "📋 ログをコピー (診断)",
                "📋 Copier le log (Debug)",
                "📋 로그 복사 (오류 진단)");
    }

    public static String getSaveShotBtn(int lang, boolean compact) {
        if (compact) {
            return t(lang, "📸 截图存相册", "📸 截圖存相簿", "📸 Save Shot", "📸 スクショ保存", "📸 Capturer", "📸 캡처 저장");
        }
        return t(lang,
                "📸 截图存相册 (提建议)",
                "📸 截圖存相簿 (提建議)",
                "📸 Save to Album (Feedback)",
                "📸 アルバム保存 (提案用)",
                "📸 Enregistrer photo (Avis)",
                "📸 앨범에 캡처 저장 (제안)");
    }

    public static String getRebindBtn(int lang) {
        return t(lang, "🔄 重连巨幕", "🔄 重連巨幕", "🔄 Rebind XR", "🔄 XR再接続", "🔄 Reconnecter", "🔄 화면 재연결");
    }

    public static String getTouchModeBtn(int lang) {
        return t(lang, "📱 触屏模式", "📱 觸控模式", "📱 Touch Mode", "📱 タッチ操作", "📱 Mode Tactile", "📱 터치 모드");
    }

    public static String getExitArBtn(int lang) {
        return t(lang, "🚪 返回AR", "🚪 返回AR", "🚪 Exit XR", "🚪 ARへ戻る", "🚪 Quitter XR", "🚪 AR 복귀");
    }

    public static String getSwitchBackMrBtn(int lang) {
        return t(lang,
                "🖐 切回裸手3D空间MR",
                "🖐 切回裸手3D空間MR",
                "🖐 Back to 3D Hand MR",
                "🖐 ハンド3D空間MRへ",
                "🖐 Retour 3D Mains MR",
                "🖐 3D 핸드 MR로 복귀");
    }

    public static String getMirrorToggleBtn(int lang, boolean active) {
        if (active) {
            return t(lang, "📱 退出同屏", "📱 退出同屏", "📱 Exit Mirror", "📱 ミラー終了", "📱 Quitter Miroir", "📱 미러링 종료");
        }
        return t(lang, "📺 镜像兜底", "📺 鏡像兜底", "📺 Mirror Mode", "📺 ミラー表示", "📺 Mode Miroir", "📺 미러링 모드");
    }

    public static String getMirrorMiniPanelBtn(int lang, boolean expanded) {
        if (expanded) {
            return t(lang, "✖ 隐藏面板", "✖ 隱藏面板", "✖ Hide Panel", "✖ パネル隠す", "✖ Masquer", "✖ 패널 숨기기");
        }
        return t(lang, "🎮 操控台", "🎮 操控台", "🎮 Console", "🎮 パネル", "🎮 Console", "🎮 콘솔");
    }

    public static String getDisplayModeShortLabel(int lang, int mode) {
        switch (mode) {
            case XrDeviceCompat.DISPLAY_MODE_HALF_SBS_1920:
                return t(lang, "👓 半宽3D(1920)", "👓 半寬3D(1920)", "👓 Half-SBS 3D", "👓 ハーフ3D(1920)", "👓 Demi-SBS 3D", "👓 하프3D(1920)");
            case XrDeviceCompat.DISPLAY_MODE_2D_SINGLE_1920:
                return t(lang, "🖥 2D空间(1920)", "🖥 2D空間(1920)", "🖥 2D Spatial", "🖥 2D空間(1920)", "🖥 2D Spatial", "🖥 2D 공간(1920)");
            case XrDeviceCompat.DISPLAY_MODE_FULL_SBS_3840:
            default:
                return t(lang, "👓 全宽3D(3840)", "👓 全寬3D(3840)", "👓 Full-SBS 3D", "👓 フル3D(3840)", "👓 Plein-SBS 3D", "👓 풀3D(3840)");
        }
    }

    public static String getDisplayModeDetailLabel(int lang, int mode) {
        switch (mode) {
            case XrDeviceCompat.DISPLAY_MODE_HALF_SBS_1920:
                return t(lang,
                        "1920x1080 半宽3D SBS",
                        "1920x1080 半寬3D SBS",
                        "1920x1080 Half-Width 3D SBS",
                        "1920x1080 ハーフ3D SBS",
                        "1920x1080 Demi-largeur 3D SBS",
                        "1920x1080 하프 3D SBS");
            case XrDeviceCompat.DISPLAY_MODE_2D_SINGLE_1920:
                return t(lang,
                        "1920x1080 2D空间单屏",
                        "1920x1080 2D空間單屏",
                        "1920x1080 2D Spatial Single",
                        "1920x1080 2D空間シングル",
                        "1920x1080 Écran spatial 2D",
                        "1920x1080 2D 공간 싱글");
            case XrDeviceCompat.DISPLAY_MODE_FULL_SBS_3840:
            default:
                return t(lang,
                        "3840x1080 全宽3D SBS",
                        "3840x1080 全寬3D SBS",
                        "3840x1080 Full-Width 3D SBS",
                        "3840x1080 フル3D SBS",
                        "3840x1080 Pleine largeur 3D SBS",
                        "3840x1080 풀와이드 3D SBS");
        }
    }

    public static String[] getDestBarLabels(int lang) {
        switch (lang) {
            case LANG_ZH_TW: return new String[]{"🪐 詳細", "🌍 地球", "🌕 月球", "🗼 東京", "▼ 眼鏡UI"};
            case LANG_EN:    return new String[]{"🪐 Detail", "🌍 Earth", "🌕 Moon", "🗼 Tokyo", "▼ HUD UI"};
            case LANG_JA:    return new String[]{"🪐 詳細", "🌍 地球", "🌕 月面", "🗼 東京", "▼ UI切替"};
            case LANG_FR:    return new String[]{"🪐 Détail", "🌍 Terre", "🌕 Lune", "🗼 Tokyo", "▼ UI XR"};
            case LANG_KO:    return new String[]{"🪐 상세", "🌍 지구", "🌕 달표면", "🗼 도쿄", "▼ 안경UI"};
            default:         return new String[]{"🪐 详细", "🌍 地球", "🌕 月球", "🗼 东京", "▼ 眼镜UI"};
        }
    }

    public static String getReturnSolarLabel(int lang) {
        return t(lang, "🌌 返回星系", "🌌 返回星系", "🌌 Solar Map", "🌌 太陽系へ", "🌌 Système", "🌌 태양계로");
    }

    public static String getLunarEngineBtnLabel(int lang, int eng) {
        if (eng == 99) {
            return t(lang, "✅ 按下起飞检查键", "✅ 按下起飛檢查鍵", "✅ Tap Pre-Flight Key", "✅ 発射点検キー確認", "✅ Vérif. pré-vol", "✅ 발사 점검 확인");
        } else if (eng == 1) {
            return t(lang, "⚡ 画质:初始省电", "⚡ 畫質:初始省電", "⚡ Quality: Eco", "⚡ 画質:省電力", "⚡ Qualité: Éco", "⚡ 화질:절전");
        } else if (eng == 2) {
            return t(lang, "✨ 画质:外部3DGS", "✨ 畫質:外部3DGS", "✨ Quality: 3DGS", "✨ 画質:3DGS", "✨ Qualité: 3DGS", "✨ 화질:3DGS");
        } else {
            return t(lang, "🌕 画质:松软高精", "🌕 畫質:鬆軟高精", "🌕 Quality: Ultra", "🌕 画質:超高精細", "🌕 Qualité: Ultra", "🌕 화질:초고화질");
        }
    }

    public static String getImport3dgsBtn(int lang) {
        return t(lang, "📂 导入3DGS场景", "📂 匯入3DGS場景", "📂 Import 3DGS", "📂 3DGS読込", "📂 Importer 3DGS", "📂 3DGS 불러오기");
    }

    public static String[] getGridButtonLabels(int lang, int handVisMode) {
        String handLbl = getHandVisLabel(lang, handVisMode);
        switch (lang) {
            case LANG_ZH_TW:
                return new String[]{
                        "🔮 收攏/展開", "☀️ 耀斑爆發", "🪐 九星連珠",
                        "🔍 行星特寫", "☄️ 流星風暴", handLbl,
                        "◀ 上一顆星", "下一顆星 ▶", "🎯 眼前歸中",
                        "⏯ 暫停/繼續", "⏩ 變速巡航", "🖐 射線:開/關"
                };
            case LANG_EN:
                return new String[]{
                        "🔮 Orb Morph", "☀️ Solar Flare", "🪐 Alignment",
                        "🔍 Close-Up", "☄️ Meteor Storm", handLbl,
                        "◀ Prev Planet", "Next Planet ▶", "🎯 Recenter",
                        "⏯ Pause/Play", "⏩ Orbit Speed", "🖐 Ray: On/Off"
                };
            case LANG_JA:
                return new String[]{
                        "🔮 収束/展開", "☀️ 太陽フレア", "🪐 惑星直列",
                        "🔍 惑星アップ", "☄️ 流星嵐", handLbl,
                        "◀ 前の星", "次の星 ▶", "🎯 正面リセット",
                        "⏯ 一時停止", "⏩ 公転速度", "🖐 レイ:切替"
                };
            case LANG_FR:
                return new String[]{
                        "🔮 Orbe/Étendre", "☀️ Éruption", "🪐 Alignement",
                        "🔍 Gros plan", "☄️ Météores", handLbl,
                        "◀ Précédent", "Suivant ▶", "🎯 Recentrer",
                        "⏯ Pause/Lect.", "⏩ Vitesse", "🖐 Rayon:O/N"
                };
            case LANG_KO:
                return new String[]{
                        "🔮 수축/전개", "☀️ 태양 플레어", "🪐 행성 직렬",
                        "🔍 행성 클로즈업", "☄️ 유성우", handLbl,
                        "◀ 이전 행성", "다음 행성 ▶", "🎯 정면 리셋",
                        "⏯ 일시정지", "⏩ 공전 속도", "🖐 레이:켜기/끄기"
                };
            default:
                return new String[]{
                        "🔮 收拢/展开", "☀️ 耀斑爆发", "🪐 九星连珠",
                        "🔍 行星特写", "☄️ 流星风暴", handLbl,
                        "◀ 上一颗星", "下一颗星 ▶", "🎯 眼前归中",
                        "⏯ 暂停/继续", "⏩ 变速巡航", "🖐 射线:开/关"
                };
        }
    }

    public static String getHandVisLabel(int lang, int mode) {
        if (mode == 0) {
            return t(lang, "🖐 手模:星光美手", "🖐 手模:星光美手", "🖐 Hand: Mesh", "🖐 手:3Dメッシュ", "🖐 Main: 3D", "🖐 손:3D메쉬");
        } else if (mode == 1) {
            return t(lang, "✨ 手模:指尖星珠", "✨ 手模:指尖星珠", "✨ Hand: Pearls", "✨ 手:指先パール", "✨ Main: Perles", "✨ 손:별구슬");
        } else {
            return t(lang, "👀 手模:纯裸手", "👀 手模:純裸手", "👀 Hand: Bare", "👀 手:素手透過", "👀 Main: Nue", "👀 손:투명맨손");
        }
    }

    public static String getInitialStatusConnecting(int lang) {
        return t(lang,
                "正在连接 XREAL 6DoF + 裸手空间引擎...",
                "正在連接 XREAL 6DoF + 裸手空間引擎...",
                "Connecting to XREAL 6DoF + Bare-Hand Spatial Engine...",
                "XREAL 6DoF + ハンドトラッキング空間エンジンに接続中...",
                "Connexion au moteur spatial XREAL 6DoF + Mains nues...",
                "XREAL 6DoF + 맨손 공간 엔진 연결 중...");
    }

    public static String getGestureCheatSheet(int lang) {
        return t(lang,
                "• 🔻顶部小三角：展开/隐藏3D界面  • 🎮手柄：右摇杆转朝向(与6DoF解耦) / 左摇杆漫游\n• 🎯远指捏合：点选/旋转  • 🤏近捏：抓移  • 🤏🤏双手：缩放+扭转  • ✊握拳 / 🖐张掌",
                "• 🔻頂部小三角：展開/隱藏3D介面  • 🎮手把：右搖桿轉朝向(與6DoF解耦) / 左搖桿漫遊\n• 🎯遠指捏合：點選/旋轉  • 🤏近捏：抓移  • 🤏🤏雙手：縮放+扭轉  • ✊握拳 / 🖐張掌",
                "• 🔻Top Triangle: Show/Hide 3D UI  • 🎮Gamepad: R-Stick Heading (6DoF decoupled) / L-Stick Roam\n• 🎯Aim+Pinch: Select/Spin  • 🤏Grab: Move  • 🤏🤏2-Hand: Scale+Twist  • ✊Fist / 🖐Open Palm",
                "• 🔻上部三角：3D UI表示/非表示  • 🎮パッド：右スティック向き回転 / 左スティック移動\n• 🎯遠隔ピンチ：選択/回転  • 🤏掴む：移動  • 🤏🤏両手：拡大縮小  • ✊グー / 🖐パー",
                "• 🔻Triangle haut : Afficher/Masquer UI 3D  • 🎮Manette : Stick D cap / Stick G déplacer\n• 🎯Pointer+Pincer : Choisir  • 🤏Saisir : Déplacer  • 🤏🤏2 Mains : Zoom  • ✊Poing / 🖐Paume",
                "• 🔻상단 삼각형: 3D UI 표시/숨김  • 🎮패드: 우스틱 방향회전(6DoF 분리) / 좌스틱 이동\n• 🎯원거리 핀치: 선택/회전  • 🤏잡기: 이동  • 🤏🤏양손: 확대/회전  • ✊주먹 / 🖐손바닥");
    }

    public static String getTrackpadHint(int lang) {
        return t(lang,
                "【 空间多点盲操触控台 】\n单指滑动：360°旋转星系 ｜ 双指捏合：缩放大小 ｜ 双击：眼前归中\n（支持全系 XREAL Air / Ultra / One X1 眼镜 + 蓝牙手柄！）",
                "【 空間多點盲操觸控台 】\n單指滑動：360°旋轉星系 ｜ 雙指捏合：縮放大小 ｜ 雙擊：眼前歸中\n（支援全系 XREAL Air / Ultra / One X1 眼鏡 + 藍牙手把！）",
                "[ Multi-Touch Spatial Blind Trackpad ]\n1-Finger Drag: 360° Rotate | 2-Finger Pinch: Zoom | Double-Tap: Recenter\n(Supports XREAL Air / Ultra / One X1 Series + Gamepads!)",
                "【 空間マルチタッチ・ブラインドパッド 】\n1本指スライド：360°回転 ｜ 2本指ピンチ：拡大縮小 ｜ ダブルタップ：正面リセット\n（XREAL Air / Ultra / One X1 全機種＆ゲームパッド対応）",
                "[ Pavé Tactile Spatial Multi-Touch ]\n1 Doigt : Rotation 360° | 2 Doigts : Zoomer | Double-clic : Recentrer\n(Compatible XREAL Air / Ultra / One X1 + Manettes Bluetooth !)",
                "【 공간 멀티터치 블라인드 트랙패드 】\n한 손가락 드래그: 360° 회전 ｜ 두 손가락 핀치: 확대/축소 ｜ 더블탭: 정면 리셋\n(XREAL Air / Ultra / One X1 전 기종 및 블루투스 패드 지원!)");
    }

    public static String getScreenshotSavedToast(int lang, int w, int h, String target) {
        switch (lang) {
            case LANG_ZH_TW: return "📸 截圖已自動儲存到系統相簿！\n(" + w + "x" + h + " · " + target + ")";
            case LANG_EN:    return "📸 Screenshot saved to Photo Album!\n(" + w + "x" + h + " · " + target + ")";
            case LANG_JA:    return "📸 スクリーンショットをアルバムに保存しました！\n(" + w + "x" + h + " · " + target + ")";
            case LANG_FR:    return "📸 Capture enregistrée dans l'album photo !\n(" + w + "x" + h + " · " + target + ")";
            case LANG_KO:    return "📸 스크린샷이 사진첩에 자동 저장되었습니다!\n(" + w + "x" + h + " · " + target + ")";
            default:         return "📸 截图已自动保存到系统相册！\n(" + w + "x" + h + " · " + target + ")";
        }
    }

    public static String getDiagCollectingToast(int lang) {
        return t(lang,
                "⏳ 正在收集全量真机 XR 诊断日志...",
                "⏳ 正在收集全量實機 XR 診斷日誌...",
                "⏳ Collecting full XR device diagnostic log...",
                "⏳ XR実機診断ログを収集中...",
                "⏳ Collecte du journal de diagnostic XR...",
                "⏳ XR 기기 진단 로그 수집 중...");
    }

    public static String getDiagCopiedToast(int lang, boolean copied, String savedPath) {
        String head;
        if (copied) {
            head = t(lang,
                    "📋 已复制完整诊断日志到剪贴板！",
                    "📋 已複製完整診斷日誌到剪貼簿！",
                    "📋 Diagnostic log copied to clipboard!",
                    "📋 診断ログをクリップボードにコピーしました！",
                    "📋 Journal de diagnostic copié dans le presse-papiers !",
                    "📋 진단 로그가 클립보드에 복사되었습니다!");
        } else {
            head = t(lang,
                    "⚠️ 剪贴板受限，已写入文件",
                    "⚠️ 剪貼簿受限，已寫入檔案",
                    "⚠️ Clipboard restricted, saved to file",
                    "⚠️ クリップボード制限のためファイルに保存しました",
                    "⚠️ Presse-papiers restreint, enregistré en fichier",
                    "⚠️ 클립보드 제한으로 파일에 저장됨");
        }
        return head + (savedPath == null || savedPath.isEmpty() ? "" : ("\n" + savedPath));
    }

    public static String getDisplayModeSwitchedToast(int lang, int nextMode) {
        String prefix = t(lang,
                "👓 已切换眼镜显示模式: ",
                "👓 已切換眼鏡顯示模式: ",
                "👓 Glasses Display Mode: ",
                "👓 グラス表示モード切替: ",
                "👓 Mode d'affichage lunettes : ",
                "👓 글래스 화면 모드 전환: ");
        return prefix + getDisplayModeDetailLabel(lang, nextMode);
    }

    public static String localizeNativeStatusLine(int lang, String raw) {
        if (raw == null || raw.isEmpty() || lang == LANG_ZH_CN) return raw;
        String s = raw;
        if (lang == LANG_ZH_TW) {
            return s.replace("太阳系", "太陽系").replace("月球", "月球").replace("地球发射", "地球發射")
                    .replace("东京夜景", "東京夜景").replace("详细模式", "詳細模式").replace("裸手", "裸手")
                    .replace("手势", "手勢").replace("已就绪", "已就緒").replace("已连接", "已連接")
                    .replace("双手", "雙手").replace("单手", "單手").replace("帧率", "幀率")
                    .replace("省电", "省電").replace("高精", "高精").replace("追踪", "追蹤");
        }
        // Lightweight token translation for EN / JA / FR / KO telemetry bar
        s = s.replace("太阳系", t(lang, "", "", "Solar", "太陽系", "Solaire", "태양계"))
             .replace("静海月表", t(lang, "", "", "Lunar Surface", "静かの海・月面", "Surface Lunaire", "달 표면"))
             .replace("星球详细", t(lang, "", "", "Planet Detail", "惑星詳細", "Détail Planète", "행성 상세"))
             .replace("地球发射", t(lang, "", "", "Earth Launch", "地球発射", "Lancement Terre", "지구 발사"))
             .replace("东京夜景", t(lang, "", "", "Tokyo Night", "東京夜景", "Nuit de Tokyo", "도쿄 야경"))
             .replace("裸手追踪", t(lang, "", "", "Hand Track", "ハンド追跡", "Suivi Mains", "손 추적"))
             .replace("手势", t(lang, "", "", "Gesture", "ジェスチャー", "Geste", "제스처"))
             .replace("太阳", t(lang, "", "", "Sun", "太陽", "Soleil", "태양"))
             .replace("水星", t(lang, "", "", "Mercury", "水星", "Mercure", "수성"))
             .replace("金星", t(lang, "", "", "Venus", "金星", "Vénus", "금성"))
             .replace("地球", t(lang, "", "", "Earth", "地球", "Terre", "지구"))
             .replace("火星", t(lang, "", "", "Mars", "火星", "Mars", "화성"))
             .replace("木星", t(lang, "", "", "Jupiter", "木星", "Jupiter", "목성"))
             .replace("土星", t(lang, "", "", "Saturn", "土星", "Saturne", "토성"))
             .replace("天王星", t(lang, "", "", "Uranus", "天王星", "Uranus", "천왕성"))
             .replace("海王星", t(lang, "", "", "Neptune", "海王星", "Neptune", "해왕성"))
             .replace("冥王星", t(lang, "", "", "Pluto", "冥王星", "Pluton", "명왕성"))
             .replace("月球", t(lang, "", "", "Moon", "月", "Lune", "달"));
        return s;
    }

    // =========================================================================
    // 2. 3D Spatial OpenGL Hologram Text Packs (Categories 0, 1, 2, 3, 6, 7, 8)
    // =========================================================================

    public static String[] getSpatialButtonLabels(int lang) {
        switch (lang) {
            case LANG_ZH_TW:
                return new String[]{
                        "收攏/展開", "耀斑爆發", "九星連珠", "行星特寫",
                        "流星風暴", "暫停/繼續", "變速巡航", "重置眼前",
                        "🚪返回AR", "🪐 詳細", "🌕 月球", "🌌 返回星系",
                        "⚡ 初始省電", "🌕 鬆軟高精", "🌍 地球", "🗼 東京"
                };
            case LANG_EN:
                return new String[]{
                        "Orb Morph", "Solar Flare", "Alignment", "Close-Up",
                        "Meteors", "Pause/Play", "Orbit Speed", "Recenter",
                        "🚪Exit XR", "🪐 Detail", "🌕 Moon", "🌌 Solar Map",
                        "⚡ Eco Mode", "🌕 Ultra Regolith", "🌍 Earth", "🗼 Tokyo"
                };
            case LANG_JA:
                return new String[]{
                        "収束/展開", "太陽フレア", "惑星直列", "惑星アップ",
                        "流星嵐", "一時停止", "公転速度", "正面リセット",
                        "🚪ARへ戻る", "🪐 詳細", "🌕 月面", "🌌 太陽系へ",
                        "⚡ 省電力", "🌕 超高精細", "🌍 地球", "🗼 東京"
                };
            case LANG_FR:
                return new String[]{
                        "Orbe/Étendre", "Éruption", "Alignement", "Gros plan",
                        "Météores", "Pause/Lect.", "Vitesse", "Recentrer",
                        "🚪Quitter", "🪐 Détail", "🌕 Lune", "🌌 Système",
                        "⚡ Mode Éco", "🌕 Ultra Lune", "🌍 Terre", "🗼 Tokyo"
                };
            case LANG_KO:
                return new String[]{
                        "수축/전개", "태양 플레어", "행성 직렬", "행성 클로즈업",
                        "유성우", "일시정지", "공전 속도", "정면 리셋",
                        "🚪AR 복귀", "🪐 상세", "🌕 달표면", "🌌 태양계로",
                        "⚡ 절전 모드", "🌕 초고화질", "🌍 지구", "🗼 도쿄"
                };
            default:
                return new String[]{
                        "收拢/展开", "耀斑爆发", "九星连珠", "行星特写",
                        "流星风暴", "暂停/继续", "变速巡航", "重置眼前",
                        "🚪返回AR", "🪐 详细", "🌕 月球", "🌌 返回星系",
                        "⚡ 初始省电", "🌕 松软高精", "🌍 地球", "🗼 东京"
                };
        }
    }

    public static String[] getWristLabels(int lang) {
        switch (lang) {
            case LANG_ZH_TW: return new String[]{"🔍特寫", "☄️流星", "⏩變速", "🎯歸中"};
            case LANG_EN:    return new String[]{"🔍Zoom", "☄️Comet", "⏩Speed", "🎯Center"};
            case LANG_JA:    return new String[]{"🔍拡大", "☄️彗星", "⏩速度", "🎯正面"};
            case LANG_FR:    return new String[]{"🔍Zoom", "☄️Comète", "⏩Vitesse", "🎯Centrer"};
            case LANG_KO:    return new String[]{"🔍확대", "☄️혜성", "⏩속도", "🎯중앙"};
            default:         return new String[]{"🔍特写", "☄️流星", "⏩变速", "🎯归中"};
        }
    }

    public static String[] getGestureBanners(int lang) {
        switch (lang) {
            case LANG_ZH_TW:
                return new String[]{
                        "🖐 超清全手勢模式 · 下1/4視野防誤觸靜息區已開啟（躺看放胸口不誤觸）",
                        "🎯 隔空指向已鎖定 · 拇指+食指捏合即可點選星球/按鈕或拖拽旋轉",
                        "🤏 近距捏合抓取 · 正在將 3D 太陽系自由移動擺放至視野空中",
                        "↻ 遠距捏合拖拽 · 360° 自由旋轉與俯仰太陽系立體視角",
                        "🤏🤏 雙手捏合操控 · 拉開無級縮放大小 + 雙手扭轉旋轉星系",
                        "✊ 握拳手勢識別 · 萬有引力坍縮！行星正在向掌心聚攏",
                        "🖐 張開手掌識別 · 萬有引力解除，完整太陽系已展開！",
                        "✌️ V字剪刀手識別 · 啟動【九星連珠 · 行星天象對齊】！",
                        "👋 隔空揮手切換 · 已順滑切換鎖定目標星球！",
                        "☝️ 食指星塵微粒 · 揮指發射真實引力彗星進入太陽系！",
                        "🔍 行星環繞特寫 · 已放大鎖定當前星球進行微距觀察！",
                        "👌 中指+拇指捏合 · 已切換宇宙時間公轉倍速！",
                        "👍 豎大拇指識別 · 已按當前視線重新召喚歸中！",
                        "⌚ 左手掌心選單已展開 · 用右手食指輕觸掌上快捷按鈕！",
                        "🌕 已降臨靜海月表（省電模式） · 抬頭即可仰望銀河與地球",
                        "🌕 已切換至 67萬面靜海鬆軟高精月表 · 細膩粉塵質感已開啟！",
                        "⚡ 已切換至 輕量省電月表 · 4萬面低功耗清涼省電模式已開啟！",
                        "🪐 星球詳細模式 · 左右滑動選星（停1秒變大）· 伸手撥轉星球",
                        "🚀 飛船發射座艙就緒 · 請依次按下3枚起飛前檢查按鈕確認點火！",
                        "🗼 東京夜景 6DoF 立體沙盤 · 伸出裸手可直接穿過摩天大樓與東京塔！"
                };
            case LANG_EN:
                return new String[]{
                        "🖐 Bare-Hand XR Ready · Lower 1/4 Rest Zone Active (No accidental chest triggers)",
                        "🎯 Spatial Ray Locked · Pinch Thumb + Index to select planet/button or drag to spin",
                        "🤏 Direct Near-Pinch Grab · Repositioning 3D Solar System freely in mid-air",
                        "↻ Remote Pinch Orbit · 360° free rotation & tilt of the 3D Solar System",
                        "🤏🤏 Two-Hand Manipulation · Pull apart to scale + twist hands to rotate galaxy",
                        "✊ Fist Gesture Detected · Gravitational Collapse! Planets converging to palm",
                        "🖐 Open Palm Detected · Gravity released, full Solar System expanded!",
                        "✌️ Peace Sign Detected · Activating Grand Planetary Alignment!",
                        "👋 Air Wave Detected · Smoothly switched locked target planet!",
                        "☝️ Index Stardust · Flick finger to launch a gravity-slingshot comet!",
                        "🔍 Planetary Close-Up · Locked onto target planet for macro inspection!",
                        "👌 Middle + Thumb Pinch · Cycled cosmic orbital time multiplier!",
                        "👍 Thumbs-Up Detected · Recentered Solar System to your current gaze!",
                        "⌚ Left-Palm Menu Open · Tap floating wrist shortcuts with right index finger!",
                        "🌕 Landed on Mare Tranquillitatis (Eco) · Look up at Milky Way & Earth",
                        "🌕 Switched to 670K-Poly Ultra Lunar Regolith · Velvety dust micro-detail ON!",
                        "⚡ Switched to Eco Lunar Surface · Cool low-power 40K-poly terrain ON!",
                        "🪐 Planet Detail Mode · Swipe carousel (hold 1s to zoom) · Touch globe to spin",
                        "🚀 Launch Cockpit Ready · Confirm all 3 pre-flight buttons to ignite liftoff!",
                        "🗼 Tokyo Night 6DoF Diorama · Reach bare hands through skyscrapers & Tokyo Tower!"
                };
            case LANG_JA:
                return new String[]{
                        "🖐 ハンドXR準備完了 · 下部1/4誤反応防止ゾーン有効（寝転び視聴も快適）",
                        "🎯 空間レイロック · 親指＋人差し指ピンチで星やボタンを選択・ドラッグ回転",
                        "🤏 近距離ピンチ移動 · 3D太陽系を空間内の好きな位置へ自由配置中",
                        "↻ 遠隔ピンチ回転 · 3D太陽系を360°自由回転＆チルト操作中",
                        "🤏🤏 両手ピンチ操作 · 両手を広げて無段階ズーム＋ひねって銀河回転",
                        "✊ グー認識 · 重力崩壊！惑星が手のひらへ集束します",
                        "🖐 パー認識 · 重力解放、太陽系がフルサイズに展開しました！",
                        "✌️ ピースサイン認識 · 【惑星直列・グランドアライメント】発動！",
                        "👋 ハンドウェーブ認識 · ターゲット惑星をスムーズに切り替えました！",
                        "☝️ 指先スターダスト · 指を振って重力スイングバイ彗星を発射！",
                        "🔍 惑星クローズアップ · 選択中の惑星をマクロ拡大観察中！",
                        "👌 中指＋親指ピンチ · 宇宙の公転時間倍率を切り替えました！",
                        "👍 サムズアップ認識 · 現在の視線正面へ太陽系を再配置しました！",
                        "⌚ 左手ひらメニュー展開 · 右手人差し指でショートカットをタップ！",
                        "🌕 静かの海・月面着陸（省電力） · 見上げれば天の川と青い地球",
                        "🌕 67万ポリゴン超高精細月面へ切替 · 微細なレゴリス質感が有効！",
                        "⚡ 軽量省電力月面へ切替 · 低発熱4万ポリゴンモードが有効！",
                        "🪐 惑星詳細モード · 左右スワイプで選択（1秒静止で拡大）· 触れて地球儀回転",
                        "🚀 発射コックピット準備完了 · 前方の発射前点検ボタン3つを順に押して点火！",
                        "🗼 東京夜景 6DoF ジオラマ · 素手で高層ビル群と東京タワーに触れられます！"
                };
            case LANG_FR:
                return new String[]{
                        "🖐 Mode Mains Nues XR actif · Zone repos 1/4 bas activée (anti-faux contact)",
                        "🎯 Rayon verrouillé · Pincez pouce + index pour choisir ou faire pivoter",
                        "🤏 Saisie directe · Déplacement libre du système solaire 3D dans l'espace",
                        "↻ Orbite à distance · Rotation libre à 360° et inclinaison du système solaire",
                        "🤏🤏 Manipulation à 2 mains · Écartez pour zoomer + tournez pour orienter",
                        "✊ Poing fermé · Effondrement gravitationnel ! Les planètes convergent",
                        "🖐 Paume ouverte · Expansion complète du système solaire !",
                        "✌️ Signe V détecté · Alignement planétaire intégral activé !",
                        "👋 Geste de vague · Changement fluide vers la planète suivante !",
                        "☝️ Poussière d'étoile · Lancez une comète gravitationnelle du bout du doigt !",
                        "🔍 Gros plan planétaire · Observation macro de la planète verrouillée !",
                        "👌 Pincement majeur + pouce · Vitesse orbitale cosmique modifiée !",
                        "👍 Pouce levé · Système solaire recentré devant votre regard actuel !",
                        "⌚ Menu paume gauche ouvert · Touchez un raccourci avec l'index droit !",
                        "🌕 Alunissage Mer de la Tranquillité (Éco) · Admirez la Voie lactée et la Terre",
                        "🌕 Régolithe lunaire Ultra 670k polygones activé · Grain velouté haute précision !",
                        "⚡ Mode lunaire Éco activé · Terrain léger 40k polygones basse consommation !",
                        "🪐 Mode Détail · Glissez pour choisir (pause 1s = zoom) · Touchez le globe",
                        "🚀 Cockpit prêt au tir · Validez les 3 vérifications pré-vol pour décoller !",
                        "🗼 Diorama Tokyo 6DoF · Passez vos mains à travers les gratte-ciel et la Tour !"
                };
            case LANG_KO:
                return new String[]{
                        "🖐 맨손 제스처 XR 준비 완료 · 하단 1/4 오작동 방지 휴식 구역 활성화",
                        "🎯 공간 레이 조준 · 엄지+검지 핀치로 행성/버튼 선택 및 드래그 회전",
                        "🤏 근거리 핀치 잡기 · 3D 태양계를 허공 원하는 위치로 자유 이동 중",
                        "↻ 원거리 핀치 드래그 · 3D 태양계 360° 자유 회전 및 기울기 조절",
                        "🤏🤏 양손 핀치 조작 · 양손을 벌려 무단계 확대/축소 + 비틀어 은하 회전",
                        "✊ 주먹 제스처 인식 · 중력 붕괴! 행성들이 손바닥으로 모입니다",
                        "🖐 손바닥 펴기 인식 · 중력 해제, 전체 태양계가 전개되었습니다!",
                        "✌️ 브이(V) 제스처 인식 · 【행성 직렬 그랜드 얼라인먼트】 가동!",
                        "👋 손 흔들기 인식 · 목표 행성을 부드럽게 전환했습니다!",
                        "☝️ 검지 스타더스트 · 손가락을 휘둘러 중력 혜성을 발사하세요!",
                        "🔍 행성 클로즈업 · 선택한 행성을 초근접 매크로 관찰합니다!",
                        "👌 중지+엄지 핀치 · 우주 공전 시간 배속을 전환했습니다!",
                        "👍 엄지척 인식 · 현재 시선 정면으로 태양계를 다시 소환했습니다!",
                        "⌚ 왼손바닥 메뉴 열림 · 오른손 검지로 단축 버튼을 터치하세요!",
                        "🌕 고요의 바다 달 표면 착륙(절전) · 은하수와 푸른 지구를 올려다보세요",
                        "🌕 67만 폴리곤 초고화질 달 토양 전환 · 벨벳 같은 미세 먼지 질감 ON!",
                        "⚡ 초경량 절전 달 표면 전환 · 저발열 4만 폴리곤 쾌적 모드 ON!",
                        "🪐 행성 상세 모드 · 좌우 슬라이드로 선택(1초 정지 시 확대) · 손으로 지구본 회전",
                        "🚀 발사 조종석 준비 완료 · 전방 3개 발사 전 점검 버튼을 차례로 눌러 점화!",
                        "🗼 도쿄 야경 6DoF 디오라마 · 맨손으로 마천루와 도쿄타워 사이를 지나가 보세요!"
                };
            default:
                return new String[]{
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
        }
    }

    public static String[][] getBodyInfoCards(int lang) {
        switch (lang) {
            case LANG_ZH_TW:
                return new String[][]{
                        {"太陽 · SUN", "恆星核心 | 表面 5500°C | 佔太陽系質量 99.86%", "真實光球米粒紋理 · 握拳引力聚攏星系 · 食指揮動發射引力彗星"},
                        {"水星 · MERCURY", "鐵核岩質行星 | 公轉 88 天 | 晝夜溫差 600°C", "密集撞擊盆地地貌 · 隔空指向捏合或揮手即可鎖定"},
                        {"金星 · VENUS", "濃密硫酸雲層 | 公轉 225 天 | 溫室表面 465°C", "逆向自轉（太陽西升東落） · 雙手捏合可無級放大金黃雲帶"},
                        {"地球 · EARTH", "蔚藍生命家園 | 真實海陸地貌 | 晝夜雲層與城市星火", "太平洋與亞洲大陸紋理 · 指向捏合可鎖定並開啟行星環繞特寫"},
                        {"火星 · MARS", "赤鐵峽谷行星 | 公轉 687 天 | 太陽系最高火山", "奧林帕斯山與水手號大峽谷 · 指向捏合可鎖定並開啟微距觀察"},
                        {"木星 · JUPITER", "氣態巨行星之王 | 公轉 11.86 年 | 質量為地球 318 倍", "高速氨雲條帶與大紅斑超級風暴 · 高速自轉巨行星"},
                        {"土星 · SATURN", "黃金光環巨星 | 公轉 29.46 年 | 真實多層冰晶環", "雙手扭轉可傾斜星系平面，近距離欣賞真實半透明多層冰晶光環"},
                        {"天王星 · URANUS", "青藍冰巨星 | 公轉 84 年 | 自轉軸傾角高達 97.8°", "橫躺公轉的青藍甲烷冰巨星 · 中指+拇指捏合可切換公轉倍速"},
                        {"海王星 · NEPTUNE", "深藍風暴冰巨星 | 公轉 164.8 年 | 風速達 2100km/h", "深邃寶石藍風暴雲帶 · 太陽系最強超音速風暴"},
                        {"冥王星 · PLUTO", "柯伊伯帶矮行星 | 公轉 248 年 | 氮冰與甲烷冰封平原", "遙遠寒冷的柯伊伯帶冰封世界 · 握拳引力坍縮可將行星聚攏掌心"},
                        {"月球 · 靜海月壤", "預設省電月表 | 仰望2400星與銀河 · 地球與真陽", "躺看星空沉浸設計 · 可隨時切換【⚡初始省電】與【🌕鬆軟高精】"}
                };
            case LANG_EN:
                return new String[][]{
                        {"SUN · SOL", "G2V Star Core | 5,500°C Surface | 99.86% Solar System Mass", "Photosphere granulation · Fist to gather planets · Flick finger for comet"},
                        {"MERCURY", "Iron-Core Terrestrial | 88-Day Orbit | 600°C Day-Night Swing", "Ancient cratered basins · Aim & pinch or wave hand to lock target"},
                        {"VENUS", "Dense Sulfuric Clouds | 225-Day Orbit | 465°C Greenhouse", "Retrograde spin (Sun rises in west) · Two-hand pinch to zoom golden clouds"},
                        {"EARTH", "Living Ocean World | Blue Marble Continents | Clouds & City Lights", "Dynamic cloud deck & night lights · Pinch to lock & enter orbital close-up"},
                        {"MARS", "Red Canyon Planet | 687-Day Orbit | Tallest Volcano Olympus Mons", "Valles Marineris & Olympus Mons · Pinch to inspect rust-red deserts"},
                        {"JUPITER", "King of Gas Giants | 11.86-Yr Orbit | 318x Earth Mass", "Supersonic ammonia cloud bands & centuries-old Great Red Spot storm"},
                        {"SATURN", "Golden Ringed Giant | 29.46-Yr Orbit | Multi-Layer Ice Rings", "Twist two hands to tilt ring plane and inspect translucent Cassini Division"},
                        {"URANUS", "Cyan Ice Giant | 84-Yr Orbit | Extreme 97.8° Axial Tilt", "Rolls sideways along its orbit · Middle+Thumb pinch cycles orbit speed"},
                        {"NEPTUNE", "Supersonic Ice Giant | 164.8-Yr Orbit | 2,100 km/h Winds", "Deep sapphire methane clouds · Fastest supersonic winds in Solar System"},
                        {"PLUTO", "Kuiper Belt Dwarf Planet | 248-Yr Orbit | Nitrogen-Ice Plains", "Heart-shaped Sputnik Planitia · Make a fist to pull all planets to palm"},
                        {"MOON · TRANQUILLITATIS", "Lunar Regolith | 2,400 Stars & Milky Way · Earthrise Overhead", "Recline-friendly starlight view · Switch Eco or 670K-poly Ultra Regolith"}
                };
            case LANG_JA:
                return new String[][]{
                        {"太陽 · SUN", "G2V型主系列星 | 表面 5500°C | 太陽系質量の 99.86%", "光球粒状斑テクスチャ · グーで惑星集束 · 指振りで彗星発射"},
                        {"水星 · MERCURY", "鉄核岩石惑星 | 公転 88日 | 昼夜寒暖差 600°C", "無数のクレーター盆地 · レイ照射ピンチまたは手を振ってロック"},
                        {"金星 · VENUS", "濃密な硫酸雲 | 公転 225日 | 温室効果 465°C", "逆行自転（西から昇る太陽） · 両手ピンチで黄金の雲帯を拡大"},
                        {"地球 · EARTH", "生命の青い惑星 | 海陸地形 | 雲層と都市の夜景ライト", "太平洋とユーラシア大陸 · ピンチでロックし周回クローズアップ"},
                        {"火星 · MARS", "赤い大峡谷の惑星 | 公転 687日 | 太陽系最高峰オリンポス山", "マリネリス峡谷と赤い砂漠 · ピンチでマクロ観察モードへ"},
                        {"木星 · JUPITER", "巨大ガス惑星の王 | 公転 11.86年 | 地球質量の 318倍", "高速アンモニア雲帯と大赤斑スーパーストーム"},
                        {"土星 · SATURN", "黄金リングの巨星 | 公転 29.46年 | 多層氷結晶リング", "両手をひねって軌道面を傾け、半透明の氷リングを間近で鑑賞"},
                        {"天王星 · URANUS", "青緑の氷巨星 | 公転 84年 | 自転軸傾斜 97.8°", "横倒しで公転する氷惑星 · 中指＋親指ピンチで公転速度切替"},
                        {"海王星 · NEPTUNE", "深青の嵐の氷巨星 | 公転 164.8年 | 風速 2100km/h", "サファイアブルーの雲海 · 太陽系最速の超音速暴風"},
                        {"冥王星 · PLUTO", "カイパーベルト準惑星 | 公転 248年 | 窒素氷の氷原", "ハート型のスプートニク平原 · グーで惑星を手のひらへ集束"},
                        {"月 · 静かの海", "省電力月面モード | 2400の星々と天の川 · 地球と太陽", "寝転び星空鑑賞設計 · 【⚡省電力】と【🌕超高精細】を自在に切替"}
                };
            case LANG_FR:
                return new String[][]{
                        {"SOLEIL · SUN", "Étoile naine jaune | Surface 5500°C | 99,86% masse solaire", "Granulation solaire · Poing fermé = rassembler · Index = comète"},
                        {"MERCURE · MERCURY", "Planète rocheuse | Orbite 88 j | Écart thermique 600°C", "Bassins d'impact anciens · Visez et pincez pour verrouiller"},
                        {"VÉNUS · VENUS", "Nuages d'acide sulfurique | Orbite 225 j | Effet de serre 465°C", "Rotation rétrograde · Pincez à deux mains pour zoomer les nuages dorés"},
                        {"TERRE · EARTH", "Monde océanique vivant | Continents, nuages et villes illuminées", "Texture haute définition · Pincez pour observer en orbite rapprochée"},
                        {"MARS · MARS", "Planète rouge | Orbite 687 j | Volcan géant Olympus Mons", "Valles Marineris et déserts d'oxyde de fer · Pincez pour zoom macro"},
                        {"JUPITER · JUPITER", "Roi des géantes gazeuses | Orbite 11,86 ans | 318× masse Terre", "Bandes nuageuses supersoniques et Grande Tache Rouge"},
                        {"SATURNE · SATURN", "Géante aux anneaux d'or | Orbite 29,46 ans | Anneaux de glace", "Inclinez à deux mains pour admirer la division de Cassini"},
                        {"URANUS · URANUS", "Géante de glace cyan | Orbite 84 ans | Inclinaison 97,8°", "Roule sur le côté · Pincez majeur+pouce pour changer la vitesse"},
                        {"NEPTUNE · NEPTUNE", "Géante des tempêtes | Orbite 164,8 ans | Vents à 2100 km/h", "Atmosphère saphir profond · Vents supersoniques records"},
                        {"PLUTON · PLUTO", "Planète naine de Kuiper | Orbite 248 ans | Plaines d'azote glacé", "Plaine Spoutnik en cœur · Fermez le poing pour rassembler les planètes"},
                        {"LUNE · TRANQUILLITÉ", "Régolithe lunaire | 2400 étoiles, Voie lactée et lever de Terre", "Conçu pour observer allongé · Basculez entre mode Éco et Ultra"}
                };
            case LANG_KO:
                return new String[][]{
                        {"태양 · SUN", "항성 중심핵 | 표면 5,500°C | 태양계 질량의 99.86%", "광구 쌀알무늬 텍스처 · 주먹 쥐어 행성 집결 · 검지로 혜성 발사"},
                        {"수성 · MERCURY", "철핵 암석 행성 | 공전 88일 | 밤낮 일교차 600°C", "고대 충돌 분지 지형 · 조준 핀치 또는 손 흔들기로 목표 고정"},
                        {"금성 · VENUS", "짙은 황산 구름층 | 공전 225일 | 온실 표면 465°C", "역자전(서쪽에서 뜨는 해) · 양손 핀치로 황금 구름대 무단계 확대"},
                        {"지구 · EARTH", "푸른 생명의 고향 | 대륙과 바다 | 구름층 및 도시 야경 불빛", "태평양과 아시아 대륙 · 핀치로 고정 후 궤도 클로즈업 관찰"},
                        {"화성 · MARS", "붉은 협곡의 행성 | 공전 687일 | 태양계 최고봉 올림푸스산", "매리너 대협곡과 붉은 사막 · 핀치로 초근접 매크로 관찰"},
                        {"목성 · JUPITER", "가스 거대 행성의 왕 | 공전 11.86년 | 지구 질량의 318배", "초고속 암모니아 구름띠와 거대 폭풍 대적점"},
                        {"토성 · SATURN", "황금 고리 거대 행성 | 공전 29.46년 | 다층 얼음 결정 고리", "양손을 비틀어 궤도면을 기울이고 반투명 얼음 고리를 감상하세요"},
                        {"천왕성 · URANUS", "청록색 얼음 거대 행성 | 공전 84년 | 자전축 기울기 97.8°", "옆으로 누워 공전하는 메탄 얼음 행성 · 중지+엄지 핀치로 배속 전환"},
                        {"해왕성 · NEPTUNE", "심청색 폭풍 얼음 행성 | 공전 164.8년 | 풍속 2,100km/h", "깊은 사파이어빛 구름 · 태양계 최강 초음속 폭풍"},
                        {"명왕성 · PLUTO", "카이퍼 벨트 왜소행성 | 공전 248년 | 질소 얼음 평원", "하트 모양 스푸트니크 평원 · 주먹을 쥐어 행성들을 손바닥으로 집결"},
                        {"달 · 고요의 바다", "기본 절전 달 표면 | 2400개 별과 은하수 · 지구와 태양", "누워서 별 보기 최적화 · 【⚡절전】 및 【🌕초고화질】 언제든 전환"}
                };
            default:
                return new String[][]{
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
        }
    }

    public static String[] getSciFiPanelFieldLabels(int lang) {
        switch (lang) {
            case LANG_ZH_TW:
                return new String[]{
                        "直徑  DIAMETER", "質量  MASS", "公轉週期  ORBITAL PERIOD", "自轉 · 均溫  DAY / TEMP",
                        "🖐 伸手輕觸表面可像地球儀般自由轉動   ·   下方左右滑動切換星球",
                        "◀ 左右滑動選擇 · 停頓 1 秒放大 ▶"
                };
            case LANG_EN:
                return new String[]{
                        "DIAMETER", "MASS", "ORBITAL PERIOD", "ROTATION / MEAN TEMP",
                        "🖐 Reach out to spin globe directly   ·   Swipe below to switch planet",
                        "◀ Swipe to browse · Hold 1s to enlarge ▶"
                };
            case LANG_JA:
                return new String[]{
                        "直径  DIAMETER", "質量  MASS", "公転周期  ORBITAL PERIOD", "自転・平均温度  DAY / TEMP",
                        "🖐 手を伸ばして地球儀のように回転   ·   下部スワイプで惑星切替",
                        "◀ 左右スワイプで選択 · 1秒静止で拡大 ▶"
                };
            case LANG_FR:
                return new String[]{
                        "DIAMÈTRE", "MASSE", "PÉRIODE ORBITALE", "ROTATION / TEMP. MOY.",
                        "🖐 Touchez le globe pour le tourner   ·   Glissez en bas pour changer",
                        "◀ Glissez pour choisir · Pause 1s pour agrandir ▶"
                };
            case LANG_KO:
                return new String[]{
                        "지름  DIAMETER", "질량  MASS", "공전 주기  ORBITAL PERIOD", "자전 · 평균온도  DAY / TEMP",
                        "🖐 손을 뻗어 지구본처럼 직접 회전   ·   하단 좌우 슬라이드로 행성 전환",
                        "◀ 좌우 슬라이드 선택 · 1초 정지 시 확대 ▶"
                };
            default:
                return new String[]{
                        "直径  DIAMETER", "质量  MASS", "公转周期  ORBITAL PERIOD", "自转 · 均温  DAY / TEMP",
                        "🖐 伸手轻触表面可像地球仪般自由转动   ·   下方左右滑动切换星球",
                        "◀ 左右滑动选择 · 停顿 1 秒放大 ▶"
                };
        }
    }

    public static String[][] getSciFiPlanetData(int lang) {
        switch (lang) {
            case LANG_ZH_TW:
                return new String[][]{
                        {"SOL-00  //  G2V MAIN-SEQUENCE STAR", "太陽", "SUN",
                         "太陽系的引力與能量之源，核心每秒聚變六億噸氫，",
                         "沸騰的磁化電漿日冕照亮八大行星與無垠星海。",
                         "1,392,700", "km", "1.99×10³⁰", "kg", "2.3 億", "年繞銀心", "25.4", "天 · 5500°C"},
                        {"SOL-01  //  TERRESTRIAL PLANET", "水星", "MERCURY",
                         "距離太陽最近的鐵核岩質世界，幾乎沒有大氣層遮蔽，",
                         "向陽面酷熱如熔金、背陽面極寒冰封，遍布古老撞擊盆地。",
                         "4,879", "km", "3.30×10²³", "kg", "87.97", "天", "58.6", "天 · 167°C"},
                        {"SOL-02  //  TERRESTRIAL PLANET", "金星", "VENUS",
                         "被濃密硫酸雲海籠罩的超級溫室行星，自東向西逆向自轉，",
                         "璀璨金黃雲帶之下隱藏著火山密布的熾熱玄武岩高原。",
                         "12,104", "km", "4.87×10²⁴", "kg", "224.7", "天", "243", "天 · 464°C"},
                        {"SOL-03  //  HABITABLE OCEAN WORLD", "地球", "EARTH",
                         "目前已知唯一孕育生命的蔚藍綠洲，液態海洋、活躍大陸板塊",
                         "與全球磁場共同守護著生機盎然的多樣生態圈。",
                         "12,742", "km", "5.97×10²⁴", "kg", "365.25", "天", "24", "小時 · 15°C"},
                        {"SOL-04  //  TERRESTRIAL PLANET", "火星", "MARS",
                         "遍布氧化鐵赤紅沙丘的寒冷荒漠行星，擁有太陽系最高的",
                         "奧林帕斯盾狀火山與橫貫赤道四千公里的水手號大峽谷。",
                         "6,779", "km", "6.42×10²³", "kg", "687.0", "天", "24.6", "小時 · -63°C"},
                        {"SOL-05  //  JOVIAN GAS GIANT", "木星", "JUPITER",
                         "體積與質量冠絕太陽系的氫氦氣態巨王，超音速氨雲條帶",
                         "晝夜翻湧，巨大的大紅斑反氣旋風暴已持續呼嘯數百年。",
                         "139,820", "km", "1.90×10²⁷", "kg", "11.86", "年", "9.93", "小時 · -110°C"},
                        {"SOL-06  //  RINGED GAS GIANT", "土星", "SATURN",
                         "環繞著壯麗多層冰晶光環的氣態巨星，平均密度低於液態水，",
                         "寬達數萬公里的卡西尼環縫與冰晶環帶折射出柔和金輝。",
                         "116,460", "km", "5.68×10²⁶", "kg", "29.46", "年", "10.7", "小時 · -140°C"},
                        {"SOL-07  //  ICE GIANT", "天王星", "URANUS",
                         "自轉軸傾角高達 97.8°、近乎橫躺著公轉的神秘冰巨星，",
                         "高層甲烷冰晶薄霧吸收紅光，賦予它靜謐冷冽的青藍色澤。",
                         "50,724", "km", "8.68×10²⁵", "kg", "84.01", "年", "17.2", "小時 · -195°C"},
                        {"SOL-08  //  SUPERSONIC ICE GIANT", "海王星", "NEPTUNE",
                         "太陽系最外側的深藍風暴冰巨星，大氣中呼嘯著時速逾兩千公里的",
                         "超音速狂風，寶石藍雲海之上飄浮著潔白的高空甲烷卷雲。",
                         "49,244", "km", "1.02×10²⁶", "kg", "164.8", "年", "16.1", "小時 · -201°C"},
                        {"SOL-09  //  KUIPER BELT DWARF PLANET", "冥王星", "PLUTO",
                         "游弋於柯伊伯帶深處的冰封矮行星，稀薄藍色大氣層之下",
                         "舒展著心形的斯普特尼克氮冰平原與高聳的水冰山脈。",
                         "2,377", "km", "1.31×10²²", "kg", "248.0", "年", "6.39", "天 · -229°C"},
                        {"SOL-03M  //  TIDALLY LOCKED SATELLITE", "月球", "MOON",
                         "與地球潮汐鎖定的天然岩質衛星，暗色玄武岩靜海平原與明亮",
                         "高地環形山忠實銘刻了太陽系四十億年的撞擊演化史。",
                         "3,474", "km", "7.35×10²²", "kg", "27.32", "天繞地", "27.3", "天 · -23°C"}
                };
            case LANG_EN:
                return new String[][]{
                        {"SOL-00  //  G2V MAIN-SEQUENCE STAR", "SUN", "SOL",
                         "Gravitational heart of the Solar System, fusing 600M tons of hydrogen",
                         "every second while magnetized coronal plasma illuminates eight worlds.",
                         "1,392,700", "km", "1.99×10³⁰", "kg", "230M", "yr Galactic", "25.4", "d · 5500°C"},
                        {"SOL-01  //  TERRESTRIAL PLANET", "MERCURY", "SOL-I",
                         "Innermost iron-core rocky planet with virtually no atmosphere,",
                         "scorched by day and frozen by night across ancient impact basins.",
                         "4,879", "km", "3.30×10²³", "kg", "87.97", "days", "58.6", "d · 167°C"},
                        {"SOL-02  //  TERRESTRIAL PLANET", "VENUS", "SOL-II",
                         "Super-greenhouse world veiled in dense sulfuric acid clouds,",
                         "spinning retrograde above volcanic basalt highlands.",
                         "12,104", "km", "4.87×10²⁴", "kg", "224.7", "days", "243", "d · 464°C"},
                        {"SOL-03  //  HABITABLE OCEAN WORLD", "EARTH", "TERRA",
                         "Our vibrant blue oasis — liquid oceans, active tectonic plates,",
                         "and a global magnetosphere shielding a living biosphere.",
                         "12,742", "km", "5.97×10²⁴", "kg", "365.25", "days", "24.0", "hr · 15°C"},
                        {"SOL-04  //  TERRESTRIAL PLANET", "MARS", "SOL-IV",
                         "Cold iron-oxide desert world home to giant shield volcano Olympus Mons",
                         "and the 4,000-km Valles Marineris canyon system.",
                         "6,779", "km", "6.42×10²³", "kg", "687.0", "days", "24.6", "hr · -63°C"},
                        {"SOL-05  //  JOVIAN GAS GIANT", "JUPITER", "SOL-V",
                         "Colossal hydrogen-helium giant dominating planetary mass, sculpted by",
                         "supersonic jet streams and the centuries-old Great Red Spot.",
                         "139,820", "km", "1.90×10²⁷", "kg", "11.86", "yrs", "9.93", "hr · -110°C"},
                        {"SOL-06  //  RINGED GAS GIANT", "SATURN", "SOL-VI",
                         "Adorned with breathtaking multi-layered water-ice rings less dense",
                         "than liquid water, divided by the crisp Cassini Division.",
                         "116,460", "km", "5.68×10²⁶", "kg", "29.46", "yrs", "10.7", "hr · -140°C"},
                        {"SOL-07  //  ICE GIANT", "URANUS", "SOL-VII",
                         "Enigmatic cyan ice giant tilted 97.8° on its side, where high-altitude",
                         "methane haze absorbs red light into a serene glacial hue.",
                         "50,724", "km", "8.68×10²⁵", "kg", "84.01", "yrs", "17.2", "hr · -195°C"},
                        {"SOL-08  //  SUPERSONIC ICE GIANT", "NEPTUNE", "SOL-VIII",
                         "Outermost sapphire ice giant swept by 2,100 km/h supersonic winds",
                         "beneath bright streaks of high-altitude methane cirrus.",
                         "49,244", "km", "1.02×10²⁶", "kg", "164.8", "yrs", "16.1", "hr · -201°C"},
                        {"SOL-09  //  KUIPER BELT DWARF PLANET", "PLUTO", "KUIPER",
                         "Icy Kuiper Belt world where a tenuous blue haze hangs above",
                         "heart-shaped nitrogen glacier Sputnik Planitia and water-ice peaks.",
                         "2,377", "km", "1.31×10²²", "kg", "248.0", "yrs", "6.39", "d · -229°C"},
                        {"SOL-03M  //  TIDALLY LOCKED SATELLITE", "MOON", "LUNA",
                         "Earth's tidally locked companion whose dark basalt maria and ancient",
                         "cratered highlands preserve four billion years of solar history.",
                         "3,474", "km", "7.35×10²²", "kg", "27.32", "days", "27.3", "d · -23°C"}
                };
            case LANG_JA:
                return new String[][]{
                        {"SOL-00  //  G2V MAIN-SEQUENCE STAR", "太陽", "SUN",
                         "毎秒6億トンの水素を核融合する太陽系の重力とエネルギーの源。",
                         "灼熱の磁化プラズマコロナが8つの惑星と星海を照らし出します。",
                         "1,392,700", "km", "1.99×10³⁰", "kg", "2.3億", "年・銀河周回", "25.4", "日 · 5500°C"},
                        {"SOL-01  //  TERRESTRIAL PLANET", "水星", "MERCURY",
                         "太陽に最も近い鉄核の岩石惑星。大気がほぼ存在せず、",
                         "灼熱の昼面と極寒の夜面に太古の衝突盆地が刻まれています。",
                         "4,879", "km", "3.30×10²³", "kg", "87.97", "日", "58.6", "日 · 167°C"},
                        {"SOL-02  //  TERRESTRIAL PLANET", "金星", "VENUS",
                         "分厚い硫酸の雲に覆われた超温室惑星。東から西へ逆行自転し、",
                         "黄金の雲の下には火山が広がる灼熱の玄武岩大地が眠ります。",
                         "12,104", "km", "4.87×10²⁴", "kg", "224.7", "日", "243", "日 · 464°C"},
                        {"SOL-03  //  HABITABLE OCEAN WORLD", "地球", "EARTH",
                         "生命を育む唯一の青いオアシス。液体の海、活発なプレート、",
                         "そして磁気圏が豊かな生態系を守り続けています。",
                         "12,742", "km", "5.97×10²⁴", "kg", "365.25", "日", "24", "時間 · 15°C"},
                        {"SOL-04  //  TERRESTRIAL PLANET", "火星", "MARS",
                         "酸化鉄の赤い砂丘が広がる寒冷な砂漠惑星。太陽系最高峰の",
                         "オリンポス火山と全長4000kmのマリネリス大峡谷を擁します。",
                         "6,779", "km", "6.42×10²³", "kg", "687.0", "日", "24.6", "時間 · -63°C"},
                        {"SOL-05  //  JOVIAN GAS GIANT", "木星", "JUPITER",
                         "太陽系最大の質量と体積を誇る水素・ヘリウムの巨大ガス惑星。",
                         "超音速の雲帯と数百年続く巨大な渦「大赤斑」が渦巻きます。",
                         "139,820", "km", "1.90×10²⁷", "kg", "11.86", "年", "9.93", "時間 · -110°C"},
                        {"SOL-06  //  RINGED GAS GIANT", "土星", "SATURN",
                         "美しい多層の氷結晶リングをまとったガス巨星。水より軽い平均密度と",
                         "カッシーニの間隙が織りなす黄金の輝きが特徴です。",
                         "116,460", "km", "5.68×10²⁶", "kg", "29.46", "年", "10.7", "時間 · -140°C"},
                        {"SOL-07  //  ICE GIANT", "天王星", "URANUS",
                         "自転軸が97.8°傾き、横倒しで公転する神秘の氷巨星。",
                         "上層のメタン氷雲が赤色光を吸収し、静謐な青緑色に輝きます。",
                         "50,724", "km", "8.68×10²⁵", "kg", "84.01", "年", "17.2", "時間 · -195°C"},
                        {"SOL-08  //  SUPERSONIC ICE GIANT", "海王星", "NEPTUNE",
                         "太陽系最外縁の深青の氷巨星。時速2,100kmを超える超音速の嵐と",
                         "サファイア色の雲海に浮かぶ白いメタン巻雲が観測されます。",
                         "49,244", "km", "1.02×10²⁶", "kg", "164.8", "年", "16.1", "時間 · -201°C"},
                        {"SOL-09  //  KUIPER BELT DWARF PLANET", "冥王星", "PLUTO",
                         "カイパーベルト深部を巡る氷の準惑星。淡い青色の大気の下に",
                         "ハート型の窒素氷原スプートニク平原と氷の山脈が広がります。",
                         "2,377", "km", "1.31×10²²", "kg", "248.0", "年", "6.39", "日 · -229°C"},
                        {"SOL-03M  //  TIDALLY LOCKED SATELLITE", "月", "MOON",
                         "地球と潮汐ロックした天然衛星。暗い玄武岩の「海」と明るい高地の",
                         "クレーターが太陽系40億年の歴史を今に伝えます。",
                         "3,474", "km", "7.35×10²²", "kg", "27.32", "日", "27.3", "日 · -23°C"}
                };
            case LANG_FR:
                return new String[][]{
                        {"SOL-00  //  G2V MAIN-SEQUENCE STAR", "SOLEIL", "SUN",
                         "Cœur gravitationnel du système solaire fusionnant 600 M de tonnes",
                         "d'hydrogène par seconde sous une couronne de plasma magnétique.",
                         "1 392 700", "km", "1,99×10³⁰", "kg", "230 M", "ans Galaxie", "25,4", "j · 5500°C"},
                        {"SOL-01  //  TERRESTRIAL PLANET", "MERCURE", "MERCURY",
                         "Monde rocheux à noyau de fer le plus proche du Soleil, sans atmosphère,",
                         "brûlant le jour et glacé la nuit sur d'anciens cratères.",
                         "4 879", "km", "3,30×10²³", "kg", "87,97", "jours", "58,6", "j · 167°C"},
                        {"SOL-02  //  TERRESTRIAL PLANET", "VÉNUS", "VENUS",
                         "Planète à super-effet de serre sous d'épais nuages sulfuriques,",
                         "tournant à rebours au-dessus de hauts plateaux volcaniques.",
                         "12 104", "km", "4,87×10²⁴", "kg", "224,7", "jours", "243", "j · 464°C"},
                        {"SOL-03  //  HABITABLE OCEAN WORLD", "TERRE", "EARTH",
                         "Unique oasis bleue abritant la vie : océans liquides, tectonique active",
                         "et magnétosphère protectrice veillant sur la biosphère.",
                         "12 742", "km", "5,97×10²⁴", "kg", "365,25", "jours", "24,0", "h · 15°C"},
                        {"SOL-04  //  TERRESTRIAL PLANET", "MARS", "MARS",
                         "Désert froid d'oxyde de fer abritant le volcan géant Olympus Mons",
                         "et le canyon Valles Marineris long de 4 000 kilomètres.",
                         "6 779", "km", "6,42×10²³", "kg", "687,0", "jours", "24,6", "h · -63°C"},
                        {"SOL-05  //  JOVIAN GAS GIANT", "JUPITER", "JUPITER",
                         "Roi des géantes gazeuses d'hydrogène et d'hélium, sculpté par des",
                         "courants-jets supersoniques et la Grande Tache Rouge séculaire.",
                         "139 820", "km", "1,90×10²⁷", "kg", "11,86", "ans", "9,93", "h · -110°C"},
                        {"SOL-06  //  RINGED GAS GIANT", "SATURNE", "SATURN",
                         "Couronnée de majestueux anneaux de glace d'eau moins denses que l'eau,",
                         "ciselés par la célèbre division de Cassini aux reflets dorés.",
                         "116 460", "km", "5,68×10²⁶", "kg", "29,46", "ans", "10,7", "h · -140°C"},
                        {"SOL-07  //  ICE GIANT", "URANUS", "URANUS",
                         "Mystérieuse géante de glace inclinée à 97,8°, roulant sur son orbite",
                         "dans une brume de méthane à l'éclat bleu-vert polaire.",
                         "50 724", "km", "8,68×10²⁵", "kg", "84,01", "ans", "17,2", "h · -195°C"},
                        {"SOL-08  //  SUPERSONIC ICE GIANT", "NEPTUNE", "NEPTUNE",
                         "Géante de glace saphir balayée par des vents supersoniques à 2 100 km/h",
                         "sous de fins cirrus blancs de méthane en haute altitude.",
                         "49 244", "km", "1,02×10²⁶", "kg", "164,8", "ans", "16,1", "h · -201°C"},
                        {"SOL-09  //  KUIPER BELT DWARF PLANET", "PLUTON", "PLUTO",
                         "Monde glacé de la ceinture de Kuiper où brille le glacier d'azote",
                         "en forme de cœur Sputnik Planitia sous une fine brume bleutée.",
                         "2 377", "km", "1,31×10²²", "kg", "248,0", "ans", "6,39", "j · -229°C"},
                        {"SOL-03M  //  TIDALLY LOCKED SATELLITE", "LUNE", "MOON",
                         "Compagne rocheuse verrouillée par les marées terrestres, gardienne",
                         "de quatre milliards d'années de cratères et de mers basaltiques.",
                         "3 474", "km", "7,35×10²²", "kg", "27,32", "jours", "27,3", "j · -23°C"}
                };
            case LANG_KO:
                return new String[][]{
                        {"SOL-00  //  G2V MAIN-SEQUENCE STAR", "태양", "SUN",
                         "매초 6억 톤의 수소를 핵융합하는 태양계 중력과 에너지의 근원,",
                         "끓어오르는 자기 플라즈마 코로나가 여덟 행성과 우주를 비춥니다.",
                         "1,392,700", "km", "1.99×10³⁰", "kg", "2.3억", "년 은하공전", "25.4", "일 · 5500°C"},
                        {"SOL-01  //  TERRESTRIAL PLANET", "수성", "MERCURY",
                         "태양에서 가장 가까운 철핵 암석 행성으로 대기가 거의 없으며,",
                         "작열하는 낮과 극한의 밤 속에 고대 충돌 분지가 새겨져 있습니다.",
                         "4,879", "km", "3.30×10²³", "kg", "87.97", "일", "58.6", "일 · 167°C"},
                        {"SOL-02  //  TERRESTRIAL PLANET", "금성", "VENUS",
                         "두꺼운 황산 구름에 뒤덮인 초온실 행성으로 동에서 서로 역자전하며,",
                         "황금빛 구름대 아래 뜨거운 현무암 화산 고원이 숨겨져 있습니다.",
                         "12,104", "km", "4.87×10²⁴", "kg", "224.7", "일", "243", "일 · 464°C"},
                        {"SOL-03  //  HABITABLE OCEAN WORLD", "지구", "EARTH",
                         "생명을 품은 유일한 푸른 오아시스, 액체 바다와 역동적인 대륙판,",
                         "그리고 지구 자기장이 풍요로운 생태계를 수호합니다.",
                         "12,742", "km", "5.97×10²⁴", "kg", "365.25", "일", "24", "시간 · 15°C"},
                        {"SOL-04  //  TERRESTRIAL PLANET", "화성", "MARS",
                         "산화철 붉은 모래언덕이 펼쳐진 한랭 사막 행성, 태양계 최고봉",
                         "올림푸스 화산과 4,000km 길이의 매리너 대협곡을 품고 있습니다.",
                         "6,779", "km", "6.42×10²³", "kg", "687.0", "일", "24.6", "시간 · -63°C"},
                        {"SOL-05  //  JOVIAN GAS GIANT", "목성", "JUPITER",
                         "태양계 최대 질량과 부피를 자랑하는 수소·헬륨 가스 거대 행성,",
                         "초음속 암모니아 구름띠와 수백 년 지속된 대적점 폭풍이 휘몰아칩니다.",
                         "139,820", "km", "1.90×10²⁷", "kg", "11.86", "년", "9.93", "시간 · -110°C"},
                        {"SOL-06  //  RINGED GAS GIANT", "토성", "SATURN",
                         "장엄한 다층 얼음 결정 고리에 둘러싸인 가스 거성, 물보다 낮은 평균 밀도와",
                         "카시니 간극이 빚어내는 은은한 황금빛 고리가 빛납니다.",
                         "116,460", "km", "5.68×10²⁶", "kg", "29.46", "년", "10.7", "시간 · -140°C"},
                        {"SOL-07  //  ICE GIANT", "천왕성", "URANUS",
                         "자전축이 97.8° 기울어져 옆으로 누워 공전하는 신비로운 얼음 거성,",
                         "상층 메탄 얼음 안개가 붉은빛을 흡수해 청록색 빛을 띱니다.",
                         "50,724", "km", "8.68×10²⁵", "kg", "84.01", "년", "17.2", "시간 · -195°C"},
                        {"SOL-08  //  SUPERSONIC ICE GIANT", "해왕성", "NEPTUNE",
                         "태양계 최외곽의 깊은 사파이어빛 얼음 거성, 시속 2,100km가 넘는",
                         "초음속 폭풍 위로 새하얀 고고도 메탄 권운이 떠다닙니다.",
                         "49,244", "km", "1.02×10²⁶", "kg", "164.8", "년", "16.1", "시간 · -201°C"},
                        {"SOL-09  //  KUIPER BELT DWARF PLANET", "명왕성", "PLUTO",
                         "카이퍼 벨트 심연을 유영하는 얼음 왜소행성, 옅은 푸른 대기 아래",
                         "하트 모양 스푸트니크 질소 빙원과 물얼음 산맥이 펼쳐집니다.",
                         "2,377", "km", "1.31×10²²", "kg", "248.0", "년", "6.39", "일 · -229°C"},
                        {"SOL-03M  //  TIDALLY LOCKED SATELLITE", "달", "MOON",
                         "지구와 조석 고정된 자연 암석 위성, 어두운 현무암 고요의 바다와",
                         "밝은 고지대 크레이터가 40억 년의 충돌 역사를 간직하고 있습니다.",
                         "3,474", "km", "7.35×10²²", "kg", "27.32", "일", "27.3", "일 · -23°C"}
                };
            default:
                return new String[][]{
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
        }
    }

    public static String[][] getLaunchChecklistDefs(int lang) {
        switch (lang) {
            case LANG_ZH_TW:
                return new String[][]{
                        {"SYS-01  //  COMM LINK",   "通信狀態清晰",   "待確認 · 按下檢查鍵", "✔ 通信狀態清晰",   "LINK CLEAR · 信道鎖定"},
                        {"SYS-02  //  SUIT SEAL",   "太空衣氣密正常", "待確認 · 按下檢查鍵", "✔ 太空衣氣密正常", "SEAL NOMINAL · 101.3 kPa"},
                        {"SYS-03  //  FLIGHT GO",   "發射準備到位",   "待確認 · 按下解鎖鍵", "✔ 發射準備到位",   "ALL SYSTEMS GO · 點火授權"}
                };
            case LANG_EN:
                return new String[][]{
                        {"SYS-01  //  COMM LINK",   "COMM LINK CLEAR",  "STANDBY · Tap to verify", "✔ COMM LINK CLEAR",  "LINK LOCKED · TELEMETRY OK"},
                        {"SYS-02  //  SUIT SEAL",   "SUIT SEAL NOMINAL","STANDBY · Tap to verify", "✔ SUIT SEAL NOMINAL","CABIN 101.3 kPa · VERIFIED"},
                        {"SYS-03  //  FLIGHT GO",   "LAUNCH READY GO",  "STANDBY · Tap to arm",    "✔ LAUNCH READY GO",  "ALL SYSTEMS GO · IGNITION"}
                };
            case LANG_JA:
                return new String[][]{
                        {"SYS-01  //  COMM LINK",   "通信リンク良好",   "未確認 · 点検キーを押す", "✔ 通信リンク良好",   "LINK CLEAR · 回線ロック"},
                        {"SYS-02  //  SUIT SEAL",   "船外服気密正常",   "未確認 · 点検キーを押す", "✔ 船外服気密正常",   "SEAL NOMINAL · 101.3 kPa"},
                        {"SYS-03  //  FLIGHT GO",   "発射シーケンス準備","未確認 · ロック解除キー", "✔ 発射準備完了",     "ALL SYSTEMS GO · 点火承認"}
                };
            case LANG_FR:
                return new String[][]{
                        {"SYS-01  //  COMM LINK",   "LIAISON COMM OK",   "ATTENTE · Appuyer vérif.", "✔ LIAISON COMM OK",   "CANAL VERROUILLÉ · OK"},
                        {"SYS-02  //  SUIT SEAL",   "ÉTANCHÉITÉ COMBI.", "ATTENTE · Appuyer vérif.", "✔ ÉTANCHÉITÉ COMBI.", "PRESS. 101,3 kPa · OK"},
                        {"SYS-03  //  FLIGHT GO",   "PRÊT AU DÉCOLLAGE", "ATTENTE · Armer le tir",   "✔ PRÊT AU DÉCOLLAGE", "ALL SYSTEMS GO · MISE À FEU"}
                };
            case LANG_KO:
                return new String[][]{
                        {"SYS-01  //  COMM LINK",   "통신 상태 양호",   "대기 중 · 점검 키 터치", "✔ 통신 상태 양호",   "LINK CLEAR · 채널 잠금"},
                        {"SYS-02  //  SUIT SEAL",   "우주복 기밀 정상", "대기 중 · 점검 키 터치", "✔ 우주복 기밀 정상", "SEAL NOMINAL · 101.3 kPa"},
                        {"SYS-03  //  FLIGHT GO",   "발사 준비 완료",   "대기 중 · 잠금해제 터치", "✔ 발사 준비 완료",   "ALL SYSTEMS GO · 점화 승인"}
                };
            default:
                return new String[][]{
                        {"SYS-01  //  COMM LINK",   "通信状态清晰",   "待确认 · 按下检查键", "✔ 通信状态清晰",   "LINK CLEAR · 信道锁定"},
                        {"SYS-02  //  SUIT SEAL",   "航天服气密正常", "待确认 · 按下检查键", "✔ 航天服气密正常", "SEAL NOMINAL · 101.3 kPa"},
                        {"SYS-03  //  FLIGHT GO",   "发射准备到位",   "待确认 · 按下解锁键", "✔ 发射准备到位",   "ALL SYSTEMS GO · 点火授权"}
                };
        }
    }

    public static String[] getLaunchHeaderStrings(int lang, int doneCount) {
        boolean allGo = (doneCount >= 3);
        switch (lang) {
            case LANG_ZH_TW:
                return new String[]{
                        allGo ? "✔ 起飛前檢查 [3/3] 全部確認 · 右側玻璃即時影片已啟動！"
                              : ("🚀 起飛前檢查 [" + doneCount + "/3]  ·  請依次按下下方三枚確認按鈕"),
                        allGo ? "ALL INTERLOCKS GREEN  //  SYNCHRONIZED LIFTOFF SEQUENCE ACTIVE"
                              : "手指輕觸或隔空捏合確認  ·  全部就緒後播放即時影片並同步點火起飛"
                };
            case LANG_EN:
                return new String[]{
                        allGo ? "✔ PRE-FLIGHT CHECK [3/3] COMPLETE · LIVE CANOPY FEED ACTIVE!"
                              : ("🚀 PRE-FLIGHT CHECK [" + doneCount + "/3]  ·  Confirm all 3 buttons below"),
                        allGo ? "ALL INTERLOCKS GREEN  //  SYNCHRONIZED LIFTOFF SEQUENCE ACTIVE"
                              : "Touch directly or aim & pinch  ·  Auto-starts live launch video & liftoff"
                };
            case LANG_JA:
                return new String[]{
                        allGo ? "✔ 発射前点検 [3/3] 全項目確認 · 右窓ライブ映像スタート！"
                              : ("🚀 発射前点検 [" + doneCount + "/3]  ·  下の3つの確認ボタンを順に押してください"),
                        allGo ? "ALL INTERLOCKS GREEN  //  SYNCHRONIZED LIFTOFF SEQUENCE ACTIVE"
                              : "直接タッチまたは遠隔ピンチで確認  ·  全完了でライブ映像＆同時点火リフトオフ"
                };
            case LANG_FR:
                return new String[]{
                        allGo ? "✔ VÉRIF. PRÉ-VOL [3/3] VALIDÉE · VIDÉO EN DIRECT ACTIVÉE !"
                              : ("🚀 VÉRIF. PRÉ-VOL [" + doneCount + "/3]  ·  Validez les 3 boutons ci-dessous"),
                        allGo ? "ALL INTERLOCKS GREEN  //  SYNCHRONIZED LIFTOFF SEQUENCE ACTIVE"
                              : "Touchez ou pincez à distance  ·  Déclenche la vidéo en direct et la mise à feu"
                };
            case LANG_KO:
                return new String[]{
                        allGo ? "✔ 발사 전 점검 [3/3] 전체 확인 · 우측 창문 실시간 영상 가동!"
                              : ("🚀 발사 전 점검 [" + doneCount + "/3]  ·  아래 3개 확인 버튼을 차례로 눌러주세요"),
                        allGo ? "ALL INTERLOCKS GREEN  //  SYNCHRONIZED LIFTOFF SEQUENCE ACTIVE"
                              : "직접 터치하거나 원거리 핀치로 확인  ·  전체 완료 시 실시간 발사 영상 및 동시 점화"
                };
            default:
                return new String[]{
                        allGo ? "✔ 起飞前检查 [3/3] 全部确认 · 右侧玻璃实时视频已启动！"
                              : ("🚀 起飞前检查 [" + doneCount + "/3]  ·  请依次按下下方三枚确认按钮"),
                        allGo ? "ALL INTERLOCKS GREEN  //  SYNCHRONIZED LIFTOFF SEQUENCE ACTIVE"
                              : "手指轻触或隔空捏合确认  ·  全部就绪后播放实时视频并同步点火起飞"
                };
        }
    }

    public static String[] getRightGlassStandbyStrings(int lang) {
        switch (lang) {
            case LANG_ZH_TW:
                return new String[]{
                        "● STANDBY HOLD",
                        "即時發射影片待命",
                        "請先在前方控制台完成 3 項起飛前檢查確認：",
                        "① 通信狀態清晰   ·   ② 太空衣氣密正常   ·   ③ 發射準備到位"
                };
            case LANG_EN:
                return new String[]{
                        "● STANDBY HOLD",
                        "LIVE LAUNCH FEED STANDBY",
                        "Complete all 3 Pre-Flight Checks on front console:",
                        "① Comm Link Clear   ·   ② Suit Seal Nominal   ·   ③ Launch Ready Go"
                };
            case LANG_JA:
                return new String[]{
                        "● STANDBY HOLD",
                        "リアルタイム発射映像 待機中",
                        "前方コンソールで3項目の発射前点検を完了してください：",
                        "① 通信リンク良好   ·   ② 船外服気密正常   ·   ③ 発射準備完了"
                };
            case LANG_FR:
                return new String[]{
                        "● EN ATTENTE",
                        "FLUX VIDÉO DE TIR EN ATTENTE",
                        "Validez d'abord les 3 vérifications sur la console avant :",
                        "① Liaison Comm OK   ·   ② Étanchéité Combi.   ·   ③ Prêt au Décollage"
                };
            case LANG_KO:
                return new String[]{
                        "● STANDBY HOLD",
                        "실시간 발사 영상 대기 중",
                        "전방 콘솔에서 3가지 발사 전 점검을 먼저 완료해 주세요:",
                        "① 통신 상태 양호   ·   ② 우주복 기밀 정상   ·   ③ 발사 준비 완료"
                };
            default:
                return new String[]{
                        "● STANDBY HOLD",
                        "实时发射视频待命",
                        "请先在前方控制台完成 3 项起飞前检查确认：",
                        "① 通信状态清晰   ·   ② 航天服气密正常   ·   ③ 发射准备到位"
                };
        }
    }
}
