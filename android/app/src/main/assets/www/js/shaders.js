/**
 * XREAL Solar Orb XR — Custom Mobile-GPU-Optimized GLSL Shaders
 * Tuned specifically for Optical See-Through AR (#000000 = Transparent):
 * - Zero square billboard edges (radial smoothstep to 0.0)
 * - Configurable XR Night-Side Optical Fill + Rim Glow so shadowed hemispheres stay solid 3D in AR
 * - Analytical Saturn Ring Shadow + Animated Solar Plasma + Magnetosphere Flare Aurora
 */
window.SolarXR = window.SolarXR || {};

window.SolarXR.Shaders = (function () {

    // Shared compact 3D GLSL noise for Sun plasma & holographic effects
    const GLSL_NOISE_3D = `
        float hash31(vec3 p) {
            p = fract(p * 0.3183099 + vec3(0.1, 0.2, 0.3));
            p *= 17.0;
            return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
        }
        float vnoise(vec3 x) {
            vec3 i = floor(x);
            vec3 f = fract(x);
            f = f * f * (3.0 - 2.0 * f);
            return mix(
                mix(mix(hash31(i + vec3(0,0,0)), hash31(i + vec3(1,0,0)), f.x),
                    mix(hash31(i + vec3(0,1,0)), hash31(i + vec3(1,1,0)), f.x), f.y),
                mix(mix(hash31(i + vec3(0,0,1)), hash31(i + vec3(1,0,1)), f.x),
                    mix(hash31(i + vec3(0,1,1)), hash31(i + vec3(1,1,1)), f.x), f.y),
                f.z
            );
        }
        float fbmSun(vec3 p) {
            float v = 0.0;
            float a = 0.5;
            for (int i = 0; i < 4; i++) {
                v += a * vnoise(p);
                p = p * 2.05 + vec3(1.7, -1.3, 0.9);
                a *= 0.5;
            }
            return v;
        }
    `;

    // 1. Animated Sun Plasma Surface Material
    function createSunMaterial() {
        return new THREE.ShaderMaterial({
            uniforms: {
                uTime: { value: 0 },
                uFlareBoost: { value: 0 }
            },
            vertexShader: `
                varying vec3 vNormalPos;
                varying vec3 vWorldNormal;
                varying vec3 vViewDir;
                void main() {
                    vNormalPos = normalize(position);
                    vec4 worldPos = modelMatrix * vec4(position, 1.0);
                    vWorldNormal = normalize(mat3(modelMatrix) * normal);
                    vViewDir = normalize(cameraPosition - worldPos.xyz);
                    gl_Position = projectionMatrix * viewMatrix * worldPos;
                }
            `,
            fragmentShader: `
                uniform float uTime;
                uniform float uFlareBoost;
                varying vec3 vNormalPos;
                varying vec3 vWorldNormal;
                varying vec3 vViewDir;
                ${GLSL_NOISE_3D}
                void main() {
                    float t = uTime * 0.28;
                    vec3 q = vNormalPos * 4.2 + vec3(t, -t * 0.7, t * 0.5);
                    float n1 = fbmSun(q);
                    float n2 = fbmSun(vNormalPos * 9.5 - vec3(t * 1.4, t * 0.8, -t) + n1 * 1.8);
                    float plasma = clamp(n1 * 0.55 + n2 * 0.65, 0.0, 1.0);

                    // Granulation & dark sunspots
                    float spot = smoothstep(0.28, 0.16, plasma);
                    vec3 deepOrange = vec3(0.92, 0.24, 0.02);
                    vec3 brightGold = vec3(1.0, 0.68, 0.12);
                    vec3 hotCore = vec3(1.0, 0.97, 0.82);

                    vec3 col = mix(deepOrange, brightGold, smoothstep(0.22, 0.68, plasma));
                    col = mix(col, hotCore, smoothstep(0.66, 0.96, plasma));
                    col = mix(col, vec3(0.35, 0.07, 0.01), spot * 0.65);

                    // Limb fiery corona glow
                    float ndv = clamp(dot(normalize(vWorldNormal), normalize(vViewDir)), 0.0, 1.0);
                    float rim = pow(1.0 - ndv, 2.2);
                    col += vec3(1.0, 0.52, 0.08) * rim * 0.85;
                    col *= (1.08 + uFlareBoost * 0.55);

                    gl_FragColor = vec4(col, 1.0);
                }
            `
        });
    }

    // 2. Additive Volumetric Solar Corona Billboard (Zero square border on #000000 AR!)
    function createCoronaMaterial() {
        return new THREE.ShaderMaterial({
            uniforms: {
                uTime: { value: 0 },
                uFlareBoost: { value: 0 }
            },
            transparent: true,
            depthWrite: false,
            blending: THREE.AdditiveBlending,
            vertexShader: `
                varying vec2 vUv;
                void main() {
                    vUv = uv * 2.0 - 1.0;
                    gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
                }
            `,
            fragmentShader: `
                uniform float uTime;
                uniform float uFlareBoost;
                varying vec2 vUv;
                void main() {
                    float r = length(vUv);
                    if (r >= 1.0) discard;

                    float angle = atan(vUv.y, vUv.x);
                    float rays1 = sin(angle * 8.0 + uTime * 0.6) * 0.5 + 0.5;
                    float rays2 = sin(angle * 13.0 - uTime * 0.9 + 1.4) * 0.5 + 0.5;
                    float streamer = mix(0.78, 1.28, rays1 * 0.6 + rays2 * 0.4);

                    // Smooth radial falloff hitting exact 0.0 at r=0.96 (invisible edge in AR)
                    float edgeFade = smoothstep(0.98, 0.14, r);
                    float coreGlow = exp(-max(0.0, r - 0.22) * 3.4 * (1.0 / (1.0 + uFlareBoost * 0.35)));
                    float outerHalo = exp(-r * 1.95) * 0.52 * streamer;
                    float intensity = (coreGlow * 0.85 + outerHalo) * edgeFade * (1.0 + uFlareBoost * 0.75);

                    vec3 col = mix(vec3(1.0, 0.45, 0.06), vec3(1.0, 0.90, 0.58), clamp(coreGlow * 1.3, 0.0, 1.0));
                    gl_FragColor = vec4(col * intensity, clamp(intensity, 0.0, 1.0));
                }
            `
        });
    }

    // 3. XR Optical Planet Surface Shader
    function createPlanetMaterial(opts) {
        return new THREE.ShaderMaterial({
            uniforms: {
                uMap: { value: opts.map },
                uAuxMap: { value: opts.auxMap || opts.map },
                uHasAux: { value: opts.hasAux ? 1.0 : 0.0 },
                uSunPos: { value: new THREE.Vector3(0, 0, 0) },
                uRimColor: { value: new THREE.Color(opts.rimColor || 0xffe8c8) },
                uRimStrength: { value: opts.rimStrength !== undefined ? opts.rimStrength : 0.42 },
                uNightFill: { value: 0.24 }, // Keeps shadowed side solid 3D in optical AR!
                uFlareWaveDist: { value: -100.0 },
                uTime: { value: 0.0 }
            },
            vertexShader: `
                varying vec2 vUv;
                varying vec3 vWorldPos;
                varying vec3 vWorldNormal;
                void main() {
                    vUv = uv;
                    vec4 wp = modelMatrix * vec4(position, 1.0);
                    vWorldPos = wp.xyz;
                    vWorldNormal = normalize(mat3(modelMatrix) * normal);
                    gl_Position = projectionMatrix * viewMatrix * wp;
                }
            `,
            fragmentShader: `
                uniform sampler2D uMap;
                uniform sampler2D uAuxMap;
                uniform float uHasAux;
                uniform vec3 uSunPos;
                uniform vec3 uRimColor;
                uniform float uRimStrength;
                uniform float uNightFill;
                uniform float uFlareWaveDist;
                uniform float uTime;

                varying vec2 vUv;
                varying vec3 vWorldPos;
                varying vec3 vWorldNormal;

                void main() {
                    vec3 N = normalize(vWorldNormal);
                    vec3 L = normalize(uSunPos - vWorldPos);
                    vec3 V = normalize(cameraPosition - vWorldPos);

                    vec3 albedo = texture2D(uMap, vUv).rgb;
                    float ndl = dot(N, L);

                    // Smooth terminator for natural atmospheric twilight
                    float dayFactor = smoothstep(-0.18, 0.24, ndl);
                    float diffuse = max(ndl, 0.0) * 0.82 + dayFactor * 0.26;

                    // Optical AR night-side fill (prevents dark hemisphere from turning transparent on XREAL)
                    vec3 nightTint = albedo * uNightFill + uRimColor * (uNightFill * 0.18);
                    vec3 litColor = mix(nightTint, albedo * (0.22 + diffuse * 0.95), dayFactor);

                    // Earth special: Ocean specular sun-glint + Night-side golden city lights
                    if (uHasAux > 0.5) {
                        vec4 aux = texture2D(uAuxMap, vUv);
                        float oceanMask = aux.r;
                        float cityMask = aux.g;

                        vec3 H = normalize(L + V);
                        float spec = pow(max(dot(N, H), 0.0), 36.0) * oceanMask * dayFactor;
                        litColor += vec3(1.0, 0.95, 0.85) * spec * 0.52;

                        float nightMask = smoothstep(0.08, -0.26, ndl);
                        litColor += vec3(1.0, 0.76, 0.34) * cityMask * nightMask * 0.92;
                    }

                    // 3D Fresnel Rim Light (crucial depth cue for floating XR spheres!)
                    float fresnel = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 2.8);
                    float sunSideRim = mix(0.42, 1.15, dayFactor);
                    litColor += uRimColor * fresnel * uRimStrength * sunSideRim;

                    // Solar Flare Shockwave Aurora Excitation
                    float distFromSun = length(vWorldPos - uSunPos);
                    float waveHit = exp(-pow((distFromSun - uFlareWaveDist) * 0.85, 2.0));
                    if (waveHit > 0.01) {
                        float aurora = waveHit * (fresnel * 1.4 + pow(abs(N.y), 3.0) * 0.8);
                        litColor += mix(vec3(0.0, 1.0, 0.72), vec3(1.0, 0.72, 0.2), 0.4) * aurora * 0.95;
                    }

                    gl_FragColor = vec4(litColor, 1.0);
                }
            `
        });
    }

    // 4. Planetary Atmosphere Fresnel Halo (BackSide shell)
    function createAtmosphereMaterial(colorHex, intensity) {
        return new THREE.ShaderMaterial({
            uniforms: {
                uColor: { value: new THREE.Color(colorHex) },
                uIntensity: { value: intensity || 0.65 },
                uSunPos: { value: new THREE.Vector3(0, 0, 0) }
            },
            transparent: true,
            side: THREE.BackSide,
            depthWrite: false,
            blending: THREE.AdditiveBlending,
            vertexShader: `
                varying vec3 vWorldNormal;
                varying vec3 vWorldPos;
                void main() {
                    vec4 wp = modelMatrix * vec4(position, 1.0);
                    vWorldPos = wp.xyz;
                    vWorldNormal = normalize(mat3(modelMatrix) * normal);
                    gl_Position = projectionMatrix * viewMatrix * wp;
                }
            `,
            fragmentShader: `
                uniform vec3 uColor;
                uniform float uIntensity;
                uniform vec3 uSunPos;
                varying vec3 vWorldNormal;
                varying vec3 vWorldPos;
                void main() {
                    vec3 N = normalize(vWorldNormal);
                    vec3 V = normalize(cameraPosition - vWorldPos);
                    vec3 L = normalize(uSunPos - vWorldPos);
                    float viewDot = clamp(dot(-N, V), 0.0, 1.0);
                    float halo = pow(1.0 - viewDot, 2.4) * viewDot * 2.4;
                    float sunLit = smoothstep(-0.35, 0.45, dot(-N, L)) * 0.75 + 0.25;
                    float a = clamp(halo * uIntensity * sunLit, 0.0, 1.0);
                    gl_FragColor = vec4(uColor * a, a);
                }
            `
        });
    }

    // 5. Saturn / Uranus Ring Shader with Real-Time Analytical Planet Shadow
    function createRingMaterial(opts) {
        return new THREE.ShaderMaterial({
            uniforms: {
                uInnerRadius: { value: opts.innerRadius },
                uOuterRadius: { value: opts.outerRadius },
                uPlanetPos: { value: new THREE.Vector3() },
                uPlanetRadius: { value: opts.planetRadius },
                uSunPos: { value: new THREE.Vector3(0, 0, 0) },
                uBaseColorA: { value: new THREE.Color(opts.colorA || 0xe8d2a6) },
                uBaseColorB: { value: new THREE.Color(opts.colorB || 0x9c8668) },
                uIsUranus: { value: opts.isUranus ? 1.0 : 0.0 },
                uNightFill: { value: 0.24 }
            },
            transparent: true,
            side: THREE.DoubleSide,
            depthWrite: false,
            vertexShader: `
                varying vec3 vLocalPos;
                varying vec3 vWorldPos;
                void main() {
                    vLocalPos = position;
                    vec4 wp = modelMatrix * vec4(position, 1.0);
                    vWorldPos = wp.xyz;
                    gl_Position = projectionMatrix * viewMatrix * wp;
                }
            `,
            fragmentShader: `
                uniform float uInnerRadius;
                uniform float uOuterRadius;
                uniform vec3 uPlanetPos;
                uniform float uPlanetRadius;
                uniform vec3 uSunPos;
                uniform vec3 uBaseColorA;
                uniform vec3 uBaseColorB;
                uniform float uIsUranus;
                uniform float uNightFill;

                varying vec3 vLocalPos;
                varying vec3 vWorldPos;

                void main() {
                    float r = length(vLocalPos.xy);
                    float t = clamp((r - uInnerRadius) / (uOuterRadius - uInnerRadius), 0.0, 1.0);
                    if (t <= 0.0 || t >= 1.0) discard;

                    float alpha = 0.0;
                    vec3 col = mix(uBaseColorB, uBaseColorA, 0.5);

                    if (uIsUranus > 0.5) {
                        // Delicate narrow epsilon & inner charcoal-cyan ringlets
                        float r1 = exp(-pow((t - 0.86) * 28.0, 2.0)) * 0.72;
                        float r2 = exp(-pow((t - 0.54) * 34.0, 2.0)) * 0.42;
                        float r3 = exp(-pow((t - 0.28) * 24.0, 2.0)) * 0.28;
                        alpha = r1 + r2 + r3;
                        col = mix(vec3(0.45, 0.72, 0.82), vec3(0.78, 0.94, 0.98), t);
                    } else {
                        // Saturn Rings: C Ring, dense B Ring, Cassini Division (~0.60-0.66), A Ring, Encke Gap (~0.88)
                        float fine = sin(t * 175.0) * 0.5 + 0.5;
                        float med = sin(t * 46.0 + 1.1) * 0.5 + 0.5;

                        float cRing = smoothstep(0.02, 0.16, t) * (1.0 - smoothstep(0.18, 0.22, t)) * 0.34;
                        float bRing = smoothstep(0.18, 0.24, t) * (1.0 - smoothstep(0.57, 0.605, t)) * (0.76 + fine * 0.22);
                        float aRing = smoothstep(0.655, 0.685, t) * (1.0 - smoothstep(0.92, 0.97, t)) * (0.58 + fine * 0.16);
                        float enckeDip = 1.0 - exp(-pow((t - 0.865) * 95.0, 2.0)) * 0.82;
                        float fRing = exp(-pow((t - 0.985) * 90.0, 2.0)) * 0.48;

                        alpha = (cRing + bRing + aRing * enckeDip + fRing);
                        col = mix(uBaseColorB, uBaseColorA, clamp(bRing + med * 0.35, 0.0, 1.0));
                    }

                    // Analytical Ray-Sphere Shadow of Planet onto Ring Plane!
                    vec3 toSun = normalize(uSunPos - vWorldPos);
                    vec3 oc = vWorldPos - uPlanetPos;
                    float b = dot(oc, toSun);
                    float c = dot(oc, oc) - uPlanetRadius * uPlanetRadius;
                    float shadow = 1.0;
                    if (b < 0.0) {
                        // Ray towards Sun passes near planet center
                        float perpSq = dot(oc, oc) - b * b;
                        float rSq = uPlanetRadius * uPlanetRadius;
                        shadow = smoothstep(rSq * 0.88, rSq * 1.08, perpSq);
                    }

                    float shadowFloor = max(0.16, uNightFill * 0.85);
                    vec3 finalCol = col * mix(shadowFloor, 1.08, shadow);
                    gl_FragColor = vec4(finalCol, clamp(alpha, 0.0, 0.95));
                }
            `
        });
    }

    // 6. Holographic Floating Orb Containment Sphere Shader (6DoF 悬浮球能量壳)
    function createOrbShellMaterial() {
        return new THREE.ShaderMaterial({
            uniforms: {
                uTime: { value: 0 },
                uCompactFactor: { value: 0 }, // 0 = expanded room view, 1 = compact floating orb
                uOpacity: { value: 1.0 }
            },
            transparent: true,
            side: THREE.DoubleSide,
            depthWrite: false,
            blending: THREE.AdditiveBlending,
            vertexShader: `
                varying vec3 vLocalDir;
                varying vec3 vWorldNormal;
                varying vec3 vWorldPos;
                void main() {
                    vLocalDir = normalize(position);
                    vec4 wp = modelMatrix * vec4(position, 1.0);
                    vWorldPos = wp.xyz;
                    vWorldNormal = normalize(mat3(modelMatrix) * normal);
                    gl_Position = projectionMatrix * viewMatrix * wp;
                }
            `,
            fragmentShader: `
                uniform float uTime;
                uniform float uCompactFactor;
                uniform float uOpacity;
                varying vec3 vLocalDir;
                varying vec3 vWorldNormal;
                varying vec3 vWorldPos;

                void main() {
                    if (uOpacity <= 0.01) discard;
                    vec3 N = normalize(vWorldNormal);
                    vec3 V = normalize(cameraPosition - vWorldPos);
                    float ndv = abs(dot(N, V));

                    // Pure grazing-angle Fresnel shell so center stays 100% crystal clear in AR!
                    float rim = pow(1.0 - ndv, mix(3.2, 2.1, uCompactFactor));
                    float crispEdge = smoothstep(0.26, 0.02, ndv) * 0.45;

                    // Subtle latitude / longitude holographic geodesic lines
                    float lat = asin(clamp(vLocalDir.y, -1.0, 1.0));
                    float lon = atan(vLocalDir.z, vLocalDir.x);
                    float latGrid = pow(abs(cos(lat * 6.0)), 36.0);
                    float lonGrid = pow(abs(cos(lon * 6.0 + uTime * 0.08)), 36.0);
                    float grid = clamp(latGrid + lonGrid, 0.0, 1.0) * pow(1.0 - ndv, 1.25);

                    // Animated energy pulse ring sweeping pole-to-pole
                    float sweepPos = sin(uTime * 0.75) * 0.95;
                    float sweep = exp(-pow((vLocalDir.y - sweepPos) * 9.0, 2.0)) * (1.0 - ndv * 0.65);

                    float alpha = (rim * mix(0.28, 0.48, uCompactFactor) + crispEdge * 0.5) * uOpacity;
                    vec3 warmSilver = vec3(0.92, 0.86, 0.76);
                    vec3 gold = vec3(1.0, 0.80, 0.36);
                    vec3 col = mix(warmSilver, gold, clamp(sweep * 0.65 + uCompactFactor * 0.28, 0.0, 1.0));

                    gl_FragColor = vec4(col * alpha * 1.2, clamp(alpha, 0.0, 0.75));
                }
            `
        });
    }

    return {
        createSunMaterial,
        createCoronaMaterial,
        createPlanetMaterial,
        createAtmosphereMaterial,
        createRingMaterial,
        createOrbShellMaterial
    };
})();
