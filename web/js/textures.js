/**
 * XREAL Solar Orb XR — Seamless 3D Spherical Procedural Planet Texture Synthesizer
 * Evaluates 3D FBM & domain-warped noise directly on unit-sphere coordinates (sx, sy, sz),
 * guaranteeing zero longitudinal seams and zero polar pinching, 100% offline.
 */
window.SolarXR = window.SolarXR || {};

window.SolarXR.Textures = (function () {
    // Fast deterministic PRNG + 3D Value Noise table
    const PERM = new Uint8Array(512);
    (function initPerm() {
        let seed = 133742;
        const p = new Uint8Array(256);
        for (let i = 0; i < 256; i++) p[i] = i;
        for (let i = 255; i > 0; i--) {
            seed = (seed * 1664525 + 1013904223) >>> 0;
            const j = seed % (i + 1);
            const tmp = p[i];
            p[i] = p[j];
            p[j] = tmp;
        }
        for (let i = 0; i < 512; i++) PERM[i] = p[i & 255];
    })();

    function hash3(ix, iy, iz) {
        return PERM[(ix & 255) + PERM[(iy & 255) + PERM[iz & 255]]] / 255.0;
    }

    function noise3(x, y, z) {
        const ix = Math.floor(x), iy = Math.floor(y), iz = Math.floor(z);
        const fx = x - ix, fy = y - iy, fz = z - iz;
        const ux = fx * fx * (3.0 - 2.0 * fx);
        const uy = fy * fy * (3.0 - 2.0 * fy);
        const uz = fz * fz * (3.0 - 2.0 * fz);

        const n000 = hash3(ix, iy, iz);
        const n100 = hash3(ix + 1, iy, iz);
        const n010 = hash3(ix, iy + 1, iz);
        const n110 = hash3(ix + 1, iy + 1, iz);
        const n001 = hash3(ix, iy, iz + 1);
        const n101 = hash3(ix + 1, iy, iz + 1);
        const n011 = hash3(ix, iy + 1, iz + 1);
        const n111 = hash3(ix + 1, iy + 1, iz + 1);

        const nx00 = n000 + (n100 - n000) * ux;
        const nx10 = n010 + (n110 - n010) * ux;
        const nx01 = n001 + (n101 - n001) * ux;
        const nx11 = n011 + (n111 - n011) * ux;

        const nxy0 = nx00 + (nx10 - nx00) * uy;
        const nxy1 = nx01 + (nx11 - nx01) * uy;

        return nxy0 + (nxy1 - nxy0) * uz;
    }

    function fbm3(x, y, z, octaves) {
        let val = 0.0;
        let amp = 0.5;
        let freq = 1.0;
        for (let i = 0; i < octaves; i++) {
            val += amp * noise3(x * freq, y * freq, z * freq);
            freq *= 2.03;
            amp *= 0.5;
        }
        return val;
    }

    function ridged3(x, y, z, octaves) {
        let val = 0.0;
        let amp = 0.5;
        let freq = 1.0;
        for (let i = 0; i < octaves; i++) {
            const n = 1.0 - Math.abs(noise3(x * freq, y * freq, z * freq) * 2.0 - 1.0);
            val += amp * n * n;
            freq *= 2.07;
            amp *= 0.5;
        }
        return val;
    }

    function clamp01(v) {
        return v < 0 ? 0 : (v > 1 ? 1 : v);
    }

    function smoothstep(e0, e1, x) {
        const t = clamp01((x - e0) / (e1 - e0));
        return t * t * (3.0 - 2.0 * t);
    }

    function mixColor(c1, c2, t) {
        return [
            c1[0] + (c2[0] - c1[0]) * t,
            c1[1] + (c2[1] - c1[1]) * t,
            c1[2] + (c2[2] - c1[2]) * t
        ];
    }

    function makeSphericalTexture(width, height, pixelFn) {
        const canvas = document.createElement('canvas');
        canvas.width = width;
        canvas.height = height;
        const ctx = canvas.getContext('2d');
        const img = ctx.createImageData(width, height);
        const data = img.data;

        const twoPi = Math.PI * 2.0;
        let ptr = 0;
        for (let y = 0; y < height; y++) {
            const v = (y + 0.5) / height;
            const phi = v * Math.PI;
            const sinPhi = Math.sin(phi);
            const sy = Math.cos(phi); // +1 North Pole, -1 South Pole

            for (let x = 0; x < width; x++) {
                const u = (x + 0.5) / width;
                const theta = u * twoPi;
                const sx = sinPhi * Math.cos(theta);
                const sz = sinPhi * Math.sin(theta);

                const rgba = pixelFn(sx, sy, sz, u, v);
                data[ptr++] = rgba[0];
                data[ptr++] = rgba[1];
                data[ptr++] = rgba[2];
                data[ptr++] = rgba.length > 3 ? rgba[3] : 255;
            }
        }

        ctx.putImageData(img, 0, 0);
        const tex = new THREE.CanvasTexture(canvas);
        tex.wrapS = THREE.RepeatWrapping;
        tex.wrapT = THREE.ClampToEdgeWrapping;
        tex.colorSpace = THREE.SRGBColorSpace;
        tex.needsUpdate = true;
        return tex;
    }

    function generateAll(highQuality) {
        const W = highQuality ? 768 : 512;
        const H = W >> 1;

        // 1. Mercury: Cratered metallic-silicate surface
        const mercury = makeSphericalTexture(W >> 1, H >> 1, (sx, sy, sz) => {
            const base = fbm3(sx * 3.2 + 5.1, sy * 3.2, sz * 3.2, 5);
            const craters = ridged3(sx * 9.5 + 12.0, sy * 9.5 - 3.0, sz * 9.5, 3);
            const rays = smoothstep(0.68, 0.88, craters);
            const lum = clamp01(0.32 + base * 0.42 - craters * 0.16 + rays * 0.25);
            return [
                Math.round(lum * 212),
                Math.round(lum * 198),
                Math.round(lum * 184),
                255
            ];
        });

        // 2. Venus: Swirling sulfuric golden-cream chevron clouds
        const venus = makeSphericalTexture(W >> 1, H >> 1, (sx, sy, sz, u) => {
            const chevron = Math.abs(sy) * 1.4;
            const warp = fbm3(sx * 2.4, sy * 3.5, sz * 2.4, 4) * 0.45;
            const band = Math.sin((sy * 7.5 + warp * 3.5 + chevron) * Math.PI) * 0.5 + 0.5;
            const detail = fbm3(sx * 4.5 + warp, sy * 8.0, sz * 4.5 + u * 0.5, 4);
            const t = clamp01(band * 0.48 + detail * 0.52);
            const c = mixColor([188, 134, 62], [250, 224, 162], t);
            return [c[0], c[1], c[2], 255];
        });

        // 3. Earth Albedo + Earth Aux (R = Ocean Specular, G = Night City Lights)
        const earthAuxCanvas = document.createElement('canvas');
        earthAuxCanvas.width = W;
        earthAuxCanvas.height = H;
        const auxCtx = earthAuxCanvas.getContext('2d');
        const auxImg = auxCtx.createImageData(W, H);
        const auxData = auxImg.data;
        let auxPtr = 0;

        const earth = makeSphericalTexture(W, H, (sx, sy, sz) => {
            const warpX = fbm3(sx * 2.1 + 11.3, sy * 2.1, sz * 2.1, 3) * 0.55;
            const warpZ = fbm3(sx * 2.1, sy * 2.1 + 7.7, sz * 2.1, 3) * 0.55;
            const cont = fbm3((sx + warpX) * 1.85 + 3.4, sy * 1.95, (sz + warpZ) * 1.85 - 2.1, 6);
            const absLat = Math.abs(sy);
            const ice = smoothstep(0.80, 0.93, absLat + (cont - 0.5) * 0.16);

            let col;
            let oceanSpec = 0;
            let cityGlow = 0;

            const seaLevel = 0.505;
            if (ice > 0.55) {
                col = mixColor([215, 236, 250], [248, 252, 255], ice);
                oceanSpec = 40;
            } else if (cont < seaLevel) {
                // Ocean: deep navy to bright coastal turquoise
                const depth = clamp01((seaLevel - cont) / 0.22);
                const shelf = smoothstep(0.08, 0.0, seaLevel - cont);
                col = mixColor([14, 72, 158], [6, 28, 86], depth);
                col = mixColor(col, [28, 168, 198], shelf * 0.65);
                oceanSpec = 235;
            } else {
                // Land: lush forest, savanna/desert belts, mountain snow
                const elev = clamp01((cont - seaLevel) / 0.28);
                const aridity = smoothstep(0.12, 0.42, absLat) * (1.0 - smoothstep(0.42, 0.68, absLat));
                const moisture = fbm3(sx * 6.0 + 21.0, sy * 6.0, sz * 6.0, 4);
                const desertFactor = clamp01(aridity * 1.25 - moisture * 0.65);

                let land = mixColor([34, 118, 54], [78, 148, 62], moisture);
                land = mixColor(land, [206, 174, 108], desertFactor);
                const mountain = smoothstep(0.45, 0.85, elev);
                land = mixColor(land, [132, 120, 108], mountain);
                const peakSnow = smoothstep(0.76, 0.95, elev);
                col = mixColor(land, [245, 248, 252], peakSnow);

                // City lights cluster near coasts & temperate latitudes
                const coastProx = smoothstep(0.09, 0.005, cont - seaLevel);
                const habitable = (1.0 - smoothstep(0.62, 0.82, absLat)) * (1.0 - mountain);
                const urbanCluster = fbm3(sx * 24.0 + 4.0, sy * 24.0, sz * 24.0, 3);
                const sparks = smoothstep(0.56, 0.78, urbanCluster + coastProx * 0.22) * habitable;
                cityGlow = Math.round(clamp01(sparks * 1.35) * 255);
            }

            auxData[auxPtr++] = oceanSpec;
            auxData[auxPtr++] = cityGlow;
            auxData[auxPtr++] = 0;
            auxData[auxPtr++] = 255;

            return [Math.round(col[0]), Math.round(col[1]), Math.round(col[2]), 255];
        });

        auxCtx.putImageData(auxImg, 0, 0);
        const earthAux = new THREE.CanvasTexture(earthAuxCanvas);
        earthAux.wrapS = THREE.RepeatWrapping;
        earthAux.wrapT = THREE.ClampToEdgeWrapping;
        earthAux.needsUpdate = true;

        // 4. Earth Swirling Cloud Layer
        const earthClouds = makeSphericalTexture(W, H, (sx, sy, sz) => {
            const swirl = fbm3(sx * 3.2 + 9.0, sy * 3.8, sz * 3.2 - 4.0, 4) * 0.65;
            const c = fbm3(sx * 5.2 + swirl, sy * 6.0 + swirl * 0.5, sz * 5.2 - swirl, 5);
            const alpha = smoothstep(0.49, 0.76, c);
            return [255, 255, 255, Math.round(alpha * 225)];
        });

        // 5. Mars: Rusty ochre, basaltic maria, canyon scar, polar ice caps
        const mars = makeSphericalTexture(W, H, (sx, sy, sz) => {
            const n = fbm3(sx * 2.8 + 8.2, sy * 2.8, sz * 2.8 + 1.4, 5);
            const darkBasalt = smoothstep(0.54, 0.36, n);
            const craters = ridged3(sx * 10.0, sy * 10.0, sz * 10.0, 3);
            // Equatorial canyon rift (Valles Marineris style)
            const canyonMask = Math.exp(-Math.pow((sy + 0.12) * 14.0, 2.0)) *
                Math.exp(-Math.pow((sx - 0.75) * 3.5, 2.0));

            let col = mixColor([218, 108, 56], [238, 148, 88], n);
            col = mixColor(col, [96, 52, 38], darkBasalt * 0.68);
            col = mixColor(col, [68, 30, 20], clamp01(canyonMask * 0.85));
            col = mixColor(col, [235, 175, 125], smoothstep(0.65, 0.9, craters) * 0.25);

            const polar = smoothstep(0.86, 0.94, Math.abs(sy) + (n - 0.5) * 0.08);
            col = mixColor(col, [246, 244, 242], polar);
            return [Math.round(col[0]), Math.round(col[1]), Math.round(col[2]), 255];
        });

        // 6. Jupiter: Turbulent Zonal Bands + Swirling Great Red Spot
        const jupiter = makeSphericalTexture(W, H, (sx, sy, sz, u) => {
            const turb = fbm3(sx * 3.8 + 2.0, sy * 11.0, sz * 3.8, 5) * 0.12;
            const lat = sy + turb;
            const belt1 = Math.sin(lat * 26.0) * 0.5 + 0.5;
            const belt2 = Math.cos(lat * 54.0 + turb * 18.0) * 0.5 + 0.5;
            const eddy = fbm3(sx * 8.0 + belt1, sy * 18.0, sz * 8.0 - belt2, 4);

            let col = mixColor([238, 224, 196], [194, 132, 82], belt1);
            col = mixColor(col, [142, 88, 58], smoothstep(0.55, 0.88, belt2) * 0.55);
            col = mixColor(col, [248, 240, 225], smoothstep(0.6, 0.85, eddy) * 0.4);
            // Polar slate shading
            col = mixColor(col, [118, 114, 118], smoothstep(0.72, 0.96, Math.abs(sy)) * 0.65);

            // Great Red Spot at ~22 deg South (sy ~ -0.37), u ~ 0.35
            const du = ((u - 0.35 + 1.5) % 1.0) - 0.5;
            const dy = sy + 0.36;
            const spotDist = Math.sqrt((du * 7.2) * (du * 7.2) + (dy * 12.5) * (dy * 12.5));
            if (spotDist < 1.15) {
                const angle = Math.atan2(dy * 12.5, du * 7.2) + (1.15 - spotDist) * 3.6;
                const swirlVal = Math.sin(angle * 3.0 + spotDist * 8.0) * 0.5 + 0.5;
                const spotMask = smoothstep(1.12, 0.35, spotDist);
                const spotCol = mixColor([215, 76, 42], [242, 138, 86], swirlVal * 0.55);
                col = mixColor(col, spotCol, spotMask * 0.92);
            }

            return [Math.round(col[0]), Math.round(col[1]), Math.round(col[2]), 255];
        });

        // 7. Saturn: Silky butterscotch-gold bands + subtle polar hexagon tint
        const saturn = makeSphericalTexture(W, H, (sx, sy, sz) => {
            const turb = fbm3(sx * 2.6, sy * 9.0, sz * 2.6, 4) * 0.05;
            const lat = sy + turb;
            const b1 = Math.sin(lat * 22.0) * 0.5 + 0.5;
            const b2 = Math.sin(lat * 48.0 + 1.2) * 0.5 + 0.5;
            let col = mixColor([214, 186, 132], [244, 226, 178], b1);
            col = mixColor(col, [178, 145, 96], b2 * 0.32);
            col = mixColor(col, [126, 138, 136], smoothstep(0.78, 0.98, Math.abs(sy)) * 0.55);
            return [Math.round(col[0]), Math.round(col[1]), Math.round(col[2]), 255];
        });

        // 8. Uranus: Pale cyan-aquamarine ice giant
        const uranus = makeSphericalTexture(W >> 1, H >> 1, (sx, sy, sz) => {
            const n = fbm3(sx * 2.2, sy * 6.0, sz * 2.2, 3) * 0.08;
            const band = Math.sin((sy + n) * 12.0) * 0.5 + 0.5;
            let col = mixColor([118, 218, 232], [174, 240, 246], band * 0.45 + smoothstep(0.5, 0.98, Math.abs(sy)) * 0.35);
            return [Math.round(col[0]), Math.round(col[1]), Math.round(col[2]), 255];
        });

        // 9. Neptune: Deep electric cobalt-azure + white methane streaks + Great Dark Spot
        const neptune = makeSphericalTexture(W >> 1, H >> 1, (sx, sy, sz, u) => {
            const turb = fbm3(sx * 3.0, sy * 10.0, sz * 3.0, 4) * 0.08;
            const band = Math.sin((sy + turb) * 20.0) * 0.5 + 0.5;
            let col = mixColor([24, 68, 196], [48, 122, 238], band);

            // High-altitude white methane cirrus streaks
            const streak = fbm3(sx * 4.5, sy * 28.0, sz * 4.5, 4);
            col = mixColor(col, [215, 242, 255], smoothstep(0.68, 0.84, streak) * 0.65);

            // Great Dark Spot
            const du = ((u - 0.62 + 1.5) % 1.0) - 0.5;
            const dy = sy + 0.32;
            const d = Math.sqrt((du * 8.5) * (du * 8.5) + (dy * 14.0) * (dy * 14.0));
            col = mixColor(col, [12, 28, 112], smoothstep(1.0, 0.25, d) * 0.78);

            return [Math.round(col[0]), Math.round(col[1]), Math.round(col[2]), 255];
        });

        // 10. Pluto: Warm nitrogen-charcoal + Tombaugh Regio Heart
        const pluto = makeSphericalTexture(W >> 1, H >> 1, (sx, sy, sz, u) => {
            const n = fbm3(sx * 3.4 + 4.0, sy * 3.4, sz * 3.4, 5);
            let col = mixColor([112, 78, 62], [198, 168, 142], n);
            const du = (((u - 0.5) * 4.2));
            const dy = (sy - 0.05) * 3.6;
            // Heart-like Tombaugh Regio silhouette
            const heartEq = Math.pow(du * du + dy * dy - 0.28, 3.0) - du * du * Math.pow(dy + 0.15, 3.0);
            if (heartEq < 0.0) {
                col = mixColor(col, [244, 234, 218], clamp01(-heartEq * 16.0) * 0.82);
            }
            return [Math.round(col[0]), Math.round(col[1]), Math.round(col[2]), 255];
        });

        // 11. Rocky Moon Texture (shared/tinted for Moon & rocky moons)
        const moon = makeSphericalTexture(256, 128, (sx, sy, sz) => {
            const maria = fbm3(sx * 2.3, sy * 2.3, sz * 2.3, 4);
            const craters = ridged3(sx * 8.0 + 3.0, sy * 8.0, sz * 8.0, 3);
            let lum = 0.42 + maria * 0.35 - smoothstep(0.3, 0.55, 1.0 - maria) * 0.22 + (craters - 0.5) * 0.18;
            lum = clamp01(lum);
            return [Math.round(lum * 235), Math.round(lum * 232), Math.round(lum * 228), 255];
        });

        return {
            mercury,
            venus,
            earth,
            earthAux,
            earthClouds,
            mars,
            jupiter,
            saturn,
            uranus,
            neptune,
            pluto,
            moon
        };
    }

    return {
        generateAll
    };
})();
