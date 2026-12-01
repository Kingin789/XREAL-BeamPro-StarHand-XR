/**
 * XREAL Solar Orb XR — Procedural Sci-Fi Harmonic Audio Feedback
 * Zero external audio assets; instant WebAudio synthesis.
 */
window.SolarXR = window.SolarXR || {};

window.SolarXR.Audio = (function () {
    let ctx = null;
    let enabled = true;

    function ensureCtx() {
        if (!enabled) return null;
        if (!ctx) {
            const AudioContextCls = window.AudioContext || window.webkitAudioContext;
            if (!AudioContextCls) return null;
            try {
                ctx = new AudioContextCls();
            } catch (e) {
                return null;
            }
        }
        if (ctx.state === 'suspended') {
            ctx.resume().catch(() => {});
        }
        return ctx;
    }

    function playTone(freqStart, freqEnd, duration, type, gainPeak) {
        const c = ensureCtx();
        if (!c) return;
        const now = c.currentTime;
        const osc = c.createOscillator();
        const gain = c.createGain();
        osc.type = type || 'sine';
        osc.frequency.setValueAtTime(freqStart, now);
        if (freqEnd && freqEnd !== freqStart) {
            osc.frequency.exponentialRampToValueAtTime(Math.max(20, freqEnd), now + duration);
        }
        gain.gain.setValueAtTime(0.0001, now);
        gain.gain.linearRampToValueAtTime(gainPeak || 0.06, now + Math.min(0.018, duration * 0.25));
        gain.gain.exponentialRampToValueAtTime(0.0001, now + duration);
        osc.connect(gain);
        gain.connect(c.destination);
        osc.start(now);
        osc.stop(now + duration + 0.02);
    }

    return {
        isEnabled: () => enabled,
        setEnabled: (val) => {
            enabled = !!val;
        },
        click: () => {
            playTone(680, 960, 0.065, 'sine', 0.05);
        },
        focusPlanet: (index) => {
            const base = 340 + (index % 10) * 42;
            playTone(base, base * 1.5, 0.18, 'triangle', 0.065);
            setTimeout(() => playTone(base * 1.5, base * 2.0, 0.22, 'sine', 0.045), 55);
        },
        orbMorph: (collapsed) => {
            if (collapsed) {
                playTone(820, 290, 0.32, 'sine', 0.07);
            } else {
                playTone(280, 880, 0.36, 'triangle', 0.075);
            }
        },
        solarFlare: () => {
            playTone(135, 52, 0.75, 'sawtooth', 0.06);
            playTone(540, 210, 0.55, 'sine', 0.065);
        },
        align: () => {
            [440, 554.37, 659.25, 880].forEach((f, i) => {
                setTimeout(() => playTone(f, f * 1.02, 0.26, 'sine', 0.045), i * 48);
            });
        },
        // Audio Isolation: BGM & local UI chimes play locally ONLY; remote peer events use pure 3D distance rolloff & block peer UI prompts!
        playRemoteSpatialEvent: (kind, distMeters, stereoPan, isPeerUiOnly) => {
            if (!enabled || isPeerUiOnly || kind === 'click' || kind === 'ui' || kind === 'bgm') return;
            const c = ensureCtx();
            if (!c) return;
            const d = Math.max(0, Number(distMeters) || 0);
            if (d >= 18.0) return;
            const atten = (0.65 / (0.65 + Math.max(0, d - 0.65) * 1.35)) * Math.max(0, 1.0 - d / 18.0);
            if (atten < 0.005) return;
            const now = c.currentTime;
            const osc = c.createOscillator();
            const gain = c.createGain();
            osc.type = (kind === 'flare') ? 'sawtooth' : 'sine';
            const f0 = (kind === 'flare') ? 135 : 540;
            const f1 = (kind === 'flare') ? 52 : 1280;
            osc.frequency.setValueAtTime(f0, now);
            osc.frequency.exponentialRampToValueAtTime(f1, now + 0.25);
            gain.gain.setValueAtTime(0.0001, now);
            gain.gain.linearRampToValueAtTime(0.065 * atten, now + 0.02);
            gain.gain.exponentialRampToValueAtTime(0.0001, now + 0.25);
            if (typeof c.createStereoPanner === 'function') {
                const panner = c.createStereoPanner();
                panner.pan.setValueAtTime(Math.max(-1, Math.min(1, Number(stereoPan) || 0)), now);
                osc.connect(gain);
                gain.connect(panner);
                panner.connect(c.destination);
            } else {
                osc.connect(gain);
                gain.connect(c.destination);
            }
            osc.start(now);
            osc.stop(now + 0.27);
        }
    };
})();
