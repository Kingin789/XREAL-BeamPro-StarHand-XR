/**
 * StarHand Universe XR — 6-Language Web Touch & Dual-Screen Controller Localization
 * Supports: zh-CN (简体), zh-TW (繁體), en (English), ja (日本語), fr (Français), ko (한국어)
 */
(function () {
    'use strict';

    const PACKS = {
        'zh-CN': {
            brandTitle: '星际手控宇宙 XR',
            brandSub: 'XREAL 裸手全手势 6DoF',
            overview: '全景星系',
            planets: ['太阳', '水星', '金星', '地球', '火星', '木星', '土星', '天王星', '海王星', '冥王星'],
            ctrlPlanets: ['🌌 全景', '☀️ 太阳', '水星', '金星', '🌍 地球', '火星', '🪐 木星', '💍 土星', '天王星', '海王星', '冥王星'],
            rot: '↻ 拖拽旋转', dolly: '⇕ 拖拽拉近/远离', pan: '✥ 拖拽平移',
            pause: '⏸ 暂停公转', speed: '⏩ 速率 1x', labels: '🏷 标签', reset: '🎯 复位',
            orbMorph: '🔮 收纳悬浮球', flare: '☀️ 太阳耀斑', align: '🪐 九星连珠',
            bgMode: '🕶 XR纯黑透视', sbs: '🖐 真出屏SBS立体', minHud: '👁 极简沉浸',
            zoomIn: '拉近', zoomOut: '远离', zoomThumb: '远近',
            macro: '🔍 贴脸微距', nextP: '🚀 下一颗', backOv: '🌌 返回全景',
            ctrlStatus: '🖐 星际手控宇宙 XR · 眼镜立体与手势伴侣已就绪',
            ctrlSub: '若眼镜尚未进入3D，请长按眼镜腿「亮度＋」键 2 秒切入 3840x1080 SBS 模式',
            ctrlPadTitle: '🌌 空间盲操触控区（单指旋转 / 双指缩放）',
            ctrlPadHint: '眼睛看前方真实空间中的 3D 太阳系悬浮球，伸出另一只手即可穿过球体！<br/>单指滑动：360° 旋转星系 ｜ 双指捏合：缩放大小 ｜ 双击：全景复位',
            ctrlOrb: '🔮 收纳/展开', ctrlFlare: '☀️ 太阳耀斑', ctrlAlign: '🪐 九星连珠', ctrlPocket: '🔒 放回裤兜省电'
        },
        'zh-TW': {
            brandTitle: '星際手控宇宙 XR',
            brandSub: 'XREAL 裸手全手勢 6DoF',
            overview: '全景星系',
            planets: ['太陽', '水星', '金星', '地球', '火星', '木星', '土星', '天王星', '海王星', '冥王星'],
            ctrlPlanets: ['🌌 全景', '☀️ 太陽', '水星', '金星', '🌍 地球', '火星', '🪐 木星', '💍 土星', '天王星', '海王星', '冥王星'],
            rot: '↻ 拖拽旋轉', dolly: '⇕ 拖拽拉近/遠離', pan: '✥ 拖拽平移',
            pause: '⏸ 暫停公轉', speed: '⏩ 速率 1x', labels: '🏷 標籤', reset: '🎯 復位',
            orbMorph: '🔮 收納懸浮球', flare: '☀️ 太陽耀斑', align: '🪐 九星連珠',
            bgMode: '🕶 XR純黑透視', sbs: '🖐 真出屏SBS立體', minHud: '👁 極簡沉浸',
            zoomIn: '拉近', zoomOut: '遠離', zoomThumb: '遠近',
            macro: '🔍 貼臉微距', nextP: '🚀 下一顆', backOv: '🌌 返回全景',
            ctrlStatus: '🖐 星際手控宇宙 XR · 眼鏡立體與手勢伴侶已就緒',
            ctrlSub: '若眼鏡尚未進入3D，請長按眼鏡腿「亮度＋」鍵 2 秒切入 3840x1080 SBS 模式',
            ctrlPadTitle: '🌌 空間盲操觸控區（單指旋轉 / 雙指縮放）',
            ctrlPadHint: '眼睛看前方真實空間中的 3D 太陽系懸浮球，伸出另一隻手即可穿過球體！<br/>單指滑動：360° 旋轉星系 ｜ 雙指捏合：縮放大小 ｜ 雙擊：全景復位',
            ctrlOrb: '🔮 收納/展開', ctrlFlare: '☀️ 太陽耀斑', ctrlAlign: '🪐 九星連珠', ctrlPocket: '🔒 放回口袋省電'
        },
        'en': {
            brandTitle: 'StarHand Universe XR',
            brandSub: 'XREAL Bare-Hand 6DoF',
            overview: 'Solar Overview',
            planets: ['Sun', 'Mercury', 'Venus', 'Earth', 'Mars', 'Jupiter', 'Saturn', 'Uranus', 'Neptune', 'Pluto'],
            ctrlPlanets: ['🌌 All', '☀️ Sun', 'Mercury', 'Venus', '🌍 Earth', 'Mars', '🪐 Jupiter', '💍 Saturn', 'Uranus', 'Neptune', 'Pluto'],
            rot: '↻ Drag Rotate', dolly: '⇕ Drag Zoom', pan: '✥ Drag Pan',
            pause: '⏸ Pause', speed: '⏩ Speed 1x', labels: '🏷 Labels', reset: '🎯 Reset',
            orbMorph: '🔮 Collapse Orb', flare: '☀️ Solar Flare', align: '🪐 Alignment',
            bgMode: '🕶 Pure AR Black', sbs: '🖐 Pop-Out 3D SBS', minHud: '👁 Minimal HUD',
            zoomIn: 'Near', zoomOut: 'Far', zoomThumb: 'Zoom',
            macro: '🔍 Macro Zoom', nextP: '🚀 Next', backOv: '🌌 Overview',
            ctrlStatus: '🖐 StarHand Universe XR · Glasses Stereo & Companion Ready',
            ctrlSub: 'Hold Brightness+ on glasses temple for 2s to switch to 3840x1080 3D SBS mode',
            ctrlPadTitle: '🌌 Spatial Blind Trackpad (1-Finger Spin / 2-Finger Pinch)',
            ctrlPadHint: 'Look ahead at the 3D Solar Orb in space and reach your hand right through it!<br/>1-Finger Drag: 360° Rotate | 2-Finger Pinch: Zoom | Double-Tap: Reset',
            ctrlOrb: '🔮 Orb Morph', ctrlFlare: '☀️ Solar Flare', ctrlAlign: '🪐 Alignment', ctrlPocket: '🔒 Pocket Lock'
        },
        'ja': {
            brandTitle: 'スターハンド宇宙 XR',
            brandSub: 'XREAL ハンド6DoF空間',
            overview: '太陽系全体',
            planets: ['太陽', '水星', '金星', '地球', '火星', '木星', '土星', '天王星', '海王星', '冥王星'],
            ctrlPlanets: ['🌌 全体', '☀️ 太陽', '水星', '金星', '🌍 地球', '火星', '🪐 木星', '💍 土星', '天王星', '海王星', '冥王星'],
            rot: '↻ ドラッグ回転', dolly: '⇕ 遠近ズーム', pan: '✥ 平行移動',
            pause: '⏸ 一時停止', speed: '⏩ 速度 1x', labels: '🏷 ラベル', reset: '🎯 リセット',
            orbMorph: '🔮 オーブ収納', flare: '☀️ 太陽フレア', align: '🪐 惑星直列',
            bgMode: '🕶 AR純黒透過', sbs: '🖐 飛び出す3D SBS', minHud: '👁 シンプル表示',
            zoomIn: '近く', zoomOut: '遠く', zoomThumb: '遠近',
            macro: '🔍 マクロ拡大', nextP: '🚀 次へ', backOv: '🌌 全体へ戻る',
            ctrlStatus: '🖐 スターハンド宇宙 XR · グラス3D＆コンパニオン準備完了',
            ctrlSub: '3Dにならない場合はテンプルの「輝度＋」を2秒長押ししてSBSモードへ切替',
            ctrlPadTitle: '🌌 空間ブラインドパッド（1本指回転 / 2本指ズーム）',
            ctrlPadHint: '前方の3D太陽系オーブを見ながら、もう片方の手を伸ばして触れられます！<br/>1本指スライド：360°回転 ｜ 2本指ピンチ：拡大縮小 ｜ ダブルタップ：リセット',
            ctrlOrb: '🔮 収束/展開', ctrlFlare: '☀️ 太陽フレア', ctrlAlign: '🪐 惑星直列', ctrlPocket: '🔒 ポケット省電力'
        },
        'fr': {
            brandTitle: 'Univers StarHand XR',
            brandSub: 'XREAL Mains Nues 6DoF',
            overview: 'Vue Globale',
            planets: ['Soleil', 'Mercure', 'Vénus', 'Terre', 'Mars', 'Jupiter', 'Saturne', 'Uranus', 'Neptune', 'Pluton'],
            ctrlPlanets: ['🌌 Tout', '☀️ Soleil', 'Mercure', 'Vénus', '🌍 Terre', 'Mars', '🪐 Jupiter', '💍 Saturne', 'Uranus', 'Neptune', 'Pluton'],
            rot: '↻ Tourner', dolly: '⇕ Zoomer', pan: '✥ Déplacer',
            pause: '⏸ Pause', speed: '⏩ Vitesse 1x', labels: '🏷 Noms', reset: '🎯 Recentrer',
            orbMorph: '🔮 Plier Orbe', flare: '☀️ Éruption', align: '🪐 Alignement',
            bgMode: '🕶 Noir AR Pur', sbs: '🖐 3D SBS Relief', minHud: '👁 HUD Minimal',
            zoomIn: 'Près', zoomOut: 'Loin', zoomThumb: 'Zoom',
            macro: '🔍 Gros Plan', nextP: '🚀 Suivant', backOv: '🌌 Vue Globale',
            ctrlStatus: '🖐 Univers StarHand XR · Lunettes 3D & Console Prêtes',
            ctrlSub: 'Maintenez « Luminosité + » 2 s sur la branche pour activer le mode 3D SBS',
            ctrlPadTitle: '🌌 Pavé Tactile Spatial (1 Doigt Rotation / 2 Doigts Zoom)',
            ctrlPadHint: 'Regardez le système solaire 3D devant vous et passez la main à travers !<br/>1 Doigt : Rotation 360° | 2 Doigts : Zoom | Double-clic : Recentrer',
            ctrlOrb: '🔮 Orbe/Étendre', ctrlFlare: '☀️ Éruption', ctrlAlign: '🪐 Alignement', ctrlPocket: '🔒 Mode Poche'
        },
        'ko': {
            brandTitle: '스타핸드 유니버스 XR',
            brandSub: 'XREAL 맨손 제스처 6DoF',
            overview: '태양계 전경',
            planets: ['태양', '수성', '금성', '지구', '화성', '목성', '토성', '천왕성', '해왕성', '명왕성'],
            ctrlPlanets: ['🌌 전경', '☀️ 태양', '수성', '금성', '🌍 지구', '화성', '🪐 목성', '💍 토성', '천왕성', '해왕성', '명왕성'],
            rot: '↻ 드래그 회전', dolly: '⇕ 원근 줌', pan: '✥ 드래그 이동',
            pause: '⏸ 일시정지', speed: '⏩ 배속 1x', labels: '🏷 라벨', reset: '🎯 리셋',
            orbMorph: '🔮 오브 수축', flare: '☀️ 태양 플레어', align: '🪐 행성 직렬',
            bgMode: '🕶 순수 AR 블랙', sbs: '🖐 입체 3D SBS', minHud: '👁 미니멀 HUD',
            zoomIn: '확대', zoomOut: '축소', zoomThumb: '원근',
            macro: '🔍 초근접 줌', nextP: '🚀 다음 행성', backOv: '🌌 전경 복귀',
            ctrlStatus: '🖐 스타핸드 유니버스 XR · 글래스 입체 & 컴패니언 준비 완료',
            ctrlSub: '3D 전환이 안 된 경우 안경다리 「밝기+」 버튼을 2초 길게 눌러 SBS 모드로 전환하세요',
            ctrlPadTitle: '🌌 공간 블라인드 트랙패드 (한 손가락 회전 / 두 손가락 줌)',
            ctrlPadHint: '전방 실제 공간의 3D 태양계를 보며 손을 뻗어 직접 통과해 보세요!<br/>한 손가락: 360° 회전 ｜ 두 손가락 핀치: 확대/축소 ｜ 더블탭: 리셋',
            ctrlOrb: '🔮 수축/전개', ctrlFlare: '☀️ 태양 플레어', ctrlAlign: '🪐 행성 직렬', ctrlPocket: '🔒 주머니 절전'
        }
    };

    function normalizeLang(raw) {
        if (!raw) return 'zh-CN';
        const s = String(raw).trim();
        if (PACKS[s]) return s;
        const low = s.toLowerCase();
        if (low.startsWith('zh')) {
            if (low.includes('tw') || low.includes('hk') || low.includes('mo') || low.includes('hant')) return 'zh-TW';
            return 'zh-CN';
        }
        if (low.startsWith('ja')) return 'ja';
        if (low.startsWith('fr')) return 'fr';
        if (low.startsWith('ko')) return 'ko';
        if (low.startsWith('en')) return 'en';
        return 'en';
    }

    function detectInitialLang() {
        try {
            const p = new URLSearchParams(window.location.search).get('lang');
            if (p) return normalizeLang(p);
        } catch (e) {}
        try {
            if (window.XRAndroidBridge && typeof window.XRAndroidBridge.getLangCode === 'function') {
                return normalizeLang(window.XRAndroidBridge.getLangCode());
            }
            if (window.XRControllerBridge && typeof window.XRControllerBridge.getLangCode === 'function') {
                return normalizeLang(window.XRControllerBridge.getLangCode());
            }
        } catch (e) {}
        return normalizeLang(navigator.language || 'zh-CN');
    }

    function setTxt(id, val) {
        const el = document.getElementById(id);
        if (el && val) el.textContent = val;
    }

    function apply(langCode) {
        const key = normalizeLang(langCode);
        const L = PACKS[key] || PACKS['zh-CN'];
        document.documentElement.lang = key;

        // index.html elements
        const bt = document.querySelector('.brand-title');
        if (bt) bt.textContent = L.brandTitle;
        const bs = document.querySelector('.brand-sub');
        if (bs) bs.textContent = L.brandSub;

        const mRot = document.querySelector('.mode-btn[data-mode="rotate"]');
        if (mRot) mRot.textContent = L.rot;
        const mDol = document.querySelector('.mode-btn[data-mode="dolly"]');
        if (mDol) mDol.textContent = L.dolly;
        const mPan = document.querySelector('.mode-btn[data-mode="pan"]');
        if (mPan) mPan.textContent = L.pan;

        setTxt('btn-pause', L.pause);
        setTxt('btn-speed', L.speed);
        setTxt('btn-labels', L.labels);
        setTxt('btn-reset-view', L.reset);
        setTxt('btn-orb-morph', L.orbMorph);
        setTxt('btn-solar-flare', L.flare);
        setTxt('btn-align', L.align);
        setTxt('btn-bg-mode', L.bgMode);
        setTxt('btn-sbs', L.sbs);
        setTxt('btn-min-hud', L.minHud);
        setTxt('zoom-thumb', L.zoomThumb);
        setTxt('btn-macro-zoom', L.macro);
        setTxt('btn-next-planet', L.nextP);
        setTxt('btn-back-overview', L.backOv);

        const zi = document.querySelector('#zoom-in-btn span:last-child');
        if (zi) zi.textContent = L.zoomIn;
        const zo = document.querySelector('#zoom-out-btn span:last-child');
        if (zo) zo.textContent = L.zoomOut;

        // Update solar catalog & planet chips/labels in index.html
        if (window.SolarXR && window.SolarXR.System) {
            const chips = document.querySelectorAll('#planet-bar .planet-chip');
            chips.forEach((chip) => {
                const idx = Number(chip.dataset.index);
                const sw = chip.querySelector('.swatch');
                const swHtml = sw ? sw.outerHTML : '';
                if (idx === -1) {
                    chip.innerHTML = swHtml + L.overview;
                } else if (idx >= 0 && idx < L.planets.length) {
                    chip.innerHTML = swHtml + L.planets[idx];
                }
            });
            const flbls = document.querySelectorAll('#labels-layer .planet-label');
            flbls.forEach((lbl, idx) => {
                if (idx < L.planets.length) {
                    const dot = lbl.querySelector('.dot');
                    lbl.innerHTML = (dot ? dot.outerHTML : '') + L.planets[idx];
                }
            });
        }

        // controller.html elements
        setTxt('disp-status', L.ctrlStatus);
        const cSub = document.querySelector('.header .sub');
        if (cSub) cSub.textContent = L.ctrlSub;
        const pTitle = document.querySelector('#touchpad .pad-title');
        if (pTitle) pTitle.textContent = L.ctrlPadTitle;
        const pHint = document.querySelector('#touchpad .pad-hint');
        if (pHint) pHint.innerHTML = L.ctrlPadHint;
        setTxt('btn-orb', L.ctrlOrb);
        setTxt('btn-flare', L.ctrlFlare);
        setTxt('btn-align', L.ctrlAlign);
        setTxt('btn-pocket', L.ctrlPocket);

        const pStripBtns = document.querySelectorAll('#p-strip .c-btn');
        pStripBtns.forEach((b, i) => {
            if (i < L.ctrlPlanets.length) b.textContent = L.ctrlPlanets[i];
        });
    }

    window.SolarXRI18n = { apply: apply, detectInitialLang: detectInitialLang };

    if (document.readyState === 'loading') {
        document.addEventListener('DOMContentLoaded', () => setTimeout(() => apply(detectInitialLang()), 30));
    } else {
        setTimeout(() => apply(detectInitialLang()), 30);
    }
})();
