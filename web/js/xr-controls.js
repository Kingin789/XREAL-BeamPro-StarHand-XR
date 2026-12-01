/**
 * XREAL Solar Orb XR — Spatial Gesture (Click + Drag) & Mouse Debug Controller
 * Specifically engineered for:
 * 1. XREAL Hand-Tracking Raycast (ONLY single-point Click + single-point Drag, jitter-tolerant)
 * 2. Desktop Mouse Debugging (Left-drag, Right-drag pan, Wheel zoom, Shift+Drag zoom, Hover reticle)
 * 3. Direct Phone Touchscreen (1-finger gesture modes + optional 2-finger pinch)
 */
window.SolarXR = window.SolarXR || {};

window.SolarXR.Controls = (function () {

    const PINCH_CLICK_SLOP_PX = 18; // Hand-tracking natural tremor tolerance
    const PINCH_CLICK_MAX_MS = 450;

    function create(opts) {
        const {
            canvas,
            camera,
            solarSystem,
            onFocusBody,
            onHoverBody,
            onDistanceChange,
            onExpandOrbRequest,
            isSbsActive
        } = opts;

        // Spherical Orbit State around active target (Sun or Focused Planet)
        const camState = {
            theta: 0.65,              // Horizontal azimuth (rad)
            phi: 1.08,                // Polar angle from +Y (rad), ~62 deg nice 3D tilt
            targetTheta: 0.65,
            targetPhi: 1.08,
            velTheta: 0,
            velPhi: 0,

            distance: 104.0,          // Current camera distance (100% unclipped Floating Orb for AR!)
            targetDistance: 104.0,
            minDistance: 2.2,
            maxDistance: 175.0,
            baseRefDistance: 104.0,   // Reference distance for "1.0x" readout

            focusedIndex: -1,         // -1 = Panoramic Solar System, 0..9 = Locked to body
            lookAtPos: new THREE.Vector3(0, 0, 0),
            panOffset: new THREE.Vector3(0, 0, 0),
            targetPanOffset: new THREE.Vector3(0, 0, 0),

            dragMode: 'rotate'        // 'rotate' | 'dolly' | 'pan'
        };

        // Active Pointers Tracking
        const activePointers = new Map();
        let primaryDown = null;
        let pinchStartDist = 0;
        let pinchStartCamDist = 56.0;
        let pinchLastAngle = 0;
        let pinchLastMidX = 0;
        let pinchLastMidY = 0;
        let lastTapTime = 0;

        const projVec = new THREE.Vector3();
        const camRight = new THREE.Vector3();
        const camUp = new THREE.Vector3();
        const camForward = new THREE.Vector3();

        function clampPhi(p) {
            return Math.max(0.12, Math.min(Math.PI - 0.12, p));
        }

        function clampDist(d) {
            return Math.max(camState.minDistance, Math.min(camState.maxDistance, d));
        }

        // Convert normalized [0..1] slider position (0 = top/closest, 1 = bottom/farthest) <-> distance
        function distanceToSliderT(dist) {
            const d = clampDist(dist);
            return Math.log(d / camState.minDistance) / Math.log(camState.maxDistance / camState.minDistance);
        }

        function sliderTToDistance(t) {
            const ct = Math.max(0, Math.min(1, t));
            return camState.minDistance * Math.pow(camState.maxDistance / camState.minDistance, ct);
        }

        function zoomByFactor(factor, notifyToast) {
            camState.targetDistance = clampDist(camState.targetDistance * factor);
            if (onDistanceChange) {
                onDistanceChange(camState.targetDistance / camState.baseRefDistance, !!notifyToast);
            }
        }

        function setNormalizedZoomT(t, notifyToast) {
            camState.targetDistance = sliderTToDistance(t);
            if (onDistanceChange) {
                onDistanceChange(camState.targetDistance / camState.baseRefDistance, !!notifyToast);
            }
        }

        // Focus onto a specific planet (0..9) or panoramic overview (-1)
        function focusBody(index, macroClose) {
            camState.focusedIndex = index;
            if (index < 0 || index >= solarSystem.bodies.length) {
                camState.focusedIndex = -1;
                camState.minDistance = solarSystem.state.orbCollapsed ? 8.0 : 9.5;
                camState.maxDistance = 175.0;
                camState.baseRefDistance = solarSystem.state.orbCollapsed ? 34.0 : 104.0;
                camState.targetDistance = camState.baseRefDistance;
                camState.targetPhi = 1.08;
            } else {
                const b = solarSystem.bodies[index];
                const r = b.meta.radius * (solarSystem.state.orbCollapsed ? 0.24 : 1.0);
                const ringFactor = b.meta.ring ? 2.45 : 1.0;
                camState.minDistance = Math.max(0.85, r * 1.65);
                camState.maxDistance = 145.0;
                const ideal = Math.max(2.6, r * (macroClose ? 2.55 : 4.2) * (ringFactor > 1 ? 1.45 : 1.0));
                camState.baseRefDistance = ideal;
                camState.targetDistance = ideal;
                if (b.meta.ring && !macroClose) {
                    camState.targetPhi = 1.16; // Showcase Saturn/Uranus rings nicely
                }
            }
            if (onFocusBody) onFocusBody(camState.focusedIndex);
            if (onDistanceChange) onDistanceChange(camState.targetDistance / camState.baseRefDistance, false);
        }

        function resetView() {
            camState.targetPanOffset.set(0, 0, 0);
            camState.targetTheta = 0.65;
            camState.targetPhi = 1.08;
            focusBody(-1, false);
        }

        // Screen-space + 3D depth-aware Magnetic Planet Picker (works in both Mono & SBS Stereo!)
        function pickPlanetAt(clientX, clientY) {
            const rect = canvas.getBoundingClientRect();
            if (rect.width <= 0 || rect.height <= 0) return -1;

            let localX = clientX - rect.left;
            const localY = clientY - rect.top;
            let vpWidth = rect.width;

            // If SBS Stereo is active, map pointer inside either left half or right half viewport
            if (isSbsActive && isSbsActive()) {
                vpWidth = rect.width * 0.5;
                if (localX >= vpWidth) localX -= vpWidth;
            }

            // If Compact Floating Orb mode is active, check hit on the central orb shell first
            const scaleFactor = solarSystem.solarGroup.scale.x;
            if (solarSystem.state.orbCollapsed) {
                projVec.copy(solarSystem.bodies[0].worldPos).project(camera);
                if (projVec.z < 1.0) {
                    const sx = (projVec.x * 0.5 + 0.5) * vpWidth;
                    const sy = (-projVec.y * 0.5 + 0.5) * rect.height;
                    const orbScreenRad = Math.max(68, (13.0 / Math.max(4.0, camState.distance)) * rect.height * 0.85);
                    const dx = localX - sx;
                    const dy = localY - sy;
                    if (dx * dx + dy * dy <= orbScreenRad * orbScreenRad) {
                        return -2; // Special code: Expand Compact Floating Orb!
                    }
                }
            }

            let bestIdx = -1;
            let bestScore = Infinity;
            const fovScale = (rect.height * 0.5) / Math.tan(THREE.MathUtils.degToRad(camera.fov * 0.5));

            for (let i = 0; i < solarSystem.bodies.length; i++) {
                const b = solarSystem.bodies[i];
                const wp = b.worldPos;
                projVec.copy(wp).project(camera);
                if (projVec.z <= 0.0 || projVec.z >= 1.0) continue; // Behind camera

                const sx = (projVec.x * 0.5 + 0.5) * vpWidth;
                const sy = (-projVec.y * 0.5 + 0.5) * rect.height;

                const camDist = camera.position.distanceTo(wp);
                const worldRad = b.meta.radius * scaleFactor * (b.meta.ring ? 1.5 : 1.15);
                const projectedPx = (worldRad / Math.max(0.5, camDist)) * fovScale;
                // Generous minimum 28px magnetic XR hit radius for easy hand-pinch targeting!
                const hitRadiusPx = Math.max(28, Math.min(130, projectedPx * 1.25));

                const dx = localX - sx;
                const dy = localY - sy;
                const dPx = Math.sqrt(dx * dx + dy * dy);

                if (dPx <= hitRadiusPx) {
                    // Normalized center accuracy weighted slightly by camera depth
                    const score = (dPx / hitRadiusPx) + camDist * 0.0015;
                    if (score < bestScore) {
                        bestScore = score;
                        bestIdx = i;
                    }
                }
            }

            return bestIdx;
        }

        function applyPanDelta(dxPx, dyPx) {
            camera.getWorldDirection(camForward);
            camRight.crossVectors(camForward, camera.up).normalize();
            camUp.crossVectors(camRight, camForward).normalize();

            const panScale = camState.distance * 0.0016;
            camState.targetPanOffset.addScaledVector(camRight, dxPx * panScale);
            camState.targetPanOffset.addScaledVector(camUp, -dyPx * panScale);
            // Keep within reasonable room bounds
            camState.targetPanOffset.clampLength(0, 48.0);
        }

        // Pointer Events on WebGL Canvas
        canvas.addEventListener('contextmenu', (e) => e.preventDefault());

        canvas.addEventListener('pointerdown', (e) => {
            canvas.setPointerCapture(e.pointerId);
            activePointers.set(e.pointerId, { x: e.clientX, y: e.clientY });

            if (activePointers.size === 1) {
                let effectiveMode = camState.dragMode;
                if (e.button === 2 || e.button === 1) {
                    effectiveMode = 'pan';
                } else if (e.shiftKey) {
                    effectiveMode = 'dolly';
                }

                primaryDown = {
                    id: e.pointerId,
                    startX: e.clientX,
                    startY: e.clientY,
                    lastX: e.clientX,
                    lastY: e.clientY,
                    downTime: performance.now(),
                    movedBeyondSlop: false,
                    mode: effectiveMode
                };
                camState.velTheta = 0;
                camState.velPhi = 0;
            } else if (activePointers.size === 2) {
                // 2-finger pinch + twist + pan when touching phone screen directly
                const pts = Array.from(activePointers.values());
                pinchStartDist = Math.hypot(pts[0].x - pts[1].x, pts[0].y - pts[1].y);
                pinchStartCamDist = camState.targetDistance;
                pinchLastAngle = Math.atan2(pts[1].y - pts[0].y, pts[1].x - pts[0].x);
                pinchLastMidX = (pts[0].x + pts[1].x) * 0.5;
                pinchLastMidY = (pts[0].y + pts[1].y) * 0.5;
                if (primaryDown) primaryDown.movedBeyondSlop = true;
            }
        });

        canvas.addEventListener('pointermove', (e) => {
            if (!activePointers.has(e.pointerId)) {
                // Hover reticle feedback for Mouse & AR Raycast hover!
                if (onHoverBody) {
                    const hovered = pickPlanetAt(e.clientX, e.clientY);
                    onHoverBody(hovered >= 0 ? hovered : -1);
                }
                return;
            }

            activePointers.set(e.pointerId, { x: e.clientX, y: e.clientY });

            if (activePointers.size === 2 && pinchStartDist > 10) {
                const pts = Array.from(activePointers.values());
                const curDist = Math.hypot(pts[0].x - pts[1].x, pts[0].y - pts[1].y);
                const curAngle = Math.atan2(pts[1].y - pts[0].y, pts[1].x - pts[0].x);
                const midX = (pts[0].x + pts[1].x) * 0.5;
                const midY = (pts[0].y + pts[1].y) * 0.5;

                let dAngle = curAngle - pinchLastAngle;
                while (dAngle > Math.PI) dAngle -= Math.PI * 2;
                while (dAngle < -Math.PI) dAngle += Math.PI * 2;
                pinchLastAngle = curAngle;

                const dMidX = midX - pinchLastMidX;
                const dMidY = midY - pinchLastMidY;
                pinchLastMidX = midX;
                pinchLastMidY = midY;

                // Two-finger twist rotates azimuth + two-finger drag pans
                camState.targetTheta -= dAngle * 1.15;
                applyPanDelta(dMidX * 0.85, dMidY * 0.85);

                if (curDist > 8) {
                    const ratio = pinchStartDist / curDist;
                    camState.targetDistance = clampDist(pinchStartCamDist * ratio);
                    if (onDistanceChange) {
                        onDistanceChange(camState.targetDistance / camState.baseRefDistance, true);
                    }
                }
                return;
            }

            if (primaryDown && primaryDown.id === e.pointerId) {
                const totalMove = Math.hypot(e.clientX - primaryDown.startX, e.clientY - primaryDown.startY);
                if (totalMove > PINCH_CLICK_SLOP_PX) {
                    primaryDown.movedBeyondSlop = true;
                }

                const dx = e.clientX - primaryDown.lastX;
                const dy = e.clientY - primaryDown.lastY;
                primaryDown.lastX = e.clientX;
                primaryDown.lastY = e.clientY;

                // Only start dragging smoothly once minor jitter threshold is exceeded or slightly scaled
                const dragWeight = primaryDown.movedBeyondSlop ? 1.0 : 0.25;

                if (primaryDown.mode === 'rotate') {
                    const rotSpeed = 0.0052 * dragWeight;
                    camState.targetTheta -= dx * rotSpeed;
                    camState.targetPhi = clampPhi(camState.targetPhi - dy * rotSpeed);
                    camState.velTheta = -dx * rotSpeed * 0.45;
                    camState.velPhi = -dy * rotSpeed * 0.45;
                } else if (primaryDown.mode === 'dolly') {
                    // Single-Hand Pull Closer / Push Away!
                    // Dragging DOWN (+dy) or RIGHT (+dx) = Pull Closer towards user!
                    // Dragging UP (-dy) or LEFT (-dx) = Push Away into space!
                    const deltaPull = (dy + dx * 0.45) * dragWeight;
                    const factor = Math.exp(-deltaPull * 0.0068);
                    zoomByFactor(factor, primaryDown.movedBeyondSlop);
                } else if (primaryDown.mode === 'pan') {
                    applyPanDelta(dx * dragWeight, dy * dragWeight);
                }
            }
        });

        function handlePointerEnd(e) {
            activePointers.delete(e.pointerId);
            if (primaryDown && primaryDown.id === e.pointerId) {
                const elapsed = performance.now() - primaryDown.downTime;
                if (!primaryDown.movedBeyondSlop && elapsed < PINCH_CLICK_MAX_MS && e.button !== 2) {
                    const now = performance.now();
                    const isDoubleTap = (now - lastTapTime) < 340;
                    lastTapTime = now;

                    const picked = pickPlanetAt(e.clientX, e.clientY);
                    if (picked === -2) {
                        if (onExpandOrbRequest) onExpandOrbRequest();
                    } else if (picked >= 0) {
                        focusBody(picked, isDoubleTap || camState.focusedIndex === picked);
                    } else if (isDoubleTap) {
                        resetView();
                    }
                }
                primaryDown = null;
            }
        }

        canvas.addEventListener('pointerup', handlePointerEnd);
        canvas.addEventListener('pointercancel', handlePointerEnd);

        // Mouse Wheel Zoom (for super fast PC debugging!)
        canvas.addEventListener('wheel', (e) => {
            e.preventDefault();
            const factor = Math.exp(e.deltaY * 0.0012);
            zoomByFactor(factor, true);
        }, { passive: false });

        function setDragMode(mode) {
            camState.dragMode = mode;
            canvas.classList.remove('mode-dolly', 'mode-pan');
            if (mode === 'dolly') canvas.classList.add('mode-dolly');
            if (mode === 'pan') canvas.classList.add('mode-pan');
        }

        function update(dt) {
            const clampedDt = Math.min(dt, 0.05);
            const smooth = 1.0 - Math.exp(-clampedDt * 12.0);

            // Apply subtle rotational inertia when released
            if (!primaryDown && (Math.abs(camState.velTheta) > 0.00005 || Math.abs(camState.velPhi) > 0.00005)) {
                camState.targetTheta += camState.velTheta;
                camState.targetPhi = clampPhi(camState.targetPhi + camState.velPhi);
                const decay = Math.pow(0.88, clampedDt * 60.0);
                camState.velTheta *= decay;
                camState.velPhi *= decay;
            }

            camState.theta += (camState.targetTheta - camState.theta) * smooth;
            camState.phi += (camState.targetPhi - camState.phi) * smooth;
            camState.distance += (camState.targetDistance - camState.distance) * smooth;
            camState.panOffset.lerp(camState.targetPanOffset, smooth);

            // Apply spatial pan offset to Solar Orb root group
            solarSystem.rootGroup.position.copy(camState.panOffset);
            solarSystem.rootGroup.updateMatrixWorld(true);

            // Determine 3D target point (Sun center or Focused Planet live position)
            let desiredTarget = solarSystem.bodies[0].worldPos;
            if (camState.focusedIndex >= 0 && camState.focusedIndex < solarSystem.bodies.length) {
                desiredTarget = solarSystem.bodies[camState.focusedIndex].worldPos;
            }
            camState.lookAtPos.lerp(desiredTarget, 1.0 - Math.exp(-clampedDt * 14.0));

            // Spherical -> Cartesian camera placement
            const sinPhi = Math.sin(camState.phi);
            const cx = camState.lookAtPos.x + camState.distance * sinPhi * Math.sin(camState.theta);
            const cy = camState.lookAtPos.y + camState.distance * Math.cos(camState.phi);
            const cz = camState.lookAtPos.z + camState.distance * sinPhi * Math.cos(camState.theta);

            camera.position.set(cx, cy, cz);
            camera.lookAt(camState.lookAtPos);
        }

        function rotateDelta(dxPx, dyPx) {
            const rotSpeed = 0.0055;
            camState.targetTheta -= dxPx * rotSpeed;
            camState.targetPhi = clampPhi(camState.targetPhi - dyPx * rotSpeed);
            camState.velTheta = -dxPx * rotSpeed * 0.45;
            camState.velPhi = -dyPx * rotSpeed * 0.45;
        }

        return {
            state: camState,
            focusBody,
            resetView,
            setDragMode,
            zoomByFactor,
            setNormalizedZoomT,
            distanceToSliderT,
            rotateDelta,
            panDelta: applyPanDelta,
            update
        };
    }

    return {
        create
    };
})();
