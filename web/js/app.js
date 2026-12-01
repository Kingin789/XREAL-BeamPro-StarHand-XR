/**
 * XREAL Solar Orb XR — Main Application Engine, Stereo SBS Renderer & HUD Controller
 */
window.SolarXR = window.SolarXR || {};

(function () {
    'use strict';

    function initApp() {
        const canvas = document.getElementById('gl-canvas');
        const labelsLayer = document.getElementById('labels-layer');
        const reticleEl = document.getElementById('xr-reticle');
        const toastEl = document.getElementById('spatial-toast');
        const fpsEl = document.getElementById('fps-readout');

        // Detect mobile / APK pocket mode for smart default DPR thermal efficiency
        const isAndroid = /Android/i.test(navigator.userAgent) || !!window.XRAndroidBridge;
        let qualityPreset = isAndroid ? 'balanced' : 'ultra'; // 'saver' | 'balanced' | 'ultra'

        // WebGL Renderer with alpha: true & pure #000000 clear for Optical See-Through AR
        const renderer = new THREE.WebGLRenderer({
            canvas: canvas,
            antialias: true,
            alpha: true,
            powerPreference: 'high-performance',
            stencil: false,
            depth: true
        });
        renderer.setClearColor(0x000000, 0.0);
        renderer.outputColorSpace = THREE.SRGBColorSpace;

        function applyDprCap() {
            const raw = window.devicePixelRatio || 1;
            let cap = 2.0;
            if (qualityPreset === 'saver') cap = 1.15;
            else if (qualityPreset === 'balanced') cap = 1.6;
            else cap = 2.25;
            renderer.setPixelRatio(Math.min(raw, cap));
            renderer.setSize(window.innerWidth, window.innerHeight, false);
        }
        applyDprCap();

        const scene = new THREE.Scene();

        // Main Mono Camera + Converged Binocular Stereo Pair (Left / Right Eye for XREAL SBS 3D)
        const mainCamera = new THREE.PerspectiveCamera(50, window.innerWidth / window.innerHeight, 0.15, 600);
        const leftEyeCam = new THREE.PerspectiveCamera(50, window.innerWidth / window.innerHeight, 0.15, 600);
        const rightEyeCam = new THREE.PerspectiveCamera(50, window.innerWidth / window.innerHeight, 0.15, 600);

        const urlParams = new URLSearchParams(window.location.search);
        const isGlassesExternal = urlParams.get('mode') === 'glasses_external';

        let sbsEnabled = (urlParams.get('sbs') === '1') || (window.innerWidth / Math.max(1, window.innerHeight) > 2.8);
        let sbsAnamorphicHalf = false; // True if 1920x1080 Half-SBS stretched 2x horizontally by glasses
        let stereoStrength = 1.15;     // Multiplier on binocular IPD baseline
        let popOutFactor = 1.85;       // >1.0 places screen convergence BEHIND orb -> Negative Parallax at ~50cm Hand Zone!
        let labelsVisible = true;
        let hoveredBodyIdx = -1;

        // Build 3D Solar System & Floating Orb
        const solar = window.SolarXR.System.create(scene, !isAndroid || (window.devicePixelRatio >= 2));

        // Toast Helper
        let toastTimer = null;
        function showToast(msg, durationMs) {
            toastEl.textContent = msg;
            toastEl.classList.add('show');
            if (toastTimer) clearTimeout(toastTimer);
            toastTimer = setTimeout(() => {
                toastEl.classList.remove('show');
            }, durationMs || 1100);
        }

        // Haptic helper (calls Native Android Bridge if in APK)
        function triggerHaptic() {
            if (window.XRAndroidBridge && typeof window.XRAndroidBridge.hapticTick === 'function') {
                try { window.XRAndroidBridge.hapticTick(); } catch (e) {}
            }
        }

        // Sync Zoom Rail Thumb UI
        const zoomTrack = document.getElementById('zoom-track');
        const zoomThumb = document.getElementById('zoom-thumb');
        const zoomReadout = document.getElementById('zoom-readout');

        function syncZoomRailUI() {
            if (!controls) return;
            const t = controls.distanceToSliderT(controls.state.targetDistance);
            // t = 0 (closest -> top of rail), t = 1 (farthest -> bottom of rail)
            const pad = 24;
            const trackH = zoomTrack.clientHeight || 190;
            const yPx = pad + t * Math.max(10, trackH - pad * 2);
            zoomThumb.style.top = yPx + 'px';

            const ratio = controls.state.distance / controls.state.baseRefDistance;
            const closeness = (1.0 / Math.max(0.08, ratio));
            zoomReadout.textContent = closeness >= 10
                ? closeness.toFixed(0) + 'x'
                : closeness.toFixed(1) + 'x';
        }

        // Build Planet Quick-Select Bar & 3D Floating DOM Labels
        const planetBar = document.getElementById('planet-bar');
        const labelEls = [];

        // Overview chip first
        const overviewChip = document.createElement('button');
        overviewChip.className = 'planet-chip active';
        overviewChip.dataset.index = '-1';
        overviewChip.innerHTML = `<span class="swatch" style="background: radial-gradient(circle, #fff9e6, #ffbe3b);"></span>全景星系`;
        overviewChip.addEventListener('click', () => {
            window.SolarXR.Audio.click();
            triggerHaptic();
            controls.focusBody(-1, false);
        });
        planetBar.appendChild(overviewChip);

        solar.catalog.forEach((meta, idx) => {
            // Bottom quick-select chip
            const chip = document.createElement('button');
            chip.className = 'planet-chip';
            chip.dataset.index = String(idx);
            chip.innerHTML = `<span class="swatch" style="background:${meta.swatch}; box-shadow: 0 0 8px ${meta.swatch};"></span>${meta.cn}`;
            chip.addEventListener('click', () => {
                if (solar.state.orbCollapsed) setOrbCollapsed(false);
                window.SolarXR.Audio.focusPlanet(idx);
                triggerHaptic();
                controls.focusBody(idx, false);
            });
            planetBar.appendChild(chip);

            // Floating 3D label
            const lbl = document.createElement('div');
            lbl.className = 'planet-label';
            lbl.innerHTML = `<span class="dot" style="background:${meta.swatch}; box-shadow:0 0 6px ${meta.swatch}"></span>${meta.cn}`;
            lbl.addEventListener('click', (ev) => {
                ev.stopPropagation();
                if (solar.state.orbCollapsed) setOrbCollapsed(false);
                window.SolarXR.Audio.focusPlanet(idx);
                triggerHaptic();
                controls.focusBody(idx, false);
            });
            labelsLayer.appendChild(lbl);
            labelEls.push(lbl);
        });

        // Planet Telemetry Card
        const planetCard = document.getElementById('planet-card');
        const cardCn = document.getElementById('card-cn');
        const cardEn = document.getElementById('card-en');
        const cardDesc = document.getElementById('card-desc');
        const statDia = document.getElementById('stat-dia');
        const statPer = document.getElementById('stat-per');
        const statTmp = document.getElementById('stat-tmp');
        const statGrv = document.getElementById('stat-grv');

        function updatePlanetCard(idx) {
            // Highlight active chip
            const chips = planetBar.querySelectorAll('.planet-chip');
            chips.forEach((c) => {
                c.classList.toggle('active', Number(c.dataset.index) === idx);
            });
            labelEls.forEach((el, i) => {
                el.classList.toggle('focused', i === idx);
            });

            if (idx < 0 || idx >= solar.catalog.length) {
                planetCard.classList.remove('visible');
                return;
            }

            const meta = solar.catalog[idx];
            cardCn.textContent = meta.cn;
            cardCn.style.color = meta.swatch;
            cardEn.textContent = meta.en;
            cardDesc.textContent = meta.desc;
            statDia.textContent = meta.stats.diameter;
            statPer.textContent = meta.stats.period;
            statTmp.textContent = meta.stats.temp;
            statGrv.textContent = meta.stats.gravity;
            planetCard.classList.add('visible');
        }

        // Initialize XR Gesture + Mouse Controls
        const controls = window.SolarXR.Controls.create({
            canvas: canvas,
            camera: mainCamera,
            solarSystem: solar,
            isSbsActive: () => sbsEnabled,
            onFocusBody: (idx) => {
                updatePlanetCard(idx);
                if (idx >= 0) {
                    showToast(`🪐 已锁定追踪：${solar.catalog[idx].cn}（可单手拖拽旋转或右侧拉杆微距观察）`, 1800);
                } else {
                    showToast('🌌 已返回太阳系全景悬浮视角', 1200);
                }
            },
            onHoverBody: (idx) => {
                hoveredBodyIdx = idx;
                labelEls.forEach((el, i) => el.classList.toggle('hovered', i === idx));
            },
            onDistanceChange: (ratio, showToastFlag) => {
                syncZoomRailUI();
                if (showToastFlag) {
                    const zoomMul = (1.0 / Math.max(0.08, ratio)).toFixed(2);
                    const tag = ratio < 0.75 ? '🔍 拉近特写' : (ratio > 1.35 ? '🌌 推远微缩' : '🔭 标准空间视距');
                    showToast(`${tag} · 缩放倍率 ${zoomMul}x`, 700);
                }
            },
            onExpandOrbRequest: () => {
                setOrbCollapsed(false);
            }
        });

        // Card close & close-up buttons
        document.getElementById('card-close-btn').addEventListener('click', () => {
            window.SolarXR.Audio.click();
            controls.focusBody(-1, false);
        });
        document.getElementById('btn-macro-zoom').addEventListener('click', () => {
            window.SolarXR.Audio.click();
            if (controls.state.focusedIndex >= 0) {
                controls.focusBody(controls.state.focusedIndex, true);
                controls.zoomByFactor(0.68, true);
            }
        });
        document.getElementById('btn-next-planet').addEventListener('click', () => {
            const next = (controls.state.focusedIndex + 1) % solar.catalog.length;
            window.SolarXR.Audio.focusPlanet(next);
            controls.focusBody(next, false);
        });
        document.getElementById('btn-back-overview').addEventListener('click', () => {
            window.SolarXR.Audio.click();
            controls.focusBody(-1, false);
        });

        // Right-Side Spatial Zoom Rail Interaction (Single-Pinch Drag + Hold +/-)
        let railDragging = false;
        function updateRailFromPointer(clientY) {
            const rect = zoomTrack.getBoundingClientRect();
            const pad = 22;
            const norm = (clientY - (rect.top + pad)) / Math.max(20, rect.height - pad * 2);
            controls.setNormalizedZoomT(norm, true);
            syncZoomRailUI();
        }

        zoomTrack.addEventListener('pointerdown', (e) => {
            e.stopPropagation();
            railDragging = true;
            zoomTrack.classList.add('dragging');
            zoomTrack.setPointerCapture(e.pointerId);
            triggerHaptic();
            updateRailFromPointer(e.clientY);
        });
        zoomTrack.addEventListener('pointermove', (e) => {
            if (!railDragging) return;
            e.stopPropagation();
            updateRailFromPointer(e.clientY);
        });
        const endRailDrag = (e) => {
            if (!railDragging) return;
            railDragging = false;
            zoomTrack.classList.remove('dragging');
        };
        zoomTrack.addEventListener('pointerup', endRailDrag);
        zoomTrack.addEventListener('pointercancel', endRailDrag);

        // Hold-to-Zoom + / - Buttons
        let holdZoomDir = 0; // -1 = zoom in (closer), +1 = zoom out (farther)
        const zoomInBtn = document.getElementById('zoom-in-btn');
        const zoomOutBtn = document.getElementById('zoom-out-btn');

        function bindHoldZoom(btn, dir) {
            btn.addEventListener('pointerdown', (e) => {
                e.stopPropagation();
                btn.setPointerCapture(e.pointerId);
                holdZoomDir = dir;
                btn.classList.add('pressing');
                window.SolarXR.Audio.click();
                triggerHaptic();
                controls.zoomByFactor(dir < 0 ? 0.86 : 1.16, true);
            });
            const stop = () => {
                holdZoomDir = 0;
                btn.classList.remove('pressing');
            };
            btn.addEventListener('pointerup', stop);
            btn.addEventListener('pointercancel', stop);
            btn.addEventListener('lostpointercapture', stop);
        }
        bindHoldZoom(zoomInBtn, -1);
        bindHoldZoom(zoomOutBtn, +1);

        // Gesture Mode Switcher Buttons ('rotate' | 'dolly' | 'pan')
        const modeBtns = document.querySelectorAll('.mode-btn');
        modeBtns.forEach((btn) => {
            btn.addEventListener('click', () => {
                const mode = btn.dataset.mode;
                window.SolarXR.Audio.click();
                triggerHaptic();
                controls.setDragMode(mode);
                modeBtns.forEach((b) => b.classList.toggle('active', b === btn));

                if (mode === 'rotate') {
                    showToast('↻ 手势模式：单指捏合拖拽【360° 旋转太阳系】', 1400);
                } else if (mode === 'dolly') {
                    showToast('⇕ 手势模式：在画面任意处向下/右拖【拉近】，向上/左拖【推远】！', 2100);
                } else if (mode === 'pan') {
                    showToast('✥ 手势模式：单指捏合拖拽【在视野内自由平移悬浮球位置】', 1600);
                }
            });
        });

        // Compact Floating Orb Morph Toggle (收纳为微缩悬浮球 <-> 展开全景星系)
        const btnOrbMorph = document.getElementById('btn-orb-morph');
        const btnExpandBanner = document.getElementById('btn-expand-orb');

        function setOrbCollapsed(collapsed) {
            solar.state.orbCollapsed = collapsed;
            document.body.classList.toggle('orb-collapsed', collapsed);
            btnOrbMorph.classList.toggle('active', collapsed);
            btnOrbMorph.innerHTML = collapsed ? '🔮 展开全景星系' : '🔮 收纳悬浮球';
            window.SolarXR.Audio.orbMorph(collapsed);
            triggerHaptic();

            if (collapsed) {
                controls.focusBody(-1, false);
                showToast('🔮 已收纳为「6DoF 空间微缩悬浮球」— 点击球体或按钮即可绽放展开！', 2200);
            } else {
                controls.focusBody(-1, false);
                showToast('🌌 空间悬浮球已绽放展开为完整太阳系！', 1600);
            }
        }

        btnOrbMorph.addEventListener('click', () => setOrbCollapsed(!solar.state.orbCollapsed));
        btnExpandBanner.addEventListener('click', () => setOrbCollapsed(false));

        // Interactive Feature Buttons: Solar Flare, Alignment, Speed, Pause, Shell, Orbits, Background, SBS 3D
        const btnFlare = document.getElementById('btn-solar-flare');
        btnFlare.addEventListener('click', () => {
            window.SolarXR.Audio.solarFlare();
            triggerHaptic();
            solar.triggerSolarFlare();
            showToast('☀️ 太阳耀斑等离子冲击波释放！观察冲击波扫过行星时激发的极光！', 2200);
        });
        document.getElementById('btn-compact-flare').addEventListener('click', () => {
            window.SolarXR.Audio.solarFlare();
            solar.triggerSolarFlare();
        });

        const btnAlign = document.getElementById('btn-align');
        btnAlign.addEventListener('click', () => {
            solar.state.alignedMode = !solar.state.alignedMode;
            btnAlign.classList.toggle('active', solar.state.alignedMode);
            window.SolarXR.Audio.align();
            triggerHaptic();
            showToast(
                solar.state.alignedMode
                    ? '🪐 已触发「九星连珠」空间队列！方便一字排开对比所有星球'
                    : '🌀 已恢复开普勒自然公转轨道',
                1800
            );
        });

        const btnPause = document.getElementById('btn-pause');
        btnPause.addEventListener('click', () => {
            solar.state.paused = !solar.state.paused;
            btnPause.classList.toggle('active', solar.state.paused);
            btnPause.textContent = solar.state.paused ? '▶ 继续运行' : '⏸ 暂停公转';
            window.SolarXR.Audio.click();
        });

        const speedPresets = [0.25, 1.0, 3.5, 10.0];
        let speedIdx = 1;
        const btnSpeed = document.getElementById('btn-speed');
        btnSpeed.addEventListener('click', () => {
            speedIdx = (speedIdx + 1) % speedPresets.length;
            solar.state.timeScale = speedPresets[speedIdx];
            if (solar.state.paused) {
                solar.state.paused = false;
                btnPause.classList.remove('active');
                btnPause.textContent = '⏸ 暂停公转';
            }
            btnSpeed.textContent = `⏩ 速率 ${solar.state.timeScale}x`;
            window.SolarXR.Audio.click();
            showToast(`⏱ 轨道时间流速：${solar.state.timeScale}x`, 1000);
        });

        const btnReset = document.getElementById('btn-reset-view');
        btnReset.addEventListener('click', () => {
            window.SolarXR.Audio.click();
            triggerHaptic();
            controls.resetView();
            showToast('🎯 空间视角与平移已复位', 1100);
        });

        const btnBg = document.getElementById('btn-bg-mode');
        const bgNames = ['🕶 XR纯黑透视', '🧭 XR全息极坐标', '✨ 深空星空(调试)'];
        btnBg.addEventListener('click', () => {
            const m = solar.setBgMode(solar.state.bgMode + 1);
            btnBg.textContent = bgNames[m];
            btnBg.classList.toggle('active', m === 0);
            window.SolarXR.Audio.click();
            if (m === 0) {
                showToast('🕶 XR纯黑透视已开启：#000000 像素在 XREAL 光学眼镜中 100% 透明融合真实环境！', 2200);
            } else if (m === 1) {
                showToast('🧭 已开启全息极坐标圆盘基准面，增强真实房间桌面纵深感', 1800);
            } else {
                showToast('✨ 已开启深空星云背景（适合电脑屏幕预览）', 1500);
            }
        });

        const btnShell = document.getElementById('btn-shell');
        btnShell.addEventListener('click', () => {
            solar.state.shellVisible = !solar.state.shellVisible;
            btnShell.classList.toggle('active', solar.state.shellVisible);
            window.SolarXR.Audio.click();
        });

        const btnOrbits = document.getElementById('btn-orbits');
        btnOrbits.addEventListener('click', () => {
            solar.state.orbitsVisible = !solar.state.orbitsVisible;
            btnOrbits.classList.toggle('active', solar.state.orbitsVisible);
            window.SolarXR.Audio.click();
        });

        const btnLabels = document.getElementById('btn-labels');
        btnLabels.addEventListener('click', () => {
            labelsVisible = !labelsVisible;
            labelsLayer.style.display = labelsVisible ? 'block' : 'none';
            btnLabels.classList.toggle('active', labelsVisible);
            window.SolarXR.Audio.click();
        });

        // Binocular Stereo SBS 3D Toggle
        const btnSbs = document.getElementById('btn-sbs');

        function setSbsState(active, silent) {
            sbsEnabled = !!active;
            btnSbs.classList.toggle('active', sbsEnabled);
            document.body.classList.toggle('sbs-active', sbsEnabled);
            if (!silent) {
                if (sbsEnabled) {
                    showToast('🖐 真出屏负视差 SBS 3D 已开启！长按眼镜「亮度+」2秒切入3D模式，伸手即可体验穿过眼前悬浮球！', 3200);
                } else {
                    showToast('🖥 已恢复单窗口全息透视渲染', 1600);
                }
            }
        }

        // Apply initial SBS or external glasses clean HUD state
        if (sbsEnabled) {
            setSbsState(true, true);
        }
        if (isGlassesExternal) {
            document.getElementById('hud-root').style.display = 'none';
            document.getElementById('zoom-rail-panel').style.display = 'none';
        }

        btnSbs.addEventListener('click', () => {
            window.SolarXR.Audio.click();
            triggerHaptic();
            setSbsState(!sbsEnabled, false);
        });

        // Settings Drawer & Optical Tuning Sliders
        const settingsDrawer = document.getElementById('settings-drawer');
        const btnSettings = document.getElementById('btn-settings');
        btnSettings.addEventListener('click', () => {
            const vis = !settingsDrawer.classList.contains('visible');
            settingsDrawer.classList.toggle('visible', vis);
            btnSettings.classList.toggle('active', vis);
            window.SolarXR.Audio.click();
        });
        document.getElementById('drawer-close-btn').addEventListener('click', () => {
            settingsDrawer.classList.remove('visible');
            btnSettings.classList.remove('active');
        });

        const nightFillSlider = document.getElementById('slider-night-fill');
        const nightFillVal = document.getElementById('val-night-fill');
        nightFillSlider.addEventListener('input', () => {
            const v = parseFloat(nightFillSlider.value);
            solar.setNightFill(v);
            nightFillVal.textContent = Math.round(v * 100) + '%';
        });

        const popoutSlider = document.getElementById('slider-popout');
        const popoutVal = document.getElementById('val-popout');
        if (popoutSlider) {
            popoutSlider.addEventListener('input', () => {
                popOutFactor = parseFloat(popoutSlider.value);
                popoutVal.textContent = Math.round(popOutFactor * 100) + '%';
            });
        }

        const ipdSlider = document.getElementById('slider-stereo');
        const ipdVal = document.getElementById('val-stereo');
        ipdSlider.addEventListener('input', () => {
            stereoStrength = parseFloat(ipdSlider.value);
            ipdVal.textContent = Math.round(stereoStrength * 100) + '%';
        });

        const qualitySelect = document.getElementById('btn-quality-cycle');
        const qualityLabels = {
            saver: '🔋 裤兜极省电 (1.15x)',
            balanced: '⚡ 均衡高刷 (1.6x 推荐)',
            ultra: '💎 超清画质 (2.25x)'
        };
        qualitySelect.textContent = qualityLabels[qualityPreset];
        qualitySelect.addEventListener('click', () => {
            const order = ['saver', 'balanced', 'ultra'];
            qualityPreset = order[(order.indexOf(qualityPreset) + 1) % order.length];
            qualitySelect.textContent = qualityLabels[qualityPreset];
            applyDprCap();
            window.SolarXR.Audio.click();
            showToast(`已切换渲染档位：${qualityLabels[qualityPreset]}`, 1300);
        });

        const btnAudio = document.getElementById('btn-audio-toggle');
        btnAudio.addEventListener('click', () => {
            const next = !window.SolarXR.Audio.isEnabled();
            window.SolarXR.Audio.setEnabled(next);
            btnAudio.textContent = next ? '🔊 空间音效: 开' : '🔇 空间音效: 关';
            if (next) window.SolarXR.Audio.click();
        });

        const btnAnamorphic = document.getElementById('btn-sbs-ratio');
        btnAnamorphic.addEventListener('click', () => {
            sbsAnamorphicHalf = !sbsAnamorphicHalf;
            btnAnamorphic.textContent = sbsAnamorphicHalf ? '📐 SBS比例: 半宽挤压(16:9)' : '📐 SBS比例: 原生3840x1080';
            window.SolarXR.Audio.click();
        });

        // Minimal Immersive HUD Toggle
        const btnMinHud = document.getElementById('btn-min-hud');
        btnMinHud.addEventListener('click', () => {
            const isMin = document.body.classList.toggle('hud-minimal');
            btnMinHud.classList.toggle('active', isMin);
            btnMinHud.textContent = isMin ? '🎛 展开操控面板' : '👁 极简沉浸';
            window.SolarXR.Audio.click();
        });

        // PC Keyboard Shortcuts for instant mouse/keyboard debugging
        window.addEventListener('keydown', (e) => {
            if (e.target && (e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA')) return;
            const k = e.key.toLowerCase();
            if (k === '0' || k === 'escape') {
                controls.focusBody(-1, false);
            } else if (k >= '1' && k <= '9') {
                const pIdx = parseInt(k, 10) - 1;
                if (solar.state.orbCollapsed) setOrbCollapsed(false);
                controls.focusBody(pIdx, false);
            } else if (k === ' ') {
                e.preventDefault();
                btnPause.click();
            } else if (k === 'f') {
                btnFlare.click();
            } else if (k === 'g') {
                btnOrbMorph.click();
            } else if (k === 'b') {
                btnBg.click();
            } else if (k === 'h') {
                btnMinHud.click();
            } else if (k === 'r') {
                btnReset.click();
            } else if (k === 's') {
                btnSbs.click();
            }
        });

        // Window Resize Handling: Auto-detects XREAL 3840x1080 32:9 Hardware 3D Mode!
        window.addEventListener('resize', () => {
            applyDprCap();
            if (window.innerWidth / Math.max(1, window.innerHeight) > 2.8 && !sbsEnabled) {
                setSbsState(true, false);
            } else if (isGlassesExternal && window.innerWidth / Math.max(1, window.innerHeight) < 2.2 && sbsEnabled) {
                setSbsState(false, true);
            }
        });

        // Expose Remote Control API for Dual-Display Phone Trackpad -> XREAL 3840x1080 Glasses Presentation!
        window.SolarXR.API = {
            rotate: (dx, dy) => controls.rotateDelta(dx, dy),
            pan: (dx, dy) => controls.panDelta(dx, dy),
            zoomBy: (factor) => controls.zoomByFactor(factor, false),
            setZoomT: (t) => controls.setNormalizedZoomT(t, false),
            focusBody: (idx, macro) => {
                if (idx >= 0 && solar.state.orbCollapsed) setOrbCollapsed(false);
                controls.focusBody(idx, !!macro);
            },
            resetView: () => controls.resetView(),
            setSbs: (on) => setSbsState(on, true),
            setAnamorphic: (half) => { sbsAnamorphicHalf = !!half; },
            setPopOut: (v) => { popOutFactor = v; },
            setStereo: (v) => { stereoStrength = v; },
            setNightFill: (v) => solar.setNightFill(v),
            triggerFlare: () => solar.triggerSolarFlare(),
            toggleAlign: () => { solar.state.alignedMode = !solar.state.alignedMode; return solar.state.alignedMode; },
            toggleOrb: () => { setOrbCollapsed(!solar.state.orbCollapsed); return solar.state.orbCollapsed; },
            togglePause: () => { solar.state.paused = !solar.state.paused; return solar.state.paused; },
            cycleSpeed: () => { btnSpeed.click(); return solar.state.timeScale; },
            toggleShell: () => { solar.state.shellVisible = !solar.state.shellVisible; return solar.state.shellVisible; },
            toggleOrbits: () => { solar.state.orbitsVisible = !solar.state.orbitsVisible; return solar.state.orbitsVisible; },
            toggleLabels: () => {
                labelsVisible = !labelsVisible;
                labelsLayer.style.display = labelsVisible ? 'block' : 'none';
                return labelsVisible;
            }
        };

        // True Parallel Off-Axis Asymmetric Frustum Stereo Renderer (Negative Parallax Hand-Reach Hologram!)
        const eyeOffsetVec = new THREE.Vector3();
        const camRightDir = new THREE.Vector3();
        const camFwdDir = new THREE.Vector3();

        function renderStereoSBS(w, h) {
            const dist = Math.max(1.5, controls.state.distance);
            // Place Zero-Parallax Convergence Plane BEHIND the Orb (dist * popOutFactor)
            // -> Crossed negative disparity brings the entire 3D Orb OUT into the 45-60cm Hand-Reach Zone!
            const convDist = dist * popOutFactor;
            const halfEyeSep = dist * 0.032 * stereoStrength;

            // If window itself is 3840x1080 (w/h > 2.6), each eye is native 1920x1080 (16:9), never squeeze twice!
            const isNativeUltraWide = (w / Math.max(1, h)) > 2.6;
            const eyeAspect = (!isNativeUltraWide && sbsAnamorphicHalf)
                ? (w / Math.max(1, h))
                : ((w * 0.5) / Math.max(1, h));

            const near = mainCamera.near;
            const far = mainCamera.far;
            const top = near * Math.tan(THREE.MathUtils.degToRad(mainCamera.fov * 0.5));
            const bottom = -top;
            const right = top * eyeAspect;
            const left = -right;
            const frustumShift = (halfEyeSep * near) / convDist;

            mainCamera.updateMatrixWorld(true);
            mainCamera.getWorldDirection(camFwdDir);
            camRightDir.crossVectors(camFwdDir, mainCamera.up).normalize();

            // Parallel camera axes: zero vertical keystone distortion across the entire field of view!
            leftEyeCam.quaternion.copy(mainCamera.quaternion);
            eyeOffsetVec.copy(camRightDir).multiplyScalar(-halfEyeSep);
            leftEyeCam.position.copy(mainCamera.position).add(eyeOffsetVec);
            leftEyeCam.projectionMatrix.makePerspective(
                left + frustumShift, right + frustumShift, top, bottom, near, far
            );
            leftEyeCam.projectionMatrixInverse.copy(leftEyeCam.projectionMatrix).invert();

            rightEyeCam.quaternion.copy(mainCamera.quaternion);
            eyeOffsetVec.copy(camRightDir).multiplyScalar(halfEyeSep);
            rightEyeCam.position.copy(mainCamera.position).add(eyeOffsetVec);
            rightEyeCam.projectionMatrix.makePerspective(
                left - frustumShift, right - frustumShift, top, bottom, near, far
            );
            rightEyeCam.projectionMatrixInverse.copy(rightEyeCam.projectionMatrix).invert();

            renderer.clear();
            renderer.setScissorTest(true);

            const halfW = Math.floor(w * 0.5);

            // Left Eye (0 .. halfW)
            renderer.setViewport(0, 0, halfW, h);
            renderer.setScissor(0, 0, halfW, h);
            solar.bodies[0].orbitGroup.children[1].quaternion.copy(leftEyeCam.quaternion);
            renderer.render(scene, leftEyeCam);

            // Right Eye (halfW .. w)
            renderer.setViewport(halfW, 0, w - halfW, h);
            renderer.setScissor(halfW, 0, w - halfW, h);
            solar.bodies[0].orbitGroup.children[1].quaternion.copy(rightEyeCam.quaternion);
            renderer.render(scene, rightEyeCam);

            renderer.setScissorTest(false);
        }

        // 3D -> 2D Label & Reticle Projection
        const tmpProj = new THREE.Vector3();

        function updateLabelsAndReticle(w, h) {
            if (!labelsVisible || solar.state.orbCollapsed || sbsEnabled) {
                for (let i = 0; i < labelEls.length; i++) {
                    labelEls[i].style.opacity = '0';
                    labelEls[i].style.pointerEvents = 'none';
                }
                reticleEl.classList.remove('visible');
                return;
            }

            const focused = controls.state.focusedIndex;
            const scaleFactor = solar.solarGroup.scale.x;
            const fovFactor = (h * 0.5) / Math.tan(THREE.MathUtils.degToRad(mainCamera.fov * 0.5));

            let reticleTargetIdx = hoveredBodyIdx >= 0 ? hoveredBodyIdx : focused;
            let reticleShown = false;

            for (let i = 0; i < solar.bodies.length; i++) {
                const b = solar.bodies[i];
                const el = labelEls[i];

                tmpProj.copy(b.worldPos).project(mainCamera);
                if (tmpProj.z <= 0.0 || tmpProj.z >= 1.0) {
                    el.style.opacity = '0';
                    el.style.pointerEvents = 'none';
                    continue;
                }

                const sx = (tmpProj.x * 0.5 + 0.5) * w;
                const sy = (-tmpProj.y * 0.5 + 0.5) * h;
                const dist = mainCamera.position.distanceTo(b.worldPos);
                const screenRad = (b.meta.radius * scaleFactor / Math.max(0.4, dist)) * fovFactor;

                // Offset label neatly above the planet's top limb
                const labelY = sy - Math.max(16, Math.min(130, screenRad + 10));

                if (sx < -40 || sx > w + 40 || labelY < -20 || sy > h + 20) {
                    el.style.opacity = '0';
                    el.style.pointerEvents = 'none';
                    continue;
                }

                const dim = (focused >= 0 && focused !== i && hoveredBodyIdx !== i) ? '0.45' : '0.95';
                el.style.opacity = dim;
                el.style.pointerEvents = 'auto';
                el.style.transform = `translate3d(${sx.toFixed(1)}px, ${labelY.toFixed(1)}px, 0) translate(-50%, -100%)`;

                if (i === reticleTargetIdx) {
                    const retSize = Math.max(46, Math.min(190, screenRad * 2.5));
                    reticleEl.style.width = retSize.toFixed(0) + 'px';
                    reticleEl.style.height = retSize.toFixed(0) + 'px';
                    reticleEl.style.marginLeft = (-retSize * 0.5).toFixed(0) + 'px';
                    reticleEl.style.marginTop = (-retSize * 0.5).toFixed(0) + 'px';
                    reticleEl.style.left = sx.toFixed(1) + 'px';
                    reticleEl.style.top = sy.toFixed(1) + 'px';
                    reticleEl.classList.add('visible');
                    reticleEl.classList.toggle('locked', i === focused);
                    reticleShown = true;
                }
            }

            if (!reticleShown) {
                reticleEl.classList.remove('visible');
            }
        }

        // Main High-Efficiency Render Loop (Zero GC allocations, pauses when backgrounded)
        let lastFrameTime = performance.now();
        let fpsFrames = 0;
        let fpsAccum = 0;

        syncZoomRailUI();

        function animate(now) {
            requestAnimationFrame(animate);

            if (document.hidden) {
                lastFrameTime = now;
                return;
            }

            const dt = (now - lastFrameTime) * 0.001;
            lastFrameTime = now;

            // Continuous Hold-to-Zoom button handling
            if (holdZoomDir !== 0) {
                const factor = Math.pow(holdZoomDir < 0 ? 0.36 : 2.75, Math.min(dt, 0.05));
                controls.zoomByFactor(factor, true);
            }

            // Update Simulation & Spatial Controls
            controls.update(dt);
            solar.update(dt, mainCamera);
            syncZoomRailUI();

            const w = window.innerWidth;
            const h = window.innerHeight;

            if (sbsEnabled) {
                renderStereoSBS(w, h);
            } else {
                mainCamera.aspect = w / Math.max(1, h);
                mainCamera.updateProjectionMatrix();
                renderer.setViewport(0, 0, w, h);
                renderer.render(scene, mainCamera);
            }

            updateLabelsAndReticle(w, h);

            // FPS Counter update every 0.5s (ignores tab-switch dt spikes)
            if (dt > 0 && dt < 0.25) {
                fpsFrames++;
                fpsAccum += dt;
                if (fpsAccum >= 0.5) {
                    const fps = Math.round(fpsFrames / fpsAccum);
                    fpsEl.textContent = fps + ' FPS';
                    fpsFrames = 0;
                    fpsAccum = 0;
                }
            }
        }

        requestAnimationFrame(animate);
    }

    if (document.readyState === 'loading') {
        document.addEventListener('DOMContentLoaded', initApp);
    } else {
        initApp();
    }
})();
