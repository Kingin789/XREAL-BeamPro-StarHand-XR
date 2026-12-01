/**
 * XREAL Solar Orb XR — 3D Solar System & Spatial Floating Orb Scene Graph
 * Includes:
 * - Sun + 8 Planets + Pluto + Major Moons + 850 Instanced Asteroids
 * - Holographic Containment Sphere & Counter-Rotating Gyro Rings (6DoF 悬浮球)
 * - Compact Floating Orb <-> Room-Scale Solar System smooth morphing
 * - Planetary Alignment ("九星连珠") & Solar Flare Plasma Shockwave ("太阳耀斑")
 * - Pure Black XR Optical AR Mode / Polar Holotable Grid / Optional PC Starfield
 */
window.SolarXR = window.SolarXR || {};

window.SolarXR.System = (function () {

    const PLANET_CATALOG = [
        {
            id: 'sun',
            cn: '太阳',
            en: 'SUN',
            swatch: '#ffaa22',
            radius: 2.9,
            orbitRadius: 0,
            orbitSpeed: 0,
            tiltDeg: 7.25,
            spinSpeed: 0.18,
            inclinationDeg: 0,
            stats: {
                diameter: '1,392,700 km',
                period: '自转 ~25.4 天',
                temp: '表面 5,500°C',
                gravity: '274 m/s² (28G)'
            },
            desc: '太阳系中心的黄矮星，占据整个太阳系 99.86% 的质量。点击上方「太阳耀斑」可释放日冕等离子冲击波点亮行星极光！'
        },
        {
            id: 'mercury',
            cn: '水星',
            en: 'MERCURY',
            swatch: '#c9bdb0',
            texKey: 'mercury',
            radius: 0.48,
            orbitRadius: 4.9,
            orbitSpeed: 1.58,
            tiltDeg: 0.03,
            spinSpeed: 0.22,
            inclinationDeg: 3.2,
            rimColor: 0xd8c8b4,
            rimStrength: 0.38,
            stats: {
                diameter: '4,879 km',
                period: '88 地球日',
                temp: '-173°C ~ 427°C',
                gravity: '3.7 m/s²'
            },
            desc: '距离太阳最近、公转最快的岩质行星，遍布古老撞击盆地（卡洛里盆地），昼夜温差高达 600°C。'
        },
        {
            id: 'venus',
            cn: '金星',
            en: 'VENUS',
            swatch: '#f5d284',
            texKey: 'venus',
            radius: 0.80,
            orbitRadius: 7.0,
            orbitSpeed: 1.16,
            tiltDeg: 177.3,
            spinSpeed: -0.15,
            inclinationDeg: 1.8,
            rimColor: 0xffcc66,
            rimStrength: 0.62,
            atmoColor: 0xffc864,
            atmoIntensity: 0.58,
            stats: {
                diameter: '12,104 km',
                period: '224.7 地球日',
                temp: '464°C (温室极值)',
                gravity: '8.87 m/s²'
            },
            desc: '太阳系中自转方向相反（太阳西升东落）的浓厚云层星球，浓密硫酸云反射强光，是夜空中最亮的「启明星」。'
        },
        {
            id: 'earth',
            cn: '地球',
            en: 'EARTH',
            swatch: '#2ea8ff',
            texKey: 'earth',
            hasAux: true,
            hasClouds: true,
            radius: 0.90,
            orbitRadius: 9.6,
            orbitSpeed: 0.92,
            tiltDeg: 23.44,
            spinSpeed: 0.85,
            inclinationDeg: 0.0,
            rimColor: 0x38b6ff,
            rimStrength: 0.68,
            atmoColor: 0x2ca8ff,
            atmoIntensity: 0.78,
            moons: [
                { name: '月球', radius: 0.24, dist: 1.68, speed: 2.6, tilt: 5.1, color: 0xe8e6e2 }
            ],
            stats: {
                diameter: '12,742 km',
                period: '365.25 天',
                temp: '平均 15°C',
                gravity: '9.81 m/s² (1G)'
            },
            desc: '我们的蓝色家园！拉近旋转到地球背光面，可在真实空间透视中看到海岸线点亮的璀璨黄金城市夜景灯光与流动云层。'
        },
        {
            id: 'mars',
            cn: '火星',
            en: 'MARS',
            swatch: '#eb6c3c',
            texKey: 'mars',
            radius: 0.66,
            orbitRadius: 12.2,
            orbitSpeed: 0.72,
            tiltDeg: 25.19,
            spinSpeed: 0.80,
            inclinationDeg: 1.5,
            rimColor: 0xff8552,
            rimStrength: 0.50,
            atmoColor: 0xff7b47,
            atmoIntensity: 0.36,
            moons: [
                { name: '火卫一', radius: 0.08, dist: 1.02, speed: 4.4, tilt: 1.1, color: 0xc2a896 },
                { name: '火卫二', radius: 0.06, dist: 1.32, speed: 2.9, tilt: 1.8, color: 0xb59e8e }
            ],
            stats: {
                diameter: '6,779 km',
                period: '687 地球日',
                temp: '平均 -63°C',
                gravity: '3.72 m/s²'
            },
            desc: '氧化铁铸就的红色星球，拥有横跨赤道的水手号峡谷与洁白南北极冠，两颗微型卫星正快速环绕运行。'
        },
        {
            id: 'jupiter',
            cn: '木星',
            en: 'JUPITER',
            swatch: '#e3a86b',
            texKey: 'jupiter',
            radius: 1.98,
            orbitRadius: 18.4,
            orbitSpeed: 0.43,
            tiltDeg: 3.13,
            spinSpeed: 1.45,
            inclinationDeg: 1.1,
            rimColor: 0xffca8a,
            rimStrength: 0.46,
            atmoColor: 0xffbe78,
            atmoIntensity: 0.42,
            moons: [
                { name: '木卫一 Io', radius: 0.14, dist: 2.55, speed: 3.4, tilt: 0.4, color: 0xffd24c },
                { name: '木卫二 Europa', radius: 0.13, dist: 3.05, speed: 2.4, tilt: 0.5, color: 0xdff6ff },
                { name: '木卫三 Ganymede', radius: 0.18, dist: 3.65, speed: 1.7, tilt: 0.2, color: 0xc2b8ab },
                { name: '木卫四 Callisto', radius: 0.16, dist: 4.25, speed: 1.15, tilt: 0.3, color: 0x9c9288 }
            ],
            stats: {
                diameter: '139,820 km',
                period: '11.86 地球年',
                temp: '云顶 -110°C',
                gravity: '24.79 m/s²'
            },
            desc: '太阳系体积与质量最大的气态巨行星，南半球翻涌着比地球还大的超级风暴「大红斑」，四颗伽利略卫星环绕其侧。'
        },
        {
            id: 'saturn',
            cn: '土星',
            en: 'SATURN',
            swatch: '#eed294',
            texKey: 'saturn',
            radius: 1.62,
            orbitRadius: 24.8,
            orbitSpeed: 0.31,
            tiltDeg: 26.73,
            spinSpeed: 1.32,
            inclinationDeg: 2.1,
            rimColor: 0xffe29e,
            rimStrength: 0.48,
            atmoColor: 0xffe09c,
            atmoIntensity: 0.40,
            ring: {
                inner: 1.98,
                outer: 3.88,
                isUranus: false
            },
            moons: [
                { name: '土卫六 Titan', radius: 0.19, dist: 4.45, speed: 1.35, tilt: 0.3, color: 0xf2a949 }
            ],
            stats: {
                diameter: '116,460 km',
                period: '29.45 地球年',
                temp: '云顶 -140°C',
                gravity: '10.44 m/s²'
            },
            desc: '太阳系最华丽的冰晶光环巨星！拉近观察可见卡西尼环缝、恩克环缝，以及土星本体实时投射在光环上的立体弧形阴影。'
        },
        {
            id: 'uranus',
            cn: '天王星',
            en: 'URANUS',
            swatch: '#7ee6f2',
            texKey: 'uranus',
            radius: 1.16,
            orbitRadius: 30.2,
            orbitSpeed: 0.22,
            tiltDeg: 97.77,
            spinSpeed: -0.95,
            inclinationDeg: 0.8,
            rimColor: 0x7af4ff,
            rimStrength: 0.62,
            atmoColor: 0x6ceeff,
            atmoIntensity: 0.55,
            ring: {
                inner: 1.48,
                outer: 2.16,
                isUranus: true
            },
            stats: {
                diameter: '50,724 km',
                period: '84 地球年',
                temp: '-195°C (极寒冰巨星)',
                gravity: '8.69 m/s²'
            },
            desc: '以近 98° 倾角「躺着自转」的青蓝色冰巨星，甲烷大气吸收红光呈现清澈冰青色，并带有竖直纤细的暗色光环。'
        },
        {
            id: 'neptune',
            cn: '海王星',
            en: 'NEPTUNE',
            swatch: '#3a75ff',
            texKey: 'neptune',
            radius: 1.12,
            orbitRadius: 34.8,
            orbitSpeed: 0.17,
            tiltDeg: 28.32,
            spinSpeed: 1.02,
            inclinationDeg: 1.6,
            rimColor: 0x4d94ff,
            rimStrength: 0.68,
            atmoColor: 0x3b82ff,
            atmoIntensity: 0.62,
            moons: [
                { name: '海卫一 Triton', radius: 0.14, dist: 1.95, speed: -2.1, tilt: 22.0, color: 0xd9ecff }
            ],
            stats: {
                diameter: '49,244 km',
                period: '164.8 地球年',
                temp: '-201°C',
                gravity: '11.15 m/s²'
            },
            desc: '深邃电光蔚蓝的远日冰巨星，拥有太阳系最强超音速风暴（风速逾 2,100 km/h）与逆行公转的冰火山卫星海卫一。'
        },
        {
            id: 'pluto',
            cn: '冥王星',
            en: 'PLUTO',
            swatch: '#d9bfa9',
            texKey: 'pluto',
            radius: 0.46,
            orbitRadius: 38.4,
            orbitSpeed: 0.12,
            tiltDeg: 122.5,
            spinSpeed: -0.35,
            inclinationDeg: 9.5,
            rimColor: 0xe8d4c4,
            rimStrength: 0.45,
            stats: {
                diameter: '2,377 km',
                period: '248 地球年',
                temp: '-229°C',
                gravity: '0.62 m/s²'
            },
            desc: '柯伊伯带最具传奇色彩的矮行星，大倾角立体轨道让整个空间悬浮球更具纵深感，表面拥有著名的氮冰平原「冥王星之心」。'
        }
    ];

    function create(scene, highQuality) {
        const textures = window.SolarXR.Textures.generateAll(highQuality);
        const Shaders = window.SolarXR.Shaders;

        // Root container for entire Solar Orb (allows smooth orb collapse/expand scaling & spatial pan)
        const rootGroup = new THREE.Group();
        scene.add(rootGroup);

        const solarGroup = new THREE.Group();
        rootGroup.add(solarGroup);

        // Shared Sphere Geometries (minimizes memory & GPU state changes)
        const hiSphereGeo = new THREE.SphereGeometry(1, highQuality ? 56 : 40, highQuality ? 40 : 28);
        const medSphereGeo = new THREE.SphereGeometry(1, 28, 20);
        const moonSphereGeo = new THREE.SphereGeometry(1, 16, 12);

        const bodies = [];
        const planetMaterials = [];
        const ringMaterials = [];
        const orbitLinesGroup = new THREE.Group();
        solarGroup.add(orbitLinesGroup);

        // 1. Build Sun + Volumetric Corona + Flare Shockwave Ring
        const sunPivot = new THREE.Group();
        solarGroup.add(sunPivot);

        const sunMat = Shaders.createSunMaterial();
        const sunMesh = new THREE.Mesh(hiSphereGeo, sunMat);
        sunMesh.scale.setScalar(PLANET_CATALOG[0].radius);
        sunPivot.add(sunMesh);

        const coronaMat = Shaders.createCoronaMaterial();
        const coronaPlane = new THREE.Mesh(new THREE.PlaneGeometry(23.0, 23.0), coronaMat);
        sunPivot.add(coronaPlane);

        // Solar Flare Plasma Shockwave Ring
        const flareGeo = new THREE.RingGeometry(0.82, 1.0, 96);
        flareGeo.rotateX(-Math.PI / 2);
        const flareMat = new THREE.MeshBasicMaterial({
            color: 0xffaa33,
            transparent: true,
            opacity: 0.0,
            side: THREE.DoubleSide,
            depthWrite: false,
            blending: THREE.AdditiveBlending
        });
        const flareRing = new THREE.Mesh(flareGeo, flareMat);
        flareRing.visible = false;
        solarGroup.add(flareRing);

        bodies.push({
            index: 0,
            meta: PLANET_CATALOG[0],
            orbitGroup: sunPivot,
            bodyGroup: sunPivot,
            mesh: sunMesh,
            angle: 0,
            naturalAngle: 0,
            worldPos: new THREE.Vector3(0, 0, 0),
            moons: []
        });

        // 2. Build Planets, Atmospheres, Rings, Moons & Orbit Trails
        for (let i = 1; i < PLANET_CATALOG.length; i++) {
            const cfg = PLANET_CATALOG[i];

            // Inclined orbital plane group
            const orbitPlane = new THREE.Group();
            orbitPlane.rotation.z = THREE.MathUtils.degToRad(cfg.inclinationDeg || 0);
            orbitPlane.rotation.x = THREE.MathUtils.degToRad((i % 3 - 1) * 1.1);
            solarGroup.add(orbitPlane);

            // Subtle warm starlight orbital path (hidden by default for pure realism!)
            const segs = 128;
            const orbitPts = [];
            for (let s = 0; s <= segs; s++) {
                const a = (s / segs) * Math.PI * 2;
                orbitPts.push(new THREE.Vector3(Math.cos(a) * cfg.orbitRadius, 0, Math.sin(a) * cfg.orbitRadius));
            }
            const orbitGeo = new THREE.BufferGeometry().setFromPoints(orbitPts);
            const orbitColor = new THREE.Color(cfg.swatch).lerp(new THREE.Color(0xd8ccb8), 0.55);
            const orbitMat = new THREE.LineBasicMaterial({
                color: orbitColor,
                transparent: true,
                opacity: 0.14,
                blending: THREE.AdditiveBlending,
                depthWrite: false
            });
            const orbitLine = new THREE.Line(orbitGeo, orbitMat);
            orbitLine.rotation.copy(orbitPlane.rotation);
            orbitLinesGroup.add(orbitLine);

            // Moving planet anchor along the orbit
            const bodyHolder = new THREE.Group();
            orbitPlane.add(bodyHolder);

            // Axial tilt group
            const tiltGroup = new THREE.Group();
            tiltGroup.rotation.z = THREE.MathUtils.degToRad(cfg.tiltDeg);
            bodyHolder.add(tiltGroup);

            const pMat = Shaders.createPlanetMaterial({
                map: textures[cfg.texKey],
                auxMap: cfg.hasAux ? textures.earthAux : null,
                hasAux: !!cfg.hasAux,
                rimColor: cfg.rimColor,
                rimStrength: cfg.rimStrength
            });
            planetMaterials.push(pMat);

            const sphereGeo = cfg.radius > 1.0 || cfg.hasAux ? hiSphereGeo : medSphereGeo;
            const pMesh = new THREE.Mesh(sphereGeo, pMat);
            pMesh.scale.setScalar(cfg.radius);
            tiltGroup.add(pMesh);

            // Earth swirling cloud layer
            let cloudMesh = null;
            if (cfg.hasClouds) {
                const cloudMat = new THREE.MeshLambertMaterial({
                    map: textures.earthClouds,
                    transparent: true,
                    opacity: 0.88,
                    depthWrite: false
                });
                cloudMesh = new THREE.Mesh(hiSphereGeo, cloudMat);
                cloudMesh.scale.setScalar(cfg.radius * 1.022);
                tiltGroup.add(cloudMesh);
            }

            // Atmospheric Fresnel Glow Shell
            let atmoMat = null;
            if (cfg.atmoColor) {
                atmoMat = Shaders.createAtmosphereMaterial(cfg.atmoColor, cfg.atmoIntensity);
                const atmoMesh = new THREE.Mesh(medSphereGeo, atmoMat);
                atmoMesh.scale.setScalar(cfg.radius * 1.12);
                tiltGroup.add(atmoMesh);
            }

            // Planetary Ring System (Saturn & Uranus)
            let ringMat = null;
            if (cfg.ring) {
                const rGeo = new THREE.RingGeometry(cfg.ring.inner, cfg.ring.outer, highQuality ? 112 : 72, 2);
                ringMat = Shaders.createRingMaterial({
                    innerRadius: cfg.ring.inner,
                    outerRadius: cfg.ring.outer,
                    planetRadius: cfg.radius,
                    isUranus: cfg.ring.isUranus
                });
                ringMaterials.push({ mat: ringMat, bodyIndex: i });
                const rMesh = new THREE.Mesh(rGeo, ringMat);
                rMesh.rotation.x = Math.PI / 2;
                tiltGroup.add(rMesh);
            }

            // Moons
            const moonEntries = [];
            if (cfg.moons) {
                cfg.moons.forEach((mCfg, mIdx) => {
                    const mOrbit = new THREE.Group();
                    mOrbit.rotation.z = THREE.MathUtils.degToRad(mCfg.tilt || 0);
                    bodyHolder.add(mOrbit);

                    const mMat = new THREE.MeshStandardMaterial({
                        map: textures.moon,
                        color: mCfg.color,
                        roughness: 0.85,
                        metalness: 0.05,
                        emissive: new THREE.Color(mCfg.color).multiplyScalar(0.18)
                    });
                    const mMesh = new THREE.Mesh(moonSphereGeo, mMat);
                    mMesh.scale.setScalar(mCfg.radius);
                    const startA = (mIdx * 1.7) + 0.5;
                    mMesh.position.set(Math.cos(startA) * mCfg.dist, 0, Math.sin(startA) * mCfg.dist);
                    mOrbit.add(mMesh);

                    moonEntries.push({
                        mesh: mMesh,
                        dist: mCfg.dist,
                        speed: mCfg.speed,
                        angle: startA
                    });
                });
            }

            // Spread initial planetary angles aesthetically around 360 deg
            const initAngle = (i * 2.39996) % (Math.PI * 2); // Golden angle distribution!
            bodyHolder.position.set(
                Math.cos(initAngle) * cfg.orbitRadius,
                0,
                Math.sin(initAngle) * cfg.orbitRadius
            );

            bodies.push({
                index: i,
                meta: cfg,
                orbitPlane,
                bodyHolder,
                tiltGroup,
                mesh: pMesh,
                cloudMesh,
                pMat,
                atmoMat,
                ringMat,
                angle: initAngle,
                naturalAngle: initAngle,
                worldPos: new THREE.Vector3(),
                moons: moonEntries
            });
        }

        // Lights for Moons & Clouds
        const sunPointLight = new THREE.PointLight(0xfff4dd, 2.6, 220, 0.25);
        solarGroup.add(sunPointLight);
        const xrAmbientLight = new THREE.AmbientLight(0x3a5270, 0.72);
        solarGroup.add(xrAmbientLight);

        // 3. GPU-Instanced Main Asteroid Belt (Single Draw Call for 850 Asteroids!)
        const ASTEROID_COUNT = highQuality ? 850 : 500;
        const astGeo = new THREE.IcosahedronGeometry(0.085, 0);
        const astMat = new THREE.MeshStandardMaterial({
            color: 0xbcae9e,
            roughness: 0.82,
            metalness: 0.18,
            emissive: 0x241f1a
        });
        const asteroidBelt = new THREE.InstancedMesh(astGeo, astMat, ASTEROID_COUNT);
        const astData = [];
        const dummy = new THREE.Object3D();
        for (let a = 0; a < ASTEROID_COUNT; a++) {
            const r = 14.3 + Math.random() * 2.1;
            const ang = Math.random() * Math.PI * 2;
            const yOff = (Math.random() - 0.5) * 0.85;
            const sx = 0.55 + Math.random() * 1.35;
            const sy = 0.45 + Math.random() * 1.15;
            const sz = 0.55 + Math.random() * 1.35;
            astData.push({ r, ang, yOff, sx, sy, sz, speed: 0.48 + Math.random() * 0.18 });
            dummy.position.set(Math.cos(ang) * r, yOff, Math.sin(ang) * r);
            dummy.rotation.set(a * 0.7, a * 1.3, a * 0.4);
            dummy.scale.set(sx, sy, sz);
            dummy.updateMatrix();
            asteroidBelt.setMatrixAt(a, dummy.matrix);
        }
        asteroidBelt.instanceMatrix.needsUpdate = true;
        solarGroup.add(asteroidBelt);

        // 4. Holographic Floating Orb Containment Sphere & Gyro Rings (空间6DoF悬浮球壳)
        const orbShellGroup = new THREE.Group();
        rootGroup.add(orbShellGroup);

        const ORB_RADIUS = 41.5;
        const orbShellMat = Shaders.createOrbShellMaterial();
        const orbShellMesh = new THREE.Mesh(
            new THREE.SphereGeometry(ORB_RADIUS, 48, 32),
            orbShellMat
        );
        orbShellGroup.add(orbShellMesh);

        // Sleek counter-rotating holographic gyroscope rings
        function makeGyroRing(radius, colorHex, opacity) {
            const pts = [];
            const n = 144;
            for (let i = 0; i <= n; i++) {
                const a = (i / n) * Math.PI * 2;
                pts.push(new THREE.Vector3(Math.cos(a) * radius, 0, Math.sin(a) * radius));
            }
            const g = new THREE.BufferGeometry().setFromPoints(pts);
            const m = new THREE.LineBasicMaterial({
                color: colorHex,
                transparent: true,
                opacity: opacity,
                blending: THREE.AdditiveBlending,
                depthWrite: false
            });
            return new THREE.Line(g, m);
        }

        const gyroRing1 = makeGyroRing(ORB_RADIUS * 1.008, 0xe8d5b5, 0.18);
        const gyroRing2 = makeGyroRing(ORB_RADIUS * 1.022, 0xffbe3b, 0.16);
        gyroRing2.rotation.x = Math.PI / 2.7;
        const gyroRing3 = makeGyroRing(ORB_RADIUS * 1.015, 0xd8c4a8, 0.12);
        gyroRing3.rotation.z = Math.PI / 2.5;
        orbShellGroup.add(gyroRing1);
        orbShellGroup.add(gyroRing2);
        orbShellGroup.add(gyroRing3);
        orbShellGroup.visible = false;
        orbitLinesGroup.visible = false;

        // 5. Background Mode Helpers:
        // Mode 0 = Pure #000000 XR Optical See-Through (Default)
        // Mode 1 = XR Polar Holotable Reference Grid (Still #000000 sky!)
        // Mode 2 = Deep Space Starfield (For PC monitor preview)
        const polarGridGroup = new THREE.Group();
        polarGridGroup.position.y = -3.2;
        polarGridGroup.visible = false;
        rootGroup.add(polarGridGroup);

        [10, 20, 30, 40].forEach((r, idx) => {
            polarGridGroup.add(makeGyroRing(r, idx % 2 === 0 ? 0x00f0ff : 0x0088cc, 0.20));
        });
        const spokePts = [];
        for (let k = 0; k < 12; k++) {
            const a = (k / 12) * Math.PI * 2;
            spokePts.push(new THREE.Vector3(Math.cos(a) * 5, 0, Math.sin(a) * 5));
            spokePts.push(new THREE.Vector3(Math.cos(a) * 40.5, 0, Math.sin(a) * 40.5));
        }
        const spokeLines = new THREE.LineSegments(
            new THREE.BufferGeometry().setFromPoints(spokePts),
            new THREE.LineBasicMaterial({
                color: 0x00d8ff,
                transparent: true,
                opacity: 0.14,
                blending: THREE.AdditiveBlending,
                depthWrite: false
            })
        );
        polarGridGroup.add(spokeLines);

        // Optional Starfield (hidden by default for XR real-world fusion!)
        const STAR_COUNT = 2000;
        const starPositions = new Float32Array(STAR_COUNT * 3);
        const starColors = new Float32Array(STAR_COUNT * 3);
        for (let s = 0; s < STAR_COUNT; s++) {
            const rad = 160 + Math.random() * 140;
            const th = Math.random() * Math.PI * 2;
            const ph = Math.acos(2 * Math.random() - 1);
            starPositions[s * 3] = rad * Math.sin(ph) * Math.cos(th);
            starPositions[s * 3 + 1] = rad * Math.cos(ph);
            starPositions[s * 3 + 2] = rad * Math.sin(ph) * Math.sin(th);

            const tint = Math.random();
            if (tint < 0.25) {
                starColors[s * 3] = 0.68; starColors[s * 3 + 1] = 0.85; starColors[s * 3 + 2] = 1.0;
            } else if (tint < 0.45) {
                starColors[s * 3] = 1.0; starColors[s * 3 + 1] = 0.88; starColors[s * 3 + 2] = 0.68;
            } else {
                starColors[s * 3] = 0.95; starColors[s * 3 + 1] = 0.97; starColors[s * 3 + 2] = 1.0;
            }
        }
        const starGeo = new THREE.BufferGeometry();
        starGeo.setAttribute('position', new THREE.BufferAttribute(starPositions, 3));
        starGeo.setAttribute('color', new THREE.BufferAttribute(starColors, 3));
        const starField = new THREE.Points(
            starGeo,
            new THREE.PointsMaterial({
                size: 1.15,
                vertexColors: true,
                transparent: true,
                opacity: 0.82,
                depthWrite: false
            })
        );
        starField.visible = false; // Pure XR optical transparency by default!
        scene.add(starField);

        // Runtime State
        const state = {
            timeScale: 1.0,
            paused: false,
            alignedMode: false,
            alignBlend: 0.0,
            orbCollapsed: false,
            compactBlend: 0.0,
            shellVisible: false,
            orbitsVisible: false,
            bgMode: 0, // 0: XR Pure Black, 1: XR Polar Grid, 2: Starfield
            nightFill: 0.24,
            flareActive: false,
            flareRadius: -100.0,
            flareBoost: 0.0,
            elapsed: 0.0
        };

        const tmpSunWorld = new THREE.Vector3();

        function triggerSolarFlare() {
            state.flareActive = false;
            state.flareBoost = 0.0;
            flareRing.visible = false;
        }

        function setBgMode(mode) {
            state.bgMode = mode % 3;
            polarGridGroup.visible = (state.bgMode === 1);
            starField.visible = (state.bgMode === 2);
            return state.bgMode;
        }

        function setNightFill(val) {
            state.nightFill = val;
            for (let i = 0; i < planetMaterials.length; i++) {
                planetMaterials[i].uniforms.uNightFill.value = val;
            }
            for (let i = 0; i < ringMaterials.length; i++) {
                ringMaterials[i].mat.uniforms.uNightFill.value = val;
            }
            xrAmbientLight.intensity = 0.35 + val * 1.5;
        }

        function update(dt, activeCamera) {
            const clampedDt = Math.min(dt, 0.05);
            state.elapsed += clampedDt;
            const simDt = state.paused ? 0 : clampedDt * state.timeScale;

            // Smoothly morph between Expanded Solar System (1.0) & Compact Floating Orb (0.24)
            const targetCompact = state.orbCollapsed ? 1.0 : 0.0;
            state.compactBlend += (targetCompact - state.compactBlend) * Math.min(1.0, clampedDt * 6.5);
            const scaleFactor = THREE.MathUtils.lerp(1.0, 0.24, state.compactBlend);
            solarGroup.scale.setScalar(scaleFactor);
            orbShellGroup.scale.setScalar(THREE.MathUtils.lerp(1.0, 0.255, state.compactBlend));

            orbShellGroup.visible = state.shellVisible;
            orbShellMat.uniforms.uTime.value = state.elapsed;
            orbShellMat.uniforms.uCompactFactor.value = state.compactBlend;
            orbShellMat.uniforms.uOpacity.value = state.shellVisible ? 0.55 : 0.0;
            gyroRing1.visible = state.shellVisible;
            gyroRing2.visible = state.shellVisible;
            gyroRing3.visible = state.shellVisible;
            gyroRing1.rotation.y += clampedDt * 0.08;
            gyroRing2.rotation.y -= clampedDt * 0.11;
            gyroRing2.rotation.z += clampedDt * 0.05;
            gyroRing3.rotation.x -= clampedDt * 0.09;

            orbitLinesGroup.visible = state.orbitsVisible;

            // Smooth Planetary Alignment ("九星连珠") blend
            const targetAlign = state.alignedMode ? 1.0 : 0.0;
            state.alignBlend += (targetAlign - state.alignBlend) * Math.min(1.0, clampedDt * 4.2);

            // Sun animation & Corona billboard facing camera
            sunMat.uniforms.uTime.value = state.elapsed;
            coronaMat.uniforms.uTime.value = state.elapsed;
            sunMesh.rotation.y += clampedDt * 0.12;
            if (activeCamera) {
                coronaPlane.quaternion.copy(activeCamera.quaternion);
            }

            // Solar Flare Shockwave propagation
            let worldFlareDist = -100.0;
            if (state.flareActive) {
                state.flareRadius += clampedDt * 24.0;
                state.flareBoost = Math.max(0, state.flareBoost - clampedDt * 1.2);
                flareRing.scale.setScalar(state.flareRadius);
                const fade = 1.0 - THREE.MathUtils.smoothstep(state.flareRadius, 18.0, 56.0);
                flareMat.opacity = fade * 0.72;
                worldFlareDist = state.flareRadius * scaleFactor;

                if (state.flareRadius > 58.0) {
                    state.flareActive = false;
                    flareRing.visible = false;
                    state.flareBoost = 0.0;
                }
            } else {
                state.flareBoost *= 0.92;
            }
            sunMat.uniforms.uFlareBoost.value = state.flareBoost;
            coronaMat.uniforms.uFlareBoost.value = state.flareBoost;

            // Update Sun world position (accounts for spatial panOffset on rootGroup)
            rootGroup.updateMatrixWorld(true);
            sunPivot.getWorldPosition(tmpSunWorld);
            bodies[0].worldPos.copy(tmpSunWorld);

            // Update Planets & Moons
            for (let i = 1; i < bodies.length; i++) {
                const b = bodies[i];
                const cfg = b.meta;

                b.naturalAngle = (b.naturalAngle + simDt * cfg.orbitSpeed * 0.35) % (Math.PI * 2);

                // Shortest angular interpolation toward alignment angle (0.4 rad)
                const alignTarget = 0.45;
                let diff = alignTarget - b.naturalAngle;
                diff = Math.atan2(Math.sin(diff), Math.cos(diff));
                b.angle = b.naturalAngle + diff * state.alignBlend;

                b.bodyHolder.position.set(
                    Math.cos(b.angle) * cfg.orbitRadius,
                    0,
                    Math.sin(b.angle) * cfg.orbitRadius
                );

                // Axial spin
                b.mesh.rotation.y += (state.paused ? clampedDt * 0.08 : simDt * cfg.spinSpeed);
                if (b.cloudMesh) {
                    b.cloudMesh.rotation.y += (state.paused ? clampedDt * 0.11 : simDt * cfg.spinSpeed * 1.28);
                }

                // Moons orbit
                for (let m = 0; m < b.moons.length; m++) {
                    const mn = b.moons[m];
                    mn.angle += simDt * mn.speed * 0.65;
                    mn.mesh.position.set(
                        Math.cos(mn.angle) * mn.dist,
                        0,
                        Math.sin(mn.angle) * mn.dist
                    );
                }
            }

            // Update Asteroid Belt rotation (fast group spin instead of updating 850 matrices if possible,
            // plus subtle differential drift)
            asteroidBelt.rotation.y += simDt * 0.11;

            // Refresh world matrices & sync shader lighting uniforms
            rootGroup.updateMatrixWorld(true);
            for (let i = 1; i < bodies.length; i++) {
                const b = bodies[i];
                b.bodyHolder.getWorldPosition(b.worldPos);
                b.pMat.uniforms.uSunPos.value.copy(tmpSunWorld);
                b.pMat.uniforms.uFlareWaveDist.value = worldFlareDist;
                b.pMat.uniforms.uTime.value = state.elapsed;
                if (b.atmoMat) {
                    b.atmoMat.uniforms.uSunPos.value.copy(tmpSunWorld);
                }
                if (b.ringMat) {
                    b.ringMat.uniforms.uSunPos.value.copy(tmpSunWorld);
                    b.ringMat.uniforms.uPlanetPos.value.copy(b.worldPos);
                    // Scale analytical shadow planet radius with current orb morph scale!
                    b.ringMat.uniforms.uPlanetRadius.value = b.meta.radius * scaleFactor;
                }
            }
        }

        return {
            catalog: PLANET_CATALOG,
            rootGroup,
            solarGroup,
            orbShellGroup,
            bodies,
            state,
            triggerSolarFlare,
            setBgMode,
            setNightFill,
            update
        };
    }

    return {
        PLANET_CATALOG,
        create
    };
})();
