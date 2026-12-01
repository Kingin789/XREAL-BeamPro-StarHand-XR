// ============================================================================
// StarHand Universe XR v4.0 — Native OpenGL ES 3.0 + XREAL NRSDK 2.2 Engine
// Package: com.xreal.starhandxr (100% isolated & coexists with com.xreal.solarorb)
// Full 10-Gesture 21-Joint Bare-Hand Spatial Control + Gravity Comet Sandbox
// ============================================================================

#include <jni.h>
#include <android/log.h>
#include <android/bitmap.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#ifndef GL_TEXTURE_EXTERNAL_OES
#define GL_TEXTURE_EXTERNAL_OES 0x8D65
#endif
#include "earth_launch_telemetry.h"
#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <limits.h>
#include <link.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <algorithm>
#include <atomic>
#include <string>
#include <vector>

#define LOG_TAG "StarHandXR"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

// ============================================================================
// 1. Math & Matrix Utilities (OpenGL Right-Handed Column-Major: +X Right, +Y Up, -Z Forward)
// ============================================================================
struct Vec3 {
    float x, y, z;
};

struct Quat {
    float x, y, z, w;
};

struct NRMat4f {
    float m[16];
};

struct NRFov4f {
    float left_tan;
    float right_tan;
    float top_tan;
    float bottom_tan;
};

static inline float clampf(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline float smoothstepf(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static uint64_t now_monotonic_ns();

static inline Vec3 v3(float x, float y, float z) { return {x, y, z}; }
static inline Vec3 v3_add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline Vec3 v3_sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline Vec3 v3_scale(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline float v3_dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vec3 v3_cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
static inline float v3_len(Vec3 a) { return sqrtf(v3_dot(a, a)); }
static inline float v3_dist(Vec3 a, Vec3 b) { return v3_len(v3_sub(a, b)); }
static inline Vec3 v3_norm(Vec3 a) {
    float l = v3_len(a);
    return (l > 1e-6f) ? v3_scale(a, 1.0f / l) : v3(0.0f, 1.0f, 0.0f);
}
static inline Vec3 v3_lerp(Vec3 a, Vec3 b, float t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

static inline Quat quat_identity() { return {0.0f, 0.0f, 0.0f, 1.0f}; }

static inline Quat quat_norm(Quat q) {
    float l = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return (l > 1e-6f) ? Quat{q.x / l, q.y / l, q.z / l, q.w / l} : quat_identity();
}

static inline Quat quat_mul(Quat a, Quat b) {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z
    };
}

static inline Quat quat_from_axis_angle(Vec3 axis, float rad) {
    float al = v3_len(axis);
    if (al < 1e-6f) return quat_identity();
    float h = rad * 0.5f;
    float s = sinf(h) / al;
    return {axis.x * s, axis.y * s, axis.z * s, cosf(h)};
}

static inline void quat_to_mat4(float* m, Quat q) {
    q = quat_norm(q);
    float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    m[0] = 1.0f - 2.0f * (yy + zz); m[4] = 2.0f * (xy - wz);        m[8]  = 2.0f * (xz + wy);        m[12] = 0.0f;
    m[1] = 2.0f * (xy + wz);        m[5] = 1.0f - 2.0f * (xx + zz); m[9]  = 2.0f * (yz - wx);        m[13] = 0.0f;
    m[2] = 2.0f * (xz - wy);        m[6] = 2.0f * (yz + wx);        m[10] = 1.0f - 2.0f * (xx + yy); m[14] = 0.0f;
    m[3] = 0.0f;                    m[7] = 0.0f;                    m[11] = 0.0f;                    m[15] = 1.0f;
}

static void mat4_identity(float* m) {
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void mat4_mul(float* out, const float* a, const float* b) {
    float r[16];
    for (int c = 0; c < 4; ++c) {
        for (int row = 0; row < 4; ++row) {
            r[c * 4 + row] =
                a[0 * 4 + row] * b[c * 4 + 0] +
                a[1 * 4 + row] * b[c * 4 + 1] +
                a[2 * 4 + row] * b[c * 4 + 2] +
                a[3 * 4 + row] * b[c * 4 + 3];
        }
    }
    memcpy(out, r, 16 * sizeof(float));
}

static void mat4_translate(float* m, float tx, float ty, float tz) {
    mat4_identity(m);
    m[12] = tx; m[13] = ty; m[14] = tz;
}

static void mat4_scale(float* m, float sx, float sy, float sz) {
    mat4_identity(m);
    m[0] = sx; m[5] = sy; m[10] = sz;
}

static void mat4_rotate_y(float* m, float rad) {
    mat4_identity(m);
    float c = cosf(rad), s = sinf(rad);
    m[0] = c;  m[8] = s;
    m[2] = -s; m[10] = c;
}

static void mat4_rotate_x(float* m, float rad) {
    mat4_identity(m);
    float c = cosf(rad), s = sinf(rad);
    m[5] = c;  m[9] = -s;
    m[6] = s;  m[10] = c;
}

static void mat4_rotate_z(float* m, float rad) {
    mat4_identity(m);
    float c = cosf(rad), s = sinf(rad);
    m[0] = c; m[4] = -s;
    m[1] = s; m[5] = c;
}

static void mat4_invert_rigid(float* out, const float* m) {
    float r[16];
    r[0] = m[0]; r[1] = m[4]; r[2]  = m[8];  r[3]  = 0.0f;
    r[4] = m[1]; r[5] = m[5]; r[6]  = m[9];  r[7]  = 0.0f;
    r[8] = m[2]; r[9] = m[6]; r[10] = m[10]; r[11] = 0.0f;
    float tx = m[12], ty = m[13], tz = m[14];
    r[12] = -(r[0] * tx + r[4] * ty + r[8]  * tz);
    r[13] = -(r[1] * tx + r[5] * ty + r[9]  * tz);
    r[14] = -(r[2] * tx + r[6] * ty + r[10] * tz);
    r[15] = 1.0f;
    memcpy(out, r, 16 * sizeof(float));
}

static void mat4_frustum_fov(float* m, float left_tan, float right_tan, float top_tan, float bottom_tan, float znear, float zfar) {
    float l = -fabsf(left_tan) * znear;
    float r =  fabsf(right_tan) * znear;
    float t =  fabsf(top_tan) * znear;
    float b = -fabsf(bottom_tan) * znear;
    if (r - l < 1e-5f || t - b < 1e-5f) {
        float th = tanf(23.5f * 3.14159265f / 180.0f);
        float tv = th * (1080.0f / 1920.0f);
        l = -th * znear; r = th * znear;
        t =  tv * znear; b = -tv * znear;
    }
    memset(m, 0, 16 * sizeof(float));
    m[0]  = (2.0f * znear) / (r - l);
    m[5]  = (2.0f * znear) / (t - b);
    m[8]  = (r + l) / (r - l);
    m[9]  = (t + b) / (t - b);
    m[10] = -(zfar + znear) / (zfar - znear);
    m[11] = -1.0f;
    m[14] = -(2.0f * zfar * znear) / (zfar - znear);
}

static void mat4_ortho_solar_shadow(float* out_vp, Vec3 center, Vec3 sun_dir,
                                    float half_extent, float sun_dist, float znear, float zfar) {
    Vec3 z_axis = v3_norm(sun_dir);
    Vec3 up_ref = (fabsf(z_axis.y) < 0.92f) ? v3(0.0f, 1.0f, 0.0f) : v3(1.0f, 0.0f, 0.0f);
    Vec3 x_axis = v3_norm(v3_cross(up_ref, z_axis));
    Vec3 y_axis = v3_cross(z_axis, x_axis);
    Vec3 light_eye = v3_add(center, v3_scale(z_axis, sun_dist));

    float V[16];
    V[0] = x_axis.x; V[4] = x_axis.y; V[8]  = x_axis.z; V[12] = -v3_dot(x_axis, light_eye);
    V[1] = y_axis.x; V[5] = y_axis.y; V[9]  = y_axis.z; V[13] = -v3_dot(y_axis, light_eye);
    V[2] = z_axis.x; V[6] = z_axis.y; V[10] = z_axis.z; V[14] = -v3_dot(z_axis, light_eye);
    V[3] = 0.0f;     V[7] = 0.0f;     V[11] = 0.0f;     V[15] = 1.0f;

    float P[16];
    memset(P, 0, sizeof(P));
    P[0]  = 1.0f / half_extent;
    P[5]  = 1.0f / half_extent;
    P[10] = -2.0f / (zfar - znear);
    P[14] = -(zfar + znear) / (zfar - znear);
    P[15] = 1.0f;

    mat4_mul(out_vp, P, V);
}

static Vec3 mat4_transform_point(const float* m, Vec3 p) {
    return {
        m[0] * p.x + m[4] * p.y + m[8]  * p.z + m[12],
        m[1] * p.x + m[5] * p.y + m[9]  * p.z + m[13],
        m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]
    };
}

static Vec3 mat4_transform_dir(const float* m, Vec3 d) {
    return {
        m[0] * d.x + m[4] * d.y + m[8]  * d.z,
        m[1] * d.x + m[5] * d.y + m[9]  * d.z,
        m[2] * d.x + m[6] * d.y + m[10] * d.z
    };
}

// Ray-sphere closest hit distance (> 0 if hit, -1 if miss)
static float intersect_ray_sphere(Vec3 ro, Vec3 rd, Vec3 center, float radius) {
    Vec3 oc = v3_sub(ro, center);
    float b = v3_dot(oc, rd);
    float c = v3_dot(oc, oc) - radius * radius;
    float disc = b * b - c;
    if (disc < 0.0f) return -1.0f;
    float s = sqrtf(disc);
    float t0 = -b - s;
    if (t0 > 0.02f) return t0;
    float t1 = -b + s;
    return (t1 > 0.02f) ? t1 : -1.0f;
}

// ============================================================================
// 2. Dynamic NRSDK 2.2 C API Function Pointers
// ============================================================================
typedef int (*PFN_NRAPICreate)(jobject, uint64_t*);
typedef int (*PFN_NRAPIInitSetChannelIdentifier)(uint64_t, const char*);
typedef int (*PFN_NRAPIInitSetNetworkType)(uint64_t, int);
typedef int (*PFN_NRAPIStart)(uint64_t);
typedef int (*PFN_NRAPIStop)(uint64_t);
typedef int (*PFN_NRAPIDestroy)(uint64_t);

typedef int (*PFN_NRHMDCreate)(uint64_t*);
typedef int (*PFN_NRHMDStart)(uint64_t);
typedef int (*PFN_NRHMDGetComponentFov)(uint64_t, int, NRFov4f*);
typedef int (*PFN_NRHMDGetComponentPoseFromHead)(uint64_t, int, NRMat4f*);
typedef int (*PFN_NRHMDStop)(uint64_t);
typedef int (*PFN_NRHMDDestroy)(uint64_t);

typedef int (*PFN_NRPerceptionGroupCreate)(uint64_t*);
typedef int (*PFN_NRPerceptionGroupGetCount)(uint64_t, int*);
typedef bool (*PFN_NRPerceptionGroupCheckPerceptionType)(uint64_t, int, int);
typedef int (*PFN_NRPerceptionGroupGetDescription)(uint64_t, int, const char**, uint32_t*);
typedef int (*PFN_NRPerceptionGroupGetSupportedFeatures)(uint64_t, int, uint64_t*);
typedef int (*PFN_NRPerceptionGroupGetPerceptionId)(uint64_t, int, int*);
typedef int (*PFN_NRPerceptionGroupDestroy)(uint64_t);

typedef int (*PFN_NRPerceptionCreate)(int, uint64_t*);
typedef int (*PFN_NRConfigCreate)(uint64_t, uint64_t*);
typedef int (*PFN_NRConfigSetHandTrackingEnabled)(uint64_t, uint64_t, bool);
typedef int (*PFN_NRConfigDestroy)(uint64_t, uint64_t);
typedef int (*PFN_NRPerceptionStart)(uint64_t);
typedef int (*PFN_NRPerceptionGetHMDTimeNanos)(uint64_t, uint64_t*);
typedef int (*PFN_NRPerceptionStop)(uint64_t);
typedef int (*PFN_NRPerceptionDestroy)(uint64_t);

typedef int (*PFN_NRHeadTrackingCreate)(uint64_t, uint64_t*);
typedef int (*PFN_NRHeadTrackingAcquireHeadPose)(uint64_t, uint64_t, uint64_t, uint64_t*);
typedef int (*PFN_NRHeadPoseGetPose)(uint64_t, uint64_t, NRMat4f*);
typedef int (*PFN_NRHeadPoseDestroy)(uint64_t, uint64_t);
typedef int (*PFN_NRHeadTrackingDestroy)(uint64_t, uint64_t);

typedef int (*PFN_NRHandTrackingDataAcquire)(uint64_t, uint64_t, uint64_t*);
typedef int (*PFN_NRHandTrackingDataGetHandsCount)(uint64_t, uint32_t*);
typedef int (*PFN_NRHandStateCreate)(uint64_t, uint32_t, uint64_t*);
typedef int (*PFN_NRHandStateIsTracked)(uint64_t, bool*);
typedef int (*PFN_NRHandStateGetHandType)(uint64_t, int*);
typedef int (*PFN_NRHandStateGetGestureType)(uint64_t, int*);
typedef int (*PFN_NRHandStateGetHandJointCount)(uint64_t, uint32_t*);
typedef int (*PFN_NRHandJointCreate)(uint64_t, uint32_t, uint64_t*);
typedef int (*PFN_NRHandJointGetType)(uint64_t, int*);
typedef int (*PFN_NRHandJointGetPose)(uint64_t, NRMat4f*);
typedef int (*PFN_NRHandJointDestroy)(uint64_t);
typedef int (*PFN_NRHandStateDestroy)(uint64_t);
typedef int (*PFN_NRHandTrackingDataDestroy)(uint64_t);

typedef int (*PFN_NRHandTrackingStop)(uint64_t);
typedef int (*PFN_NRGlassDisconnect)(uint64_t);
typedef int (*PFN_NRGetProcAddr)(const char* proc_name, void** out_proc_addr);
typedef void* (*PFN_android_dlopen_ext)(const char* filename, int flags, const void* extinfo);

struct NRSDKApi {
    void* handle = nullptr;
    bool loaded = false;
    bool session_active = false;
    bool perception_active = false;
    bool hand_tracking_enabled = false;
    bool hmd_calibrated = false;

    uint64_t api_h = 0;
    uint64_t hmd_h = 0;
    uint64_t perc_group_h = 0;
    uint64_t perc_h = 0;
    uint64_t cfg_h = 0;
    uint64_t head_h = 0;

    PFN_NRAPICreate NRAPICreate = nullptr;
    PFN_NRAPIInitSetChannelIdentifier NRAPIInitSetChannelIdentifier = nullptr;
    PFN_NRAPIInitSetNetworkType NRAPIInitSetNetworkType = nullptr;
    PFN_NRAPIStart NRAPIStart = nullptr;
    PFN_NRAPIStop NRAPIStop = nullptr;
    PFN_NRAPIDestroy NRAPIDestroy = nullptr;

    PFN_NRHMDCreate NRHMDCreate = nullptr;
    PFN_NRHMDStart NRHMDStart = nullptr;
    PFN_NRHMDGetComponentFov NRHMDGetComponentFov = nullptr;
    PFN_NRHMDGetComponentPoseFromHead NRHMDGetComponentPoseFromHead = nullptr;
    PFN_NRHMDStop NRHMDStop = nullptr;
    PFN_NRHMDDestroy NRHMDDestroy = nullptr;

    PFN_NRPerceptionGroupCreate NRPerceptionGroupCreate = nullptr;
    PFN_NRPerceptionGroupGetCount NRPerceptionGroupGetCount = nullptr;
    PFN_NRPerceptionGroupCheckPerceptionType NRPerceptionGroupCheckPerceptionType = nullptr;
    PFN_NRPerceptionGroupGetDescription NRPerceptionGroupGetDescription = nullptr;
    PFN_NRPerceptionGroupGetSupportedFeatures NRPerceptionGroupGetSupportedFeatures = nullptr;
    PFN_NRPerceptionGroupGetPerceptionId NRPerceptionGroupGetPerceptionId = nullptr;
    PFN_NRPerceptionGroupDestroy NRPerceptionGroupDestroy = nullptr;

    PFN_NRPerceptionCreate NRPerceptionCreate = nullptr;
    PFN_NRConfigCreate NRConfigCreate = nullptr;
    PFN_NRConfigSetHandTrackingEnabled NRConfigSetHandTrackingEnabled = nullptr;
    PFN_NRConfigDestroy NRConfigDestroy = nullptr;
    PFN_NRPerceptionStart NRPerceptionStart = nullptr;
    PFN_NRPerceptionGetHMDTimeNanos NRPerceptionGetHMDTimeNanos = nullptr;
    PFN_NRPerceptionStop NRPerceptionStop = nullptr;
    PFN_NRPerceptionDestroy NRPerceptionDestroy = nullptr;

    PFN_NRHeadTrackingCreate NRHeadTrackingCreate = nullptr;
    PFN_NRHeadTrackingAcquireHeadPose NRHeadTrackingAcquireHeadPose = nullptr;
    PFN_NRHeadPoseGetPose NRHeadPoseGetPose = nullptr;
    PFN_NRHeadPoseDestroy NRHeadPoseDestroy = nullptr;
    PFN_NRHeadTrackingDestroy NRHeadTrackingDestroy = nullptr;

    PFN_NRHandTrackingDataAcquire NRHandTrackingDataAcquire = nullptr;
    PFN_NRHandTrackingDataGetHandsCount NRHandTrackingDataGetHandsCount = nullptr;
    PFN_NRHandStateCreate NRHandStateCreate = nullptr;
    PFN_NRHandStateIsTracked NRHandStateIsTracked = nullptr;
    PFN_NRHandStateGetHandType NRHandStateGetHandType = nullptr;
    PFN_NRHandStateGetGestureType NRHandStateGetGestureType = nullptr;
    PFN_NRHandStateGetHandJointCount NRHandStateGetHandJointCount = nullptr;
    PFN_NRHandJointCreate NRHandJointCreate = nullptr;
    PFN_NRHandJointGetType NRHandJointGetType = nullptr;
    PFN_NRHandJointGetPose NRHandJointGetPose = nullptr;
    PFN_NRHandJointDestroy NRHandJointDestroy = nullptr;
    PFN_NRHandStateDestroy NRHandStateDestroy = nullptr;
    PFN_NRHandTrackingDataDestroy NRHandTrackingDataDestroy = nullptr;

    PFN_NRHandTrackingStop NRHandTrackingStop = nullptr;
    PFN_NRGlassDisconnect NRGlassDisconnect = nullptr;
};

static NRSDKApi g_nr;
static char g_nebula_lib_dir[512] = {0};
static char g_nebula_stage_dir[512] = {0};
static pthread_mutex_t g_stage_lock = PTHREAD_MUTEX_INITIALIZER;
static PFN_android_dlopen_ext g_real_android_dlopen_ext = nullptr;
static thread_local int t_dlopen_hook_depth = 0;

#define RESOLVE_NR(sym) do { \
    g_nr.sym = reinterpret_cast<PFN_##sym>(dlsym(g_nr.handle, #sym)); \
    if (!g_nr.sym && get_proc) { \
        void* fn_ptr = nullptr; \
        if (get_proc(#sym, &fn_ptr) == 0 && fn_ptr) { \
            g_nr.sym = reinterpret_cast<PFN_##sym>(fn_ptr); \
        } \
    } \
    if (!g_nr.sym) { LOGW("NRSDK missing symbol: %s", #sym); } \
} while (0)

static inline void clear_jni_exc(JNIEnv* env) {
    if (env && env->ExceptionCheck()) {
        env->ExceptionClear();
    }
}

// ============================================================================
// 2b. Ported-ROM Bionic clns GOT/PLT dlopen Bridge (App-Private Read-Only Safe)
// ============================================================================
static void install_nebula_dlopen_hooks();
static void* stage_and_dlopen_one(const char* src_path, const char* src_dir, int flags, const void* extinfo, int depth);

static const char* path_basename_ptr(const char* p) {
    if (!p) return "";
    const char* slash = strrchr(p, '/');
    return slash ? (slash + 1) : p;
}

static void populate_nebula_stage_symlinks(const char* src_dir) {
    if (!src_dir || src_dir[0] != '/' || g_nebula_stage_dir[0] == '\0') return;
    if (strncmp(src_dir, "/data/app/", 10) == 0) return;

    DIR* d = opendir(src_dir);
    if (!d) return;

    pthread_mutex_lock(&g_stage_lock);
    struct dirent* ent = nullptr;
    while ((ent = readdir(d)) != nullptr) {
        const char* name = ent->d_name;
        if (!name || name[0] == '.' || strstr(name, ".so") == nullptr) continue;

        char src_file[700];
        char dst_file[700];
        snprintf(src_file, sizeof(src_file), "%s/%s", src_dir, name);
        snprintf(dst_file, sizeof(dst_file), "%s/%s", g_nebula_stage_dir, name);

        struct stat st_dst;
        if (lstat(dst_file, &st_dst) != 0) {
            symlink(src_file, dst_file);
        }
    }
    pthread_mutex_unlock(&g_stage_lock);
    closedir(d);
}

static bool atomic_stage_so_locked(const char* src_path, const char* dst_path) {
    if (!src_path || !dst_path) return false;
    if (strcmp(src_path, dst_path) == 0) {
        chmod(dst_path, 0555);
        return true;
    }
    struct stat st_src;
    if (stat(src_path, &st_src) != 0 || st_src.st_size <= 0) return false;

    struct stat st_dst;
    if (lstat(dst_path, &st_dst) == 0 && S_ISREG(st_dst.st_mode) && st_dst.st_size == st_src.st_size) {
        chmod(dst_path, 0555);
        return true;
    }

    char tmp_path[700];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%d", dst_path, (int)getpid());
    unlink(tmp_path);

    int in_fd = open(src_path, O_RDONLY | O_CLOEXEC);
    if (in_fd < 0) return false;

    int out_fd = open(tmp_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (out_fd < 0) {
        close(in_fd);
        return false;
    }

    std::vector<uint8_t> buf(262144);
    bool ok = true;
    ssize_t n = 0;
    while ((n = read(in_fd, buf.data(), buf.size())) > 0) {
        ssize_t written = 0;
        while (written < n) {
            ssize_t w = write(out_fd, buf.data() + written, (size_t)(n - written));
            if (w <= 0) { ok = false; break; }
            written += w;
        }
        if (!ok) break;
    }
    if (n < 0) ok = false;
    if (ok) fsync(out_fd);
    close(out_fd);
    close(in_fd);

    if (!ok) {
        unlink(tmp_path);
        return false;
    }

    chmod(tmp_path, 0555);
    unlink(dst_path);
    if (rename(tmp_path, dst_path) != 0) {
        unlink(tmp_path);
        return false;
    }
    chmod(dst_path, 0555);
    return true;
}

static void stage_elf_needed_siblings(const char* src_path, const char* src_dir, int depth) {
    if (!src_path || !src_dir || src_dir[0] == '\0' || depth > 4) return;
    int fd = open(src_path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;

    Elf64_Ehdr ehdr;
    if (pread(fd, &ehdr, sizeof(ehdr), 0) != (ssize_t)sizeof(ehdr) ||
        memcmp(ehdr.e_ident, ELFMAG, SELFMAG) != 0 ||
        ehdr.e_ident[EI_CLASS] != ELFCLASS64 ||
        ehdr.e_phnum == 0 || ehdr.e_phnum > 64 ||
        ehdr.e_phentsize != sizeof(Elf64_Phdr)) {
        close(fd);
        return;
    }

    std::vector<Elf64_Phdr> phdrs(ehdr.e_phnum);
    ssize_t ph_bytes = (ssize_t)(ehdr.e_phnum * sizeof(Elf64_Phdr));
    if (pread(fd, phdrs.data(), (size_t)ph_bytes, (off_t)ehdr.e_phoff) != ph_bytes) {
        close(fd);
        return;
    }

    uint64_t dyn_off = 0, dyn_sz = 0;
    for (const auto& ph : phdrs) {
        if (ph.p_type == PT_DYNAMIC) {
            dyn_off = ph.p_offset;
            dyn_sz = ph.p_filesz;
            break;
        }
    }
    if (dyn_off == 0 || dyn_sz < sizeof(Elf64_Dyn) || dyn_sz > 65536) {
        close(fd);
        return;
    }

    std::vector<Elf64_Dyn> dyns(dyn_sz / sizeof(Elf64_Dyn));
    if (pread(fd, dyns.data(), (size_t)(dyns.size() * sizeof(Elf64_Dyn)), (off_t)dyn_off)
            != (ssize_t)(dyns.size() * sizeof(Elf64_Dyn))) {
        close(fd);
        return;
    }

    uint64_t str_vaddr = 0, str_sz = 0;
    for (const auto& d : dyns) {
        if (d.d_tag == DT_NULL) break;
        if (d.d_tag == DT_STRTAB) str_vaddr = d.d_un.d_ptr;
        else if (d.d_tag == DT_STRSZ) str_sz = d.d_un.d_val;
    }
    if (str_vaddr == 0) {
        close(fd);
        return;
    }

    uint64_t str_file_off = 0;
    bool mapped = false;
    for (const auto& ph : phdrs) {
        if (ph.p_type == PT_LOAD && str_vaddr >= ph.p_vaddr && str_vaddr < (ph.p_vaddr + ph.p_filesz)) {
            str_file_off = ph.p_offset + (str_vaddr - ph.p_vaddr);
            mapped = true;
            break;
        }
    }
    if (!mapped) {
        close(fd);
        return;
    }

    std::vector<std::string> needed_list;
    for (const auto& d : dyns) {
        if (d.d_tag == DT_NULL) break;
        if (d.d_tag == DT_NEEDED) {
            if (str_sz > 0 && d.d_un.d_val >= str_sz) continue;
            char sname[256] = {0};
            if (pread(fd, sname, sizeof(sname) - 1, (off_t)(str_file_off + d.d_un.d_val)) > 0) {
                sname[sizeof(sname) - 1] = '\0';
                if (sname[0] != '\0' && strchr(sname, '/') == nullptr) {
                    needed_list.emplace_back(sname);
                }
            }
        }
    }
    close(fd);

    for (const std::string& soname : needed_list) {
        if (::dlopen(soname.c_str(), RTLD_NOLOAD) != nullptr) {
            (void)::dlerror();
            continue;
        }
        (void)::dlerror();
        if (::dlopen(soname.c_str(), RTLD_NOW | RTLD_GLOBAL) != nullptr) {
            (void)::dlerror();
            continue;
        }
        (void)::dlerror();

        char sib_path[700];
        snprintf(sib_path, sizeof(sib_path), "%s/%s", src_dir, soname.c_str());
        if (access(sib_path, R_OK) == 0) {
            stage_and_dlopen_one(sib_path, src_dir, RTLD_NOW | RTLD_GLOBAL, nullptr, depth + 1);
        }
    }
    (void)::dlerror();
}

static void* stage_and_dlopen_one(const char* src_path, const char* src_dir, int flags, const void* extinfo, int depth) {
    if (!src_path || g_nebula_stage_dir[0] == '\0' || depth > 4) return nullptr;
    const char* base = path_basename_ptr(src_path);
    if (!base || base[0] == '\0') return nullptr;

    if (depth == 0 && src_dir && src_dir[0] == '/') {
        populate_nebula_stage_symlinks(src_dir);
    }

    stage_elf_needed_siblings(src_path, src_dir, depth);

    char staged_path[700];
    snprintf(staged_path, sizeof(staged_path), "%s/%s", g_nebula_stage_dir, base);

    pthread_mutex_lock(&g_stage_lock);
    bool staged_ok = atomic_stage_so_locked(src_path, staged_path);
    pthread_mutex_unlock(&g_stage_lock);
    if (!staged_ok) return nullptr;

    void* h = nullptr;
    if (extinfo && g_real_android_dlopen_ext) {
        h = g_real_android_dlopen_ext(staged_path, flags | RTLD_GLOBAL, extinfo);
    }
    if (!h) {
        (void)::dlerror();
        h = ::dlopen(staged_path, flags | RTLD_GLOBAL);
    }
    if (h) {
        install_nebula_dlopen_hooks();
        (void)::dlerror();
    }
    return h;
}

static void* resolve_and_stage_nebula_lib(const char* filename, int flags, const void* extinfo) {
    if (!filename || filename[0] == '\0' || g_nebula_stage_dir[0] == '\0') return nullptr;

    char resolved_src[700] = {0};
    char resolved_dir[512] = {0};

    if (filename[0] == '/') {
        char real_buf[PATH_MAX] = {0};
        const char* probe_path = filename;
        if (realpath(filename, real_buf) != nullptr && real_buf[0] == '/') {
            probe_path = real_buf;
        }
        size_t stage_len = strlen(g_nebula_stage_dir);
        bool in_stage_dir = (stage_len > 0 && strncmp(probe_path, g_nebula_stage_dir, stage_len) == 0
                             && (probe_path[stage_len] == '/' || probe_path[stage_len] == '\0'));
        if (!in_stage_dir && access(probe_path, R_OK) == 0) {
            snprintf(resolved_src, sizeof(resolved_src), "%s", probe_path);
            const char* slash = strrchr(probe_path, '/');
            if (slash && slash > probe_path) {
                size_t dlen = (size_t)(slash - probe_path);
                if (dlen >= sizeof(resolved_dir)) dlen = sizeof(resolved_dir) - 1;
                memcpy(resolved_dir, probe_path, dlen);
                resolved_dir[dlen] = '\0';
                if (g_nebula_lib_dir[0] == '\0') {
                    snprintf(g_nebula_lib_dir, sizeof(g_nebula_lib_dir), "%s", resolved_dir);
                }
            }
        }
    }

    // Fallback by basename across Nebula's arm64 library directory & system partitions
    // (critical when NRSDK constructs /data/user/0/.../nebula_arm64/libnr_hand_tracking.so or app_jniLibs paths!)
    if (resolved_src[0] == '\0') {
        const char* base = path_basename_ptr(filename);
        if (base && base[0] != '\0') {
            const char* candidate_dirs[9] = {
                g_nebula_lib_dir,
                "/system/app/com.xreal.evapro.nebula/lib/arm64",
                "/system/priv-app/com.xreal.evapro.nebula/lib/arm64",
                "/system/priv-app/Nebula/lib/arm64",
                "/product/app/com.xreal.evapro.nebula/lib/arm64",
                "/product/priv-app/com.xreal.evapro.nebula/lib/arm64",
                "/product/priv-app/Nebula/lib/arm64",
                "/system_ext/priv-app/Nebula/lib/arm64",
                "/vendor/priv-app/Nebula/lib/arm64"
            };
            for (int i = 0; i < 9; ++i) {
                if (!candidate_dirs[i] || candidate_dirs[i][0] == '\0') continue;
                char probe[700];
                snprintf(probe, sizeof(probe), "%s/%s", candidate_dirs[i], base);
                if (access(probe, R_OK) == 0) {
                    snprintf(resolved_src, sizeof(resolved_src), "%s", probe);
                    snprintf(resolved_dir, sizeof(resolved_dir), "%s", candidate_dirs[i]);
                    break;
                }
            }
        }
    }

    if (resolved_src[0] == '\0') return nullptr;
    void* h = stage_and_dlopen_one(resolved_src, resolved_dir, flags, extinfo, 0);
    if (h) {
        LOGI("Staged & loaded NRSDK module: %s (from %s)", path_basename_ptr(resolved_src), resolved_dir);
    }
    return h;
}

static void* hooked_dlopen(const char* filename, int flags) {
    if (t_dlopen_hook_depth > 0) {
        return ::dlopen(filename, flags);
    }
    t_dlopen_hook_depth++;
    void* h = ::dlopen(filename, flags);
    if (h) {
        if (filename && (strstr(filename, "nebula") || strstr(filename, "Nebula") || strstr(filename, "libnr_"))) {
            install_nebula_dlopen_hooks();
        }
        (void)::dlerror();
        t_dlopen_hook_depth--;
        return h;
    }
    (void)::dlerror();
    h = resolve_and_stage_nebula_lib(filename, flags, nullptr);
    if (h) (void)::dlerror();
    t_dlopen_hook_depth--;
    return h;
}

static void* hooked_android_dlopen_ext(const char* filename, int flags, const void* extinfo) {
    if (!g_real_android_dlopen_ext) {
        g_real_android_dlopen_ext = reinterpret_cast<PFN_android_dlopen_ext>(
                dlsym(RTLD_DEFAULT, "android_dlopen_ext"));
    }
    if (t_dlopen_hook_depth > 0) {
        return g_real_android_dlopen_ext ? g_real_android_dlopen_ext(filename, flags, extinfo)
                                         : ::dlopen(filename, flags);
    }
    t_dlopen_hook_depth++;
    void* h = g_real_android_dlopen_ext ? g_real_android_dlopen_ext(filename, flags, extinfo)
                                        : ::dlopen(filename, flags);
    if (h) {
        if (filename && (strstr(filename, "nebula") || strstr(filename, "Nebula") || strstr(filename, "libnr_"))) {
            install_nebula_dlopen_hooks();
        }
        (void)::dlerror();
        t_dlopen_hook_depth--;
        return h;
    }
    (void)::dlerror();
    h = resolve_and_stage_nebula_lib(filename, flags, extinfo);
    if (h) (void)::dlerror();
    t_dlopen_hook_depth--;
    return h;
}

static void patch_got_relocs(uintptr_t base_addr, const Elf64_Rela* rels, size_t rel_bytes,
                             const Elf64_Sym* symtab, const char* strtab) {
    if (!rels || !symtab || !strtab || rel_bytes < sizeof(Elf64_Rela)) return;
    size_t page_sz = (size_t)sysconf(_SC_PAGESIZE);
    if (page_sz < 4096) page_sz = 4096;

    size_t count = rel_bytes / sizeof(Elf64_Rela);
    for (size_t i = 0; i < count; ++i) {
        uint32_t rtype = ELF64_R_TYPE(rels[i].r_info);
        if (rtype != R_AARCH64_JUMP_SLOT && rtype != R_AARCH64_GLOB_DAT) continue;
        uint32_t sym_idx = ELF64_R_SYM(rels[i].r_info);
        if (sym_idx == 0) continue;

        const char* sym_name = strtab + symtab[sym_idx].st_name;
        void* replacement = nullptr;
        if (strcmp(sym_name, "dlopen") == 0) {
            replacement = reinterpret_cast<void*>(&hooked_dlopen);
        } else if (strcmp(sym_name, "android_dlopen_ext") == 0) {
            replacement = reinterpret_cast<void*>(&hooked_android_dlopen_ext);
        }
        if (!replacement) continue;

        void** slot = reinterpret_cast<void**>(base_addr + rels[i].r_offset);
        if (*slot == replacement) continue;

        uintptr_t page_start = reinterpret_cast<uintptr_t>(slot) & ~(page_sz - 1);
        if (mprotect(reinterpret_cast<void*>(page_start), page_sz, PROT_READ | PROT_WRITE) == 0) {
            *slot = replacement;
            mprotect(reinterpret_cast<void*>(page_start), page_sz, PROT_READ);
        }
    }
}

static int phdr_hook_callback(struct dl_phdr_info* info, size_t /*size*/, void* /*data*/) {
    if (!info || !info->dlpi_name || info->dlpi_name[0] == '\0') return 0;
    const char* name = info->dlpi_name;
    // Never hook our own StarHand / SolarOrb native library or system libc/libdl!
    if (strstr(name, "libstarhand") != nullptr || strstr(name, "libsolarorb") != nullptr) return 0;

    bool should_hook = (strstr(name, "libnr_") != nullptr) ||
                       (strstr(name, "nr_api") != nullptr) ||
                       (strstr(name, "nebula_arm64") != nullptr) ||
                       (strstr(name, "evapro.nebula") != nullptr) ||
                       (strstr(name, "nebula.universal") != nullptr) ||
                       (strstr(name, "xreal.companion") != nullptr) ||
                       (strstr(name, "/Nebula/") != nullptr) ||
                       (strstr(name, "libSNPE") != nullptr) ||
                       (strstr(name, "libQnn") != nullptr);
    if (!should_hook) return 0;

    const Elf64_Dyn* dyn = nullptr;
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) {
            dyn = reinterpret_cast<const Elf64_Dyn*>(info->dlpi_addr + info->dlpi_phdr[i].p_vaddr);
            break;
        }
    }
    if (!dyn) return 0;

    auto to_ptr = [&](Elf64_Addr p) -> uintptr_t {
        return (p < info->dlpi_addr) ? (info->dlpi_addr + p) : p;
    };

    const Elf64_Sym* symtab = nullptr;
    const char* strtab = nullptr;
    const Elf64_Rela* jmprel = nullptr;
    size_t pltrelsz = 0;
    const Elf64_Rela* rela = nullptr;
    size_t relasz = 0;

    for (const Elf64_Dyn* d = dyn; d->d_tag != DT_NULL; ++d) {
        switch (d->d_tag) {
            case DT_SYMTAB:   symtab   = reinterpret_cast<const Elf64_Sym*>(to_ptr(d->d_un.d_ptr)); break;
            case DT_STRTAB:   strtab   = reinterpret_cast<const char*>(to_ptr(d->d_un.d_ptr)); break;
            case DT_JMPREL:   jmprel   = reinterpret_cast<const Elf64_Rela*>(to_ptr(d->d_un.d_ptr)); break;
            case DT_PLTRELSZ: pltrelsz = (size_t)d->d_un.d_val; break;
            case DT_RELA:     rela     = reinterpret_cast<const Elf64_Rela*>(to_ptr(d->d_un.d_ptr)); break;
            case DT_RELASZ:   relasz   = (size_t)d->d_un.d_val; break;
            default: break;
        }
    }

    if (symtab && strtab) {
        if (jmprel && pltrelsz > 0) patch_got_relocs(info->dlpi_addr, jmprel, pltrelsz, symtab, strtab);
        if (rela && relasz > 0)     patch_got_relocs(info->dlpi_addr, rela, relasz, symtab, strtab);
    }
    return 0;
}

static void install_nebula_dlopen_hooks() {
    if (!g_real_android_dlopen_ext) {
        g_real_android_dlopen_ext = reinterpret_cast<PFN_android_dlopen_ext>(
                dlsym(RTLD_DEFAULT, "android_dlopen_ext"));
    }
    dl_iterate_phdr(phdr_hook_callback, nullptr);
}

static bool load_nrsdk_loader() {
    if (g_nr.loaded && g_nr.handle) return true;
    ::dlopen("libc++_shared.so", RTLD_NOW | RTLD_GLOBAL);
    ::dlopen("libnr_libusb.so", RTLD_NOW | RTLD_GLOBAL);

    g_nr.handle = ::dlopen("libnr_loader.so", RTLD_NOW | RTLD_GLOBAL);
    if (!g_nr.handle) {
        g_nr.handle = hooked_dlopen("libnr_api.so", RTLD_NOW | RTLD_GLOBAL);
    }
    if (!g_nr.handle) {
        g_nr.handle = ::dlopen("libnr_api.xreal.so", RTLD_NOW | RTLD_GLOBAL);
    }
    if (!g_nr.handle) {
        LOGE("dlopen(libnr_loader.so) failed: %s", ::dlerror());
        return false;
    }

    install_nebula_dlopen_hooks();

    PFN_NRGetProcAddr get_proc = reinterpret_cast<PFN_NRGetProcAddr>(dlsym(g_nr.handle, "NRGetProcAddr"));

    RESOLVE_NR(NRAPICreate);
    RESOLVE_NR(NRAPIInitSetChannelIdentifier);
    RESOLVE_NR(NRAPIInitSetNetworkType);
    RESOLVE_NR(NRAPIStart);
    RESOLVE_NR(NRAPIStop);
    RESOLVE_NR(NRAPIDestroy);

    RESOLVE_NR(NRHMDCreate);
    RESOLVE_NR(NRHMDStart);
    RESOLVE_NR(NRHMDGetComponentFov);
    RESOLVE_NR(NRHMDGetComponentPoseFromHead);
    RESOLVE_NR(NRHMDStop);
    RESOLVE_NR(NRHMDDestroy);

    RESOLVE_NR(NRPerceptionGroupCreate);
    RESOLVE_NR(NRPerceptionGroupGetCount);
    RESOLVE_NR(NRPerceptionGroupCheckPerceptionType);
    RESOLVE_NR(NRPerceptionGroupGetDescription);
    RESOLVE_NR(NRPerceptionGroupGetSupportedFeatures);
    RESOLVE_NR(NRPerceptionGroupGetPerceptionId);
    RESOLVE_NR(NRPerceptionGroupDestroy);

    RESOLVE_NR(NRPerceptionCreate);
    RESOLVE_NR(NRConfigCreate);
    RESOLVE_NR(NRConfigSetHandTrackingEnabled);
    RESOLVE_NR(NRConfigDestroy);
    RESOLVE_NR(NRPerceptionStart);
    RESOLVE_NR(NRPerceptionGetHMDTimeNanos);
    RESOLVE_NR(NRPerceptionStop);
    RESOLVE_NR(NRPerceptionDestroy);

    RESOLVE_NR(NRHeadTrackingCreate);
    RESOLVE_NR(NRHeadTrackingAcquireHeadPose);
    RESOLVE_NR(NRHeadPoseGetPose);
    RESOLVE_NR(NRHeadPoseDestroy);
    RESOLVE_NR(NRHeadTrackingDestroy);

    RESOLVE_NR(NRHandTrackingDataAcquire);
    RESOLVE_NR(NRHandTrackingDataGetHandsCount);
    RESOLVE_NR(NRHandStateCreate);
    RESOLVE_NR(NRHandStateIsTracked);
    RESOLVE_NR(NRHandStateGetHandType);
    RESOLVE_NR(NRHandStateGetGestureType);
    RESOLVE_NR(NRHandStateGetHandJointCount);
    RESOLVE_NR(NRHandJointCreate);
    RESOLVE_NR(NRHandJointGetType);
    RESOLVE_NR(NRHandJointGetPose);
    RESOLVE_NR(NRHandJointDestroy);
    RESOLVE_NR(NRHandStateDestroy);
    RESOLVE_NR(NRHandTrackingDataDestroy);

    RESOLVE_NR(NRHandTrackingStop);
    RESOLVE_NR(NRGlassDisconnect);

    (void)::dlerror();
    g_nr.loaded = (g_nr.NRAPICreate && g_nr.NRAPIStart && g_nr.NRPerceptionCreate && g_nr.NRHeadTrackingAcquireHeadPose);
    LOGI("libnr_loader.so loaded=%d", g_nr.loaded ? 1 : 0);
    return g_nr.loaded;
}

// ============================================================================
// 3. Scene, 10-Gesture Bare-Hand Classifier & Gravity Comet Sandbox State
// ============================================================================
static const int NUM_BODIES = 11;     // Sun + 8 Planets + Pluto + Moon (index 10)
static const int NUM_INFO_CARDS = 11; // 0..10=Sun..Moon
static const int NUM_BUTTONS = 13;    // 9 top operation buttons + [9]=🪐详细 + [10]=🌕月球 + [11]=🌍地球 + [12]=🗼东京
static const int NUM_BTN_TEX = 16;    // 0..8=ops, 9=🪐详细, 10=🌕月球, 11=🌌返回星系, 12=⚡初始省电, 13=🌕松软高精, 14=🌍地球, 15=🗼东京
static const int NUM_BANNERS = 20;    // 0..13=gestures, 14..16=Lunar Surface, 17=Globe Detail, 18=Earth Launch, 19=Tokyo Night
static const int NUM_WRIST_BTNS = 4;  // 4 left-palm wrist menu buttons
static const int NUM_PLANET_TEX = 13; // 0..10=Sun..Moon 4K/2K maps, 11=EarthAux, 12=SaturnRing
static const int NUM_LAUNCH_UI_TEX = 11; // 0..2=Unchecked, 3..5=Checked, 6=StandbyGlass, 7..10=Header 0/3..3/3
static const int MAX_JOINTS = 32;
static const int TRAIL_LEN = 24;
static const int MAX_COMETS = 56;
static const int COMET_TAIL_LEN = 28;
static const int MAX_COSMIC_FLASHES = 24;

// Natural heliocentric order for the swipeable 3D Planet Selector Carousel (Moon right beside Earth!)
static const int kCarouselOrder[NUM_BODIES] = {0, 1, 2, 3, 10, 4, 5, 6, 7, 8, 9};

static inline int body_to_carousel_slot(int body_id) {
    for (int i = 0; i < NUM_BODIES; ++i) {
        if (kCarouselOrder[i] == body_id) return i;
    }
    return 3; // Default Earth
}

enum SceneMode {
    SCENE_SOLAR_SYSTEM = 0,
    SCENE_MOON_SURFACE = 1,
    SCENE_GLOBE_DETAIL = 2,
    SCENE_EARTH_LAUNCH = 3,
    SCENE_TOKYO_NIGHT  = 4
};

struct TokyoNightState {
    bool basis_ready = false;
    Vec3 pos   = {0.0f, -0.145f, -0.60f};  // World-locked 6DoF hovering diorama center!
    Vec3 right = {1.0f, 0.0f, 0.0f};
    Vec3 up    = {0.0f, 1.0f, 0.0f};
    Vec3 fwd   = {0.0f, 0.0f, -1.0f};
    float scale   = 1.12f;                 // ~0.62m x 0.68m footprint, Tokyo Tower ~16.5cm tall at arm's reach
    float yaw     = 0.0f;
    float pitch   = 0.08f;                 // Subtle ergonomic tabletop tilt toward viewer
    float vel_yaw = 0.0f;
    bool two_hand_manip        = false;
    float two_hand_start_dist  = 0.20f;
    float two_hand_start_scale = 1.12f;
    float two_hand_start_yaw   = 0.0f;
    float two_hand_start_angle = 0.0f;
    Vec3  two_hand_start_mid   = {0.0f, 0.0f, 0.0f};
    Vec3  two_hand_start_pos   = {0.0f, 0.0f, 0.0f};
};

struct EarthLaunchState {
    bool basis_ready = false;
    Vec3 eye_origin = {0.0f, 0.0f, 0.0f};
    Vec3 right      = {1.0f, 0.0f, 0.0f};
    Vec3 up         = {0.0f, 1.0f, 0.0f};
    Vec3 fwd        = {0.0f, 0.0f, -1.0f};
    float yaw_offset = 0.0f;       // Smooth touchpad/debug look offset inside cockpit
    float target_yaw_offset = 0.0f;
    float pitch_offset = 0.0f;

    // Pre-Flight Interactive Checklist (Bit 0: 通信状态清晰, Bit 1: 航天服气密正常, Bit 2: 发射准备到位)
    int checklist_mask = 0;
    float check_press_anim[3] = {0.0f, 0.0f, 0.0f};
    int hover_check_btn = -1;
    bool launch_authorized = false; // Becomes true ONLY after all 3 check buttons are pressed!
    float header_fade = 1.0f;       // Fades out smoothly 2.2s after 3/3 ignition so view is unobstructed

    // Real-Time Right-Side Canopy Glass Video Sync State (launch_video.mp4, 0..103.03s)
    int pending_video_cmd = 0;      // 1=start from 0s, 2=stop/reset, >=1000=seek deciseconds
    bool video_playing = false;
    bool video_completed = false;
    bool video_closing = false;     // Latches true when video ends -> triggers sci-fi cross-flash shutdown!
    float video_close_anim = 0.0f;  // 0.0 (open) -> 1.0 (closed via sci-fi cross-starburst flash!)
    float raw_video_sec = 0.0f;
    float sync_sec = 0.0f;          // 72Hz smoothly locked video timestamp
    float video_st_mat[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

    // Second-by-Second Synchronized Exterior Scenery & Airframe Shake Outputs
    float red_burst = 0.0f;         // Crimson/orange plasma acceleration burst (0..1)
    float flame_glow = 0.0f;        // Warm golden-orange thruster under-glow (0..1)
    float day_exposure = 1.00f;     // Clear sunlit daylight exposure from frame 0
    float steam_density = 0.0f;     // 0.0 pre-flight (crystal clear) -> surges during rocket jetting -> 0.0 high climb
    float cloud_pass = 0.0f;        // High-altitude dense cloud-fog immersion envelope
    float space_blend = 0.0f;       // Smooth 25s atmospheric density falloff -> deep space
    float earth_arc_vis = 0.0f;     // Smooth 21s emergence of curved 4K Earth out of cloud-sea horizon
    float gravity_turn_deg = 14.0f; // Reclined pad angle (14 deg -> -4.8 deg orbital horizon)
    float oms_blue_pulse = 0.0f;    // Orbital attitude thruster white-cyan pulse at t=97.8..98.4s
    float ship_alt_m = 0.0f;        // Continuous C1 vertical altitude from t=0.0s (0m -> 165,000m LEO!)
    float shake_amp = 0.0f;         // Synchronized airframe vibration envelope (0..1, comfortable <3.6mm)
    Vec3  shake_local = {0.0f, 0.0f, 0.0f};
    float haptic_cooldown = 0.0f;
    float smoke_phase = 0.0f;       // Strictly monotonic C1 smoke advection phase (prevents uTime*burst flash!)
    int   debug_milestone_idx = 0;
    int   debug_couch_view_idx = 0;
    bool  debug_pan_test = false;
    Vec3  debug_cam_shift = {0.0f, 0.0f, 0.0f};
};

struct GlobeDetailState {
    float carousel_pos = 3.0f;       // Continuous slot position in [0 .. NUM_BODIES-1]
    float carousel_vel = 0.0f;       // Slot/sec inertial swipe velocity
    int active_slot = 3;             // Nearest integer slot (3 = Earth)
    float dwell_sec = 0.0f;          // 0.0f -> 1.0f: enlarges automatically at 1.0 second!
    bool enlarged = false;           // True once settled on active_slot for >= 1.0s
    float enlarge_blend = 0.0f;      // Smooth 0.0f -> 1.0f Hero Globe & Sci-Fi HUD blend

    Quat globe_rot = {0, 0, 0, 1};   // Anchor-local 3D trackball orientation (zero gimbal lock!)
    Vec3 globe_ang_vel = {0, 0.08f, 0}; // Anchor-local 3D angular velocity (rad/sec)
    float globe_scale = 1.0f;        // Two-hand pinch zoom (0.65 .. 1.65)
    float touch_glow = 0.0f;         // Subtle surface highlight when hand spins globe

    bool swiping_carousel = false;
    int swipe_hand_idx = -1;
    float swipe_last_rx = 0.0f;

    bool pinch_spinning = false;
    int spin_hand_idx = -1;
    Vec3 spin_last_local = {0, 0, 0};

    bool two_hand_zoom = false;
    float two_hand_start_dist = 0.20f;
    float two_hand_start_scale = 1.0f;
};

enum GesturePose {
    GEST_NONE = 0,
    GEST_PINCH = 1,
    GEST_MIDDLE_PINCH = 2,
    GEST_FIST = 3,
    GEST_OPEN_PALM = 4,
    GEST_VICTORY_V = 5,
    GEST_POINTING = 6,
    GEST_THUMBS_UP = 7
};

struct HandData {
    bool tracked = false;
    bool prev_tracked = false;
    float tracked_hold_sec = 0.0f; // Debounces 1..12 frame camera reflection false-positives while reclined!
    int hand_type = 0;       // 0 = Left, 1 = Right
    int sdk_gesture = 0;
    uint32_t joint_count = 0;
    int detected_layout = 0; // 21=MediaPipe, 23=NRSDK, 25=OpenXR-NoPalm, 26=OpenXR

    Vec3 raw_joints[MAX_JOINTS];
    Vec3 joints[MAX_JOINTS]; // Velocity-adaptive smoothed 3D joints
    Vec3 cjoints[21];        // Canonical 21 joints: 0=Wrist, 1..4=Thumb, 5..8=Idx, 9..12=Mid, 13..16=Rng, 17..20=Pnk
    Vec3 metacarpals[4];     // Canonical Index/Middle/Ring/Pinky CMC bases
    Vec3 palm_normal = {0, 0, 1};
    float hand_span = 0.085f;

    Vec3 wrist = {0, 0, 0};
    Vec3 thumb_tip = {0, 0, 0};
    Vec3 index_tip = {0, 0, 0};
    Vec3 middle_tip = {0, 0, 0};
    Vec3 ring_tip = {0, 0, 0};
    Vec3 pinky_tip = {0, 0, 0};
    Vec3 palm_center = {0, 0, 0};
    Vec3 prev_palm_center = {0, 0, 0};
    Vec3 palm_vel = {0, 0, 0};
    Vec3 prev_index_tip = {0, 0, 0};
    Vec3 index_vel = {0, 0, 0};
    Vec3 pinch_pos = {0, 0, 0};

    // Hysteresis pinch states
    float pinch_dist = 1.0f;
    bool pinching = false;
    bool just_pinched = false;
    bool just_released = false;
    float pinch_hold_sec = 0.0f;
    float last_pinch_tap_time = -10.0f;
    Vec3 pinch_down_pos = {0, 0, 0};
    bool pinch_dragged = false;

    // Middle-finger + thumb pinch (speed toggle)
    bool mid_pinching = false;
    bool just_mid_pinched = false;

    // Symbolic gesture hold timers
    GesturePose pose = GEST_NONE;
    float fist_hold = 0.0f;
    float fist_recent_timer = 0.0f;
    float open_palm_hold = 0.0f;
    bool fist_rearm_needed = false;
    float victory_hold = 0.0f;
    float thumbs_up_hold = 0.0f;

    // Stabilized Far-Field Aiming Ray + Pre-Pinch Target Latch (prevents finger-curl aim slip!)
    bool ray_valid = false;
    Vec3 ray_origin = {0, 0, 0};
    Vec3 ray_dir = {0, 0, -1};
    Vec3 ray_end = {0, 0, -1};
    int ray_hover_btn = -1;
    int ray_hover_body = -1;
    bool ray_hover_toggle = false;
    int latched_btn = -1;
    bool latched_toggle = false;
    float latch_timer = 0.0f;
    Vec3 latched_hit_pos = {0, 0, -1};

    // Lie-down Bottom 1/4 FOV Hand Rest Deadzone state
    bool in_rest_zone = false;
    float rest_fade = 0.0f;

    // Index fingertip 3D star-trail ring buffer
    Vec3 trail_pts[TRAIL_LEN];
    int trail_count = 0;
};

struct GravityComet {
    bool active = false;
    float delay = 0.0f;       // Staggered multi-wave meteor storm entry delay (sec)
    float size_mult = 1.0f;   // 0.85 .. 2.3x bolide fireball scale
    Vec3 local_pos = {0, 0, 0}; // In orb-unscaled local space
    Vec3 local_vel = {0, 0, 0};
    float life = 0.0f;
    float max_life = 7.0f;
    float color[3] = {0.35f, 0.95f, 1.0f};
    float ion_color[3] = {0.18f, 0.62f, 1.0f};
    int grazed_mask = 0;
    Vec3 world_tail[COMET_TAIL_LEN];
    int tail_len = 0;
};

struct CosmicFlash {
    bool active = false;
    Vec3 local_pos = {0, 0, 0};
    float pitch_x = 0.0f;
    float roll_z = 0.0f;
    float life = 0.0f;
    float max_life = 0.85f;
    float max_rad = 0.042f;
    float color[3] = {1.0f, 0.82f, 0.35f};
};

struct PlanetDef {
    const char* name_zh;
    float orbit_r;
    float radius;
    float orbit_speed;
    float spin_speed;
    float tilt_deg;
    int shader_id;
    float base_color[3];
    float accent_color[3];
    bool has_rings;
    bool has_moon;
};

static const PlanetDef kPlanets[NUM_BODIES] = {
    {"太阳 Sun",     0.000f, 0.0440f, 0.00f, 0.45f,   7.2f,  0, {1.00f, 0.65f, 0.12f}, {1.00f, 0.92f, 0.35f}, false, false},
    {"水星 Mercury", 0.068f, 0.0080f, 1.55f, 0.50f,   0.1f,  1, {0.68f, 0.66f, 0.64f}, {0.45f, 0.43f, 0.42f}, false, false},
    {"金星 Venus",   0.092f, 0.0120f, 1.15f, -0.35f, 177.0f, 2, {0.95f, 0.78f, 0.44f}, {0.82f, 0.56f, 0.24f}, false, false},
    {"地球 Earth",   0.122f, 0.0145f, 0.92f, 0.55f,  23.4f,  3, {0.14f, 0.48f, 0.92f}, {0.22f, 0.78f, 0.42f}, false, false},
    {"火星 Mars",    0.152f, 0.0112f, 0.74f, 0.58f,  25.2f,  4, {0.88f, 0.34f, 0.16f}, {0.58f, 0.18f, 0.08f}, false, false},
    {"木星 Jupiter", 0.194f, 0.0240f, 0.48f, 1.15f,   3.1f,  5, {0.86f, 0.68f, 0.48f}, {0.72f, 0.38f, 0.22f}, false, false},
    {"土星 Saturn",  0.236f, 0.0200f, 0.36f, 1.05f,  26.7f,  6, {0.92f, 0.82f, 0.56f}, {0.74f, 0.62f, 0.38f}, true,  false},
    {"天王星 Uranus",0.268f, 0.0150f, 0.26f, -0.80f, 97.8f,  7, {0.42f, 0.86f, 0.94f}, {0.24f, 0.64f, 0.78f}, true,  false},
    {"海王星 Neptune",0.296f,0.0150f, 0.20f, 0.85f,  28.3f,  8, {0.18f, 0.36f, 0.92f}, {0.36f, 0.62f, 1.00f}, false, false},
    {"冥王星 Pluto", 0.320f, 0.0072f, 0.15f, 0.45f,  57.0f,  9, {0.78f, 0.68f, 0.60f}, {0.94f, 0.88f, 0.82f}, false, false},
    {"月球 Moon",    0.025f, 0.0052f, 3.10f, 0.00f,   6.7f, 10, {0.82f, 0.81f, 0.79f}, {0.52f, 0.51f, 0.50f}, false, false},
};

struct StarHandSceneState {
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    bool defaults_ready = false;

    // Head & Eye Tracking
    NRMat4f head_pose;
    NRMat4f eye_from_head[2];
    NRFov4f eye_fov[2];
    bool has_6dof_pose = false;
    bool has_6dof_translation = false;
    bool anchored_6dof = false;
    bool anchored_6dof_trans = false;
    uint32_t head_pose_frames = 0;
    uint32_t hand_frames = 0;
    int z_sign = 1;

    Quat sensor_quat = {0, 0, 0, 1};
    bool has_sensor_quat = false;
    bool ext_glasses_connected = false;
    bool x1_native_chip_mode = false;
    int stereo_display_mode = 0; // 0=3840x1080 Full SBS, 1=1920x1080 Half SBS, 2=1920x1080 2D Single

    // Gamepad continuous state (Right stick decoupled from 6DoF head_pose!)
    float pad_lx = 0.0f;
    float pad_ly = 0.0f;
    float pad_rx = 0.0f;
    float pad_ry = 0.0f;
    float pad_lt = 0.0f;
    float pad_rt = 0.0f;
    Vec3 lunar_walk_offset = {0.0f, 0.0f, 0.0f};
    bool cockpit_tex_uploaded = false;
    bool tokyo_tex_uploaded = false;
#ifdef BEAM_PRO_EDITION
    bool perf_lite_mode = true;
#else
    bool perf_lite_mode = false;
#endif

    // Hands (0 = Left, 1 = Right)
    HandData hands[2];
    bool ray_gesture_enabled = true;
    int hand_vis_mode = 0; // 0 = Beautified Full 3D Starlight Hand, 1 = Fingertip Pearls, 2 = Pure Bare Hand
    float gather_lock_timer = 0.0f;

    // Left-palm holographic wrist menu state
    bool wrist_menu_open = false;
    Vec3 wrist_btn_pos[NUM_WRIST_BTNS];

    // Phone companion pointer
    bool touch_active = false;
    Vec3 touch_tip_world = {0.0f, -0.05f, -0.58f};
    float touch_norm_x = 0.0f;
    float touch_norm_y = 0.0f;

    // Orb Spatial Transform & Any-Posture (Sitting / Reclining / Lying 90 deg Flat) Anchor Basis
    Vec3 orb_pos = {0.0f, -0.058f, -0.68f};
    Vec3 hud_center = {0.0f, 0.0f, -0.64f};
    Vec3 anchor_right = {1.0f, 0.0f, 0.0f};
    Vec3 anchor_up    = {0.0f, 1.0f, 0.0f};
    Vec3 anchor_fwd   = {0.0f, 0.0f, -1.0f};
    float orb_scale = 1.0f;       // 0.30 .. 5.00
    float orb_yaw = 0.0f;
    float orb_pitch = 0.20f;
    float vel_yaw = 0.0f;         // Rotational inertia from hand wave / ray drag
    float vel_pitch = 0.0f;
    bool needs_reanchor = true;
    bool hud_needs_reanchor = true; // Keeps ▼ triangle 100% fixed in upper 3D space unless explicitly reset!

    // Collapsible Immersive 3D UI State (Hidden by default so user enjoys 100% pure cosmos!)
    bool spatial_ui_expanded = false;
    float ui_open_blend = 0.0f;
    float toggle_flash_timer = 0.0f;

    // Stationary 6DoF Lunar Surface Experience State (Triggered by clicking 🌕 月球)
    int scene_mode = SCENE_SOLAR_SYSTEM;
    int target_scene_mode = SCENE_SOLAR_SYSTEM;
    bool scene_switching = false;
    float scene_blackout = 0.0f;
    int post_switch_body = -1;
    Vec3 lunar_eye_origin = {0.0f, 0.0f, 0.0f};
    Vec3 lunar_right = {1.0f, 0.0f, 0.0f};
    Vec3 lunar_up    = {0.0f, 1.0f, 0.0f};
    Vec3 lunar_fwd   = {0.0f, 0.0f, -1.0f};
    bool lunar_basis_ready = false;
    float lunar_yaw_offset = 0.0f;
    float lunar_earth_spin = -0.34f;
    int pending_moon_audio_cmd = 0; // 0=none, 1=start once w/ slow fade-in, 2=fade-out & stop
    int moon_visit_seq = 0;         // Increments once per Lunar Surface entry for lossless audio sync

    // Lunar Ground Mode (Default = 1: Power-Saving Lightweight Lunar Surface!):
    // 0 = 🌕 松软高精月表 (672k-tri soft velvet dust + 4K shadows, 15.5m rock-free)
    // 1 = ⚡ 初始省电月表 (Default! 40k-tri lightweight mesh + vertex-baked shadows, ultra-low GPU power!)
    // 2 = ✨ 外部实景3DGS (Only entered when user explicitly imports an external .ply/.splat file)
    int lunar_render_mode = 1;
    bool splat_flip_y = true;       // true = standard OpenCV/COLMAP/Marble (+Y down -> Rx(180)), false = OpenGL (+Y up)
    int splat_scale_idx = 1;        // 0=0.5x, 1=1.0x, 2=1.8x, 3=3.2x, 4=5.5x, 5=0.25x
    float splat_user_scale = 1.0f;  // Continuous user pinch/preset scale multiplier


    // Near-field 1-hand grab, Far-field 1-hand ray orbit, & 2-hand scale+twist
    bool grab_one_hand = false;
    int grab_hand_idx = -1;
    Vec3 grab_offset = {0, 0, 0};

    bool ray_orbit_dragging = false;
    int ray_orbit_hand_idx = -1;
    Vec3 ray_orbit_last_pt = {0, 0, 0};
    int ray_click_candidate_body = -1;

    bool grab_two_hands = false;
    float two_hand_start_dist = 0.25f;
    float two_hand_start_scale = 1.0f;
    float two_hand_start_yaw = 0.0f;
    float two_hand_start_angle = 0.0f;
    float two_hand_start_pitch = 0.0f;
    float two_hand_start_tilt = 0.0f;
    Vec3 two_hand_start_mid = {0, 0, 0};
    Vec3 two_hand_start_orb = {0, 0, 0};

    // Interactive Modes & Animation
    float sim_time = 0.0f;
    float real_time = 0.0f;
    float speed_mult = 1.0f;
    bool paused = false;
    bool gathered = false;
    float gather_blend = 0.0f;
    bool aligned = false;
    float align_blend = 0.0f;
    bool focus_planet_mode = false;
    float focus_blend = 0.0f;     // Smoothly zooms & centers selected_body for macro inspection
    Vec3 focus_offset_local = {0, 0, 0};
    float flare_progress = -1.0f;
    int flare_hit_mask = 0;
    float sun_impact_pulse = 0.0f;
    float planet_bow_shock[NUM_BODIES] = {0};

    float orbit_angles[NUM_BODIES] = {0};
    float spin_angles[NUM_BODIES] = {0};
    float body_boost[NUM_BODIES] = {0};
    Vec3 body_world_pos[NUM_BODIES];

    int selected_body = 3;        // Earth default
    float last_touch_cooldown = 0.0f;
    float button_cooldown = 0.0f;
    float gesture_cooldown = 0.0f;
    float wave_cooldown = 0.0f;
    float comet_cooldown = 0.0f;
    int active_button_flash = -1;
    float button_flash_timer = 0.0f;

    // Live 3D Gesture Banner state
    int active_banner_idx = 0;
    float banner_hold_timer = 0.0f;
    const char* last_gesture_label = "全手势就绪";

    // Containment shell hand-entry ripples
    Vec3 ripple_pos[2] = {{0, 0, 0}, {0, 0, 0}};
    float ripple_strength[2] = {0.0f, 0.0f};
    bool hand_inside_orb[2] = {false, false};

    // Gravity Comet & Meteor Storm Sandbox + 3D Shockwave Flashes
    GravityComet comets[MAX_COMETS];
    CosmicFlash cosmic_flashes[MAX_COSMIC_FLASHES];
    unsigned int rng_seed = 0x9E3779B9u;

    // Interactive 3D Globe Detail & Swipeable Planet Carousel State (SCENE_GLOBE_DETAIL)
    GlobeDetailState globe;

    // Reclined First-Person Spacecraft Cockpit & Video-Synced Earth Launch State (SCENE_EARTH_LAUNCH)
    EarthLaunchState launch;

    // 6DoF Hovering Stereo-3D Tokyo Night Cityscape with Bare-Hand Skyscraper Pass-Through (SCENE_TOKYO_NIGHT)
    TokyoNightState tokyo;

    // Pending JNI feedback event
    int pending_event_type = 0;
    int pending_event_arg = 0;

    char service_params[512] = {0};
    char status_line[256] = "正在初始化星际手控宇宙 6DoF + 裸手空间引擎...";
};

static StarHandSceneState g_state;

// ============================================================================
// 4. Procedural 3D Geometry & OpenGL ES 3.0 Shaders
// ============================================================================
struct MeshGL {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ibo = 0;
    GLsizei index_count = 0;
};

static MeshGL g_sphere_mesh;
static MeshGL g_hero_sphere_mesh; // 128x192 uint32_t ultra-smooth Hero Globe mesh (49,152 tris)
static MeshGL g_joint_sphere_mesh;
static MeshGL g_cyl_mesh;
static MeshGL g_ring_mesh;
static MeshGL g_quad_mesh;
static MeshGL g_lunar_terrain_mesh;
static MeshGL g_lunar_classic_mesh;
static const int NUM_ROCK_ARCHETYPES = 4;
static MeshGL g_lunar_rock_meshes[NUM_ROCK_ARCHETYPES];
static GLuint g_lunar_rock_inst_vbos[NUM_ROCK_ARCHETYPES] = {0};
static GLsizei g_lunar_rock_inst_counts[NUM_ROCK_ARCHETYPES] = {0};
static GLuint g_lunar_regolith_albedo_tex = 0;
static GLuint g_lunar_regolith_normal_tex = 0;
static GLuint g_lunar_shadow_fbo = 0;
static GLuint g_lunar_smap_near_tex = 0;
static GLuint g_lunar_smap_far_tex = 0;
static float g_lunar_light_vp_near[16] = {0};
static float g_lunar_light_vp_far[16] = {0};
static bool g_lunar_shadows_dirty = true;

static GLuint g_splat_quad_vao = 0;
static GLuint g_splat_quad_vbo = 0;
static GLuint g_splat_quad_ibo = 0;
static GLuint g_splat_order_vbo = 0;
static GLuint g_splat_data_tex = 0;

static GLuint g_orbit_vao = 0, g_orbit_vbo = 0;
static const int ORBIT_SEGMENTS = 96;
static GLuint g_asteroid_vao = 0, g_asteroid_vbo = 0;
static const int ASTEROID_COUNT = 380;
static GLuint g_lunar_stars_vao = 0, g_lunar_stars_vbo = 0;
static const int LUNAR_STAR_COUNT = 2400;
static GLuint g_dyn_line_vbo = 0;
static GLuint g_ribbon_vao = 0, g_ribbon_vbo = 0;

static GLuint g_prog_planet = 0;
static GLuint g_prog_ribbon = 0;
static GLuint g_prog_shell = 0;
static GLuint g_prog_solid = 0;
static GLuint g_prog_tex = 0;
static GLuint g_prog_hand = 0;
static GLuint g_prog_lunar = 0;
static GLuint g_prog_lunar_classic = 0;
static GLuint g_prog_lunar_shadow = 0;
static GLuint g_prog_lunar_sky = 0;
static GLuint g_prog_lunar_vacuum_sky = 0;
static GLuint g_prog_splat = 0;

struct HandUniformLocs {
    GLint vp = -1;
    GLint model = -1;
    GLint is_bone = -1;
    GLint bone_params = -1;
    GLint sphere_pos_rad = -1;
    GLint depth_only = -1;
    GLint eye_pos = -1;
    GLint sun_pos = -1;
    GLint time = -1;
    GLint wrist_pos = -1;
    GLint forearm_dir = -1;
    GLint palm_pos = -1;
    GLint palm_normal = -1;
    GLint finger_tips = -1;
    GLint pinch_pos = -1;
    GLint pinch_glow = -1;
    GLint pose_glow = -1;
    GLint rest_dim = -1;
    GLint xray_pass = -1;
};
static HandUniformLocs g_hand_u;

static GLuint g_info_textures[NUM_INFO_CARDS] = {0};
static GLuint g_btn_textures[NUM_BTN_TEX] = {0};
static GLuint g_banner_textures[NUM_BANNERS] = {0};
static GLuint g_wrist_textures[NUM_WRIST_BTNS] = {0};
static GLuint g_planet_textures[NUM_PLANET_TEX] = {0};
static GLuint g_toggle_textures[2] = {0};
static GLuint g_scifi_panel_textures[NUM_BODIES] = {0};
static GLuint g_carousel_label_textures[NUM_BODIES] = {0};

// Earth Launch Cockpit, Upper Control Towers, 3D Spaceport Earth/Greenery, Cloud-Fog & Right-Glass Video Resources
static MeshGL g_cockpit_body_mesh;
static MeshGL g_cockpit_glass_mesh;
static MeshGL g_right_glass_video_mesh;
static MeshGL g_tower_upper_mesh;
static MeshGL g_launch_base_mesh;
static MeshGL g_spaceport_terrain_mesh;
static MeshGL g_launch_cloud_mesh;
static GLuint g_cockpit_pbr_tex[3] = {0};            // 0=BaseColor, 1=MetallicRoughness, 2=Emissive
static GLuint g_launch_ui_tex[NUM_LAUNCH_UI_TEX] = {0};
static GLuint g_launch_video_oes_tex = 0;
static GLuint g_launch_cloud_vol_tex = 0;            // 64x32x64 RGBA8 3D Cloud-Fog + Baked Solar Transmittance Volume
static GLuint g_launch_puff_tex = 0;                 // 192x192 RGBA8 Stereo Vapor-Fog Veil Sprite
static GLuint g_prog_launch_sky = 0;
static GLuint g_prog_launch_clouds = 0;
static GLuint g_prog_cockpit_pbr = 0;
static GLuint g_prog_glass_video = 0;

// Tokyo Night 6DoF Stereo-3D Cityscape Resources (`tokyo_night/tokyo_city.bin` + `tokyo_atlas.jpg`)
static MeshGL g_tokyo_city_mesh;
static GLuint g_tokyo_atlas_tex = 0;
static GLuint g_prog_tokyo_city = 0;

struct TokyoUniforms {
    GLint mvp = -1, model = -1, eye_pos = -1, city_up = -1, time = -1, atlas_tex = -1;
    GLint hand_pts = -1, hand_types = -1, hand_count = -1;
} g_tokyo_u;

struct LaunchUniforms {
    // g_prog_launch_sky
    GLint sky_cam_right = -1, sky_cam_up = -1, sky_cam_fwd = -1, sky_fov_tan = -1;
    GLint sky_launch_right = -1, sky_world_zenith = -1, sky_launch_ahead = -1, sky_sun_dir = -1;
    GLint sky_time = -1, sky_ship_alt = -1, sky_day_exp = -1, sky_space_blend = -1;
    GLint sky_red_burst = -1, sky_flame_glow = -1, sky_steam = -1, sky_smoke_phase = -1, sky_oms = -1, sky_vol_tex = -1;
    // g_prog_launch_clouds
    GLint cld_vp = -1, cld_eye_orig = -1, cld_eye_pos = -1;
    GLint cld_launch_right = -1, cld_world_zenith = -1, cld_launch_ahead = -1;
    GLint cld_cam_right = -1, cld_cam_up = -1, cld_cam_fwd = -1, cld_sun_dir = -1;
    GLint cld_ship_alt = -1, cld_time = -1, cld_day_exp = -1, cld_space_blend = -1;
    GLint cld_red_burst = -1, cld_flame_glow = -1, cld_steam = -1, cld_smoke_phase = -1, cld_puff_tex = -1;
    // g_prog_cockpit_pbr
    GLint pbr_mvp = -1, pbr_model = -1, pbr_mode = -1, pbr_eye_pos = -1, pbr_sun_dir = -1;
    GLint pbr_world_zenith = -1, pbr_time = -1, pbr_day_exp = -1, pbr_space_blend = -1;
    GLint pbr_red_burst = -1, pbr_flame_glow = -1, pbr_steam = -1, pbr_smoke_phase = -1, pbr_ship_alt = -1, pbr_check_ratio = -1;
    GLint pbr_base_tex = -1, pbr_mr_tex = -1, pbr_emis_tex = -1;
    // g_prog_glass_video
    GLint vid_tex = -1, vid_standby_tex = -1, vid_active = -1, vid_mvp = -1, vid_st_mat = -1;
    GLint vid_red_burst = -1, vid_time = -1, vid_close_prog = -1, vid_quad_exp = -1;
    // g_prog_planet cached uniform locations (zero per-eye glGetUniformLocation calls!)
    GLint planet_mvp = -1, planet_model = -1, planet_body_id = -1;
    GLint planet_time = -1, planet_sun_pos = -1, planet_eye_pos = -1;
    GLint planet_base_col = -1, planet_acc_col = -1, planet_highlight = -1;
    GLint planet_tex = -1, planet_aux_tex = -1, planet_cloud_vol = -1;
    GLint planet_has_tex = -1, planet_has_aux = -1, planet_has_cloud_vol = -1;
    GLint planet_moon_sky = -1, planet_opacity = -1, planet_perf_lite = -1;
    // g_prog_lunar_sky cached uniform locations
    GLint lsky_mvp = -1, lsky_twinkle = -1, lsky_gain = -1;
} g_launch_u;

static GLuint g_msaa_fbo = 0;
static GLuint g_msaa_color_rbo = 0;
static GLuint g_msaa_depth_rbo = 0;
static int g_msaa_w = 0, g_msaa_h = 0;
static bool g_msaa_ready = false;

static GLuint g_scale_fbo = 0;
static GLuint g_scale_color_tex = 0;
static GLuint g_scale_depth_rbo = 0;
static int g_scale_w = 0, g_scale_h = 0;
static bool g_scale_ready = false;

static GLuint compile_shader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
        LOGE("Shader compile error: %s", log);
    }
    return sh;
}

static GLuint link_program(const char* vs_src, const char* fs_src) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        LOGE("Program link error: %s", log);
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    return prog;
}

static const char* kPlanetVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;

uniform mat4 uMVP;
uniform mat4 uModel;

out vec3 vLocalPos;
out vec3 vWorldPos;
out vec3 vWorldNormal;
out vec3 vWorldTan;
out vec2 vUV;

void main() {
    vLocalPos = aPos;
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    mat3 m3 = mat3(uModel);
    vWorldNormal = normalize(m3 * aNormal);
    vec3 localTan = vec3(aPos.z, 0.0, -aPos.x);
    float tLen = length(localTan);
    localTan = (tLen > 1e-4) ? (localTan / tLen) : vec3(1.0, 0.0, 0.0);
    vWorldTan = normalize(m3 * localTan);
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

static const char* kPlanetFS = R"(#version 300 es
precision highp float;
in vec3 vLocalPos;
in vec3 vWorldPos;
in vec3 vWorldNormal;
in vec3 vWorldTan;
in vec2 vUV;

uniform mat4 uModel;
uniform int uBodyId;
uniform float uTime;
uniform vec3 uSunPos;
uniform vec3 uEyePos;
uniform vec3 uBaseColor;
uniform vec3 uAccentColor;
uniform float uHighlight;
uniform sampler2D uPlanetTex;
uniform sampler2D uAuxTex;
uniform sampler3D uCloudVolTex;
uniform int uHasPlanetTex;
uniform int uHasAuxTex;
uniform int uHasCloudVol;
uniform int uMoonSkyMode;
uniform float uPlanetOpacity;
uniform int uPerfLite;

out vec4 fragColor;

float hash(vec3 p) {
    p = fract(p * 0.3183099 + vec3(0.1, 0.2, 0.3));
    p *= 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float noise3(vec3 x) {
    vec3 i = floor(x);
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(mix(hash(i + vec3(0,0,0)), hash(i + vec3(1,0,0)), f.x),
            mix(hash(i + vec3(0,1,0)), hash(i + vec3(1,1,0)), f.x), f.y),
        mix(mix(hash(i + vec3(0,0,1)), hash(i + vec3(1,0,1)), f.x),
            mix(hash(i + vec3(0,1,1)), hash(i + vec3(1,1,1)), f.x), f.y), f.z);
}

float fbm(vec3 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * noise3(p);
        p = p * 2.05 + vec3(1.7, 9.2, 3.4);
        a *= 0.5;
    }
    return v;
}

float luma(vec3 c) {
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec3 srgbToLin(vec3 c) {
    return pow(max(c, vec3(0.0)), vec3(2.2));
}

vec3 acesFilm(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

vec3 linToSrgb(vec3 c) {
    return pow(max(c, vec3(0.0)), vec3(1.0 / 2.2));
}

float ggxDistribution(float ndh, float rough) {
    float a = rough * rough;
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / max(3.14159265 * d * d, 1e-5);
}

void main() {
    // 0A. 1.0-Second Sci-Fi Dwell Countdown Ring (uBodyId == 105 on billboard quad)
    if (uBodyId == 105) {
        vec2 p = (vUV - vec2(0.5)) * 2.0;
        float r = length(p);
        if (r > 0.99 || r < 0.72) discard;
        // Clockwise 0..1 progress starting from 12 o'clock (-Y in UV space since UV.y=0 is top!)
        float ang = atan(p.x, -p.y);
        float prog01 = fract(ang * (1.0 / 6.2831853) + 1.0);
        float targetProg = clamp(uHighlight, 0.0, 1.0);

        float track = exp(-pow((r - 0.855) * 72.0, 2.0)) * 0.24;
        float ticks = exp(-pow((r - 0.925) * 68.0, 2.0)) * smoothstep(0.92, 0.995, cos(ang * 24.0)) * 0.35;
        float arcMask = smoothstep(targetProg + 0.010, targetProg - 0.010, prog01) * step(0.002, targetProg);
        float arcRing = exp(-pow((r - 0.855) * 46.0, 2.0)) * arcMask;

        float dHead = min(abs(prog01 - targetProg), 1.0 - abs(prog01 - targetProg));
        float headSpark = exp(-dHead * 55.0) * exp(-pow((r - 0.855) * 32.0, 2.0)) * step(0.01, targetProg);

        vec3 col = uBaseColor * (track + ticks + arcRing * 1.35) + vec3(0.92, 0.99, 1.0) * headSpark * 1.45;
        float alpha = clamp(track + ticks + arcRing + headSpark, 0.0, 1.0);
        if (alpha < 0.004) discard;
        fragColor = vec4(col, alpha);
        return;
    }

    vec3 N0 = normalize(vWorldNormal);
    vec3 V = normalize(uEyePos - vWorldPos);
    float ndv0 = max(dot(N0, V), 0.0);
    float fresnel = pow(1.0 - ndv0, 3.2);
    // Geographically accurate East-West non-mirrored equirectangular UV
    vec2 mapUV = vec2(1.0 - vUV.x, vUV.y);

    // 0B. 3D Volumetric Outer Rayleigh Atmosphere / Solar Corona Shell (uBodyId == 104, front-face culled)
    if (uBodyId == 104) {
        vec3 center = uModel[3].xyz;
        float rOuter = max(length(uModel[0].xyz), 1e-4);
        float shellRatio = max(uHighlight, 1.015);
        float rInner = rOuter / shellRatio;

        vec3 rayDir = normalize(vWorldPos - uEyePos);
        vec3 oc = center - uEyePos;
        float tProj = dot(oc, rayDir);
        vec3 closestPt = uEyePos + rayDir * tProj;
        vec3 radialVec = closestPt - center;
        float dPerp = length(radialVec);
        if (dPerp >= rOuter || dPerp < rInner * 0.985) discard;

        float innerEdge = smoothstep(rInner * 0.985, rInner * 1.002, dPerp);
        float hNorm = clamp((dPerp - rInner) / max(rOuter - rInner, 1e-5), 0.0, 1.0);
        float density = innerEdge * exp(-hNorm * 4.0) * pow(1.0 - hNorm, 1.65);

        // If uMoonSkyMode == 2 -> Solar Corona plasma shell!
        if (uMoonSkyMode == 2) {
            vec3 dirLocal = normalize(vLocalPos);
            float streamer = (uPerfLite == 1)
                ? (0.78 + 0.22 * noise3(dirLocal * 5.2 + vec3(uTime * 0.16, -uTime * 0.12, uTime * 0.10)))
                : (0.72 + 0.28 * fbm(dirLocal * 4.8 + vec3(uTime * 0.16, -uTime * 0.12, uTime * 0.10)));
            vec3 corona = mix(uAccentColor, uBaseColor, hNorm) * density * streamer * 1.25;
            fragColor = vec4(corona, 1.0);
            return;
        }

        vec3 limbN = (dPerp > 1e-5) ? (radialVec / dPerp) : N0;
        vec3 sunDir = normalize(uSunPos - center);
        float ndlLimb = dot(limbN, sunDir);
        float dayFactor = smoothstep(-0.26, 0.58, ndlLimb);
        float twilight = smoothstep(-0.24, 0.08, ndlLimb) * (1.0 - smoothstep(0.08, 0.46, ndlLimb));
        float fwdMie = pow(clamp(dot(rayDir, sunDir), 0.0, 1.0), 6.0) * 0.35;

        vec3 scatterCol = mix(uBaseColor * 0.32, uBaseColor, dayFactor) + uAccentColor * twilight * 0.72;
        float sunVis = 0.14 + 0.92 * smoothstep(-0.30, 0.52, ndlLimb) + fwdMie;
        vec3 glow = scatterCol * density * sunVis * 0.92 * uPlanetOpacity;
        fragColor = vec4(glow, 1.0);
        return;
    }

    // 1. Sun (uHasPlanetTex == 1) OR Glowing Starlight Pearls / Comet Heads (uHasPlanetTex == 0)
    if (uBodyId == 0) {
        if (uHasPlanetTex == 1) {
            vec3 photoA = srgbToLin(texture(uPlanetTex, vec2(mapUV.x - uTime * 0.0042, mapUV.y)).rgb);
            vec3 photoB = srgbToLin(texture(uPlanetTex, vec2(mapUV.x + uTime * 0.0026 + 0.37, mapUV.y)).rgb);
            vec3 plasma;
            if (uPerfLite == 1) {
                float gran = noise3(vLocalPos * 10.5 + vec3(uTime * 0.24, -uTime * 0.18, uTime * 0.14));
                plasma = mix(photoA, photoB, 0.42) * (0.86 + 0.42 * gran);
            } else {
                float gran = fbm(vLocalPos * 14.0 + vec3(uTime * 0.28, -uTime * 0.22, uTime * 0.18));
                float superGran = fbm(vLocalPos * 4.6 - vec3(uTime * 0.12, uTime * 0.10, -uTime * 0.14));
                float spotField = fbm(vLocalPos * 3.4 + vec3(1.9, 4.2, -2.7) + vec3(uTime * 0.015, 0.0, 0.0));
                float eqBand = 1.0 - smoothstep(0.12, 0.58, abs(vLocalPos.y));
                float umbra = smoothstep(0.70, 0.79, spotField) * eqBand;
                float penumbra = smoothstep(0.63, 0.71, spotField) * eqBand;

                plasma = mix(photoA, photoB, 0.40) * (0.78 + 0.48 * gran + 0.24 * superGran);
                plasma = mix(plasma, plasma * vec3(0.42, 0.20, 0.06), penumbra * 0.65);
                plasma = mix(plasma, vec3(0.08, 0.02, 0.004), umbra * 0.78);
            }

            // Physical solar limb darkening + fiery chromosphere spicule rim
            float limbDark = mix(0.46, 1.18, pow(ndv0, 0.44));
            vec3 core = plasma * limbDark * 1.45;
            core += vec3(1.45, 0.48, 0.09) * pow(1.0 - ndv0, 2.6) * 1.35;
            core += vec3(1.0, 0.85, 0.50) * uHighlight * 0.22;
            vec3 sunSrgb = linToSrgb(acesFilm(core));
            fragColor = vec4(max(sunSrgb, vec3(0.14, 0.07, 0.03)), 1.0);
        } else {
            float n = fbm(vLocalPos * 4.5 + vec3(uTime * 0.38, -uTime * 0.26, uTime * 0.22));
            vec3 core = mix(uBaseColor, uAccentColor, clamp(n * 1.30, 0.0, 1.0));
            core += vec3(1.0, 0.84, 0.52) * fresnel * 1.15;
            core += vec3(1.0, 0.94, 0.78) * uHighlight * 0.35;
            fragColor = vec4(core, 1.0);
        }
        return;
    }

    // 2. Planetary Rings (Saturn real Cassini radial strip + icy ringlets + 3D shadow, Uranus rings, or Solar Flare)
    if (uBodyId == 100) {
        vec3 ringCenter = uModel[3].xyz;
        float outerR = max(length(uModel[0].xyz), 0.001);
        float planetR = outerR / 2.45;
        vec3 relP = vWorldPos - ringCenter;
        vec3 sunDir = normalize(uSunPos - ringCenter);
        float projSun = dot(relP, sunDir);
        float perpDist = length(relP - sunDir * projSun);
        float ringShadow = 1.0;
        if (uHighlight >= -0.2) {
            ringShadow = (projSun < 0.0) ? smoothstep(planetR * 0.92, planetR * 1.05, perpDist) : 1.0;
        }

        if (uHasAuxTex == 1) {
            float uRad = clamp(vUV.y, 0.008, 0.992);
            vec4 rt = texture(uAuxTex, vec2(uRad, 0.5));
            float ringlets = 0.90 + 0.07 * sin(uRad * 380.0) + 0.04 * sin(uRad * 910.0 + 1.3);
            float phase = 0.92 + 0.22 * pow(clamp(dot(-V, sunDir) * 0.5 + 0.5, 0.0, 1.0), 3.0);
            vec3 linCol = srgbToLin(rt.rgb) * ringlets * phase * mix(0.08, 1.28, ringShadow);
            vec3 outCol = linToSrgb(acesFilm(linCol));
            fragColor = vec4(outCol, rt.a * 0.95);
        } else {
            float r = length(vLocalPos.xz);
            float bands = sin(r * 95.0) * 0.5 + 0.5;
            float fine = sin(r * 280.0) * 0.5 + 0.5;
            float cassini = smoothstep(0.025, 0.085, abs(r - 0.76));
            float alpha = smoothstep(0.50, 0.57, r) * (1.0 - smoothstep(0.92, 1.0, r)) * cassini * (0.42 + 0.48 * bands);
            vec3 col = mix(uAccentColor, uBaseColor, bands * 0.68 + fine * 0.32) * mix(0.14, 1.05, ringShadow);
            fragColor = vec4(col, alpha * 0.84);
        }
        return;
    }

    // 2A-1. 3D Volumetric Spherical Coronal Mass Ejection (CME) Blast Shell (uBodyId == 107)
    if (uBodyId == 107) {
        float prog = clamp(uHighlight, 0.0, 1.0);
        float fade = (1.0 - smoothstep(0.56, 1.0, prog)) * smoothstep(0.0, 0.05, prog);
        vec3 dirP = normalize(vLocalPos);
        float ndvAbs = abs(dot(N0, V));
        float n1 = fbm(dirP * 6.5 - vec3(uTime * 1.15, -uTime * 0.85, uTime * 0.95));
        float n2 = fbm(dirP * 15.0 + vec3(-uTime * 1.65, uTime * 1.35, -uTime * 1.10));
        float shockWeb = pow(1.0 - abs(2.0 * n1 - 1.0), 2.5) * 0.65 + smoothstep(0.44, 0.88, n2) * 0.48;
        float rim = pow(1.0 - ndvAbs, 2.75);
        float shellMask = 0.20 + 0.80 * pow(1.0 - ndvAbs, 1.45);
        float equat = 0.58 + 0.42 * (1.0 - abs(dirP.y));
        float intensity = (rim * 1.25 + shockWeb * 0.44 * shellMask) * equat * fade;
        vec3 hotCore = vec3(1.00, 0.92, 0.66);
        vec3 cmeCol = mix(uAccentColor, uBaseColor, clamp(shockWeb * 0.82 + rim * 0.42, 0.0, 1.0)) * intensity
                    + hotCore * pow(rim, 2.5) * (1.0 - prog * 0.55) * fade * 0.72;
        fragColor = vec4(cmeCol, clamp(intensity, 0.0, 1.0));
        return;
    }

    // 2A-2. Supersonic Heliospheric Shockwave Disk (uBodyId == 108 on g_ring_mesh)
    if (uBodyId == 108) {
        float prog = clamp(uHighlight, 0.0, 1.0);
        float fade = (1.0 - smoothstep(0.50, 1.0, prog));
        float r = length(vLocalPos.xz);
        float uR = clamp((r - 0.48) / 0.52, 0.0, 1.0);
        if (uPerfLite == 1) {
            float shockFront = exp(-pow((uR - 0.88) * 14.0, 2.0));
            float wake = smoothstep(0.10, 0.84, uR) * (1.0 - smoothstep(0.88, 1.0, uR)) * 0.42;
            float energy = (shockFront * 1.05 + wake * 0.48) * fade;
            vec3 col = mix(uAccentColor, uBaseColor, uR) * energy
                     + vec3(1.00, 0.94, 0.76) * shockFront * fade * 0.55;
            fragColor = vec4(col, clamp(energy, 0.0, 1.0));
            return;
        }
        float ang = atan(vLocalPos.z, vLocalPos.x);
        float ray1 = fbm(vec3(cos(ang) * 9.0, sin(ang) * 9.0, r * 5.0 - uTime * 3.6));
        float ray2 = 0.5 + 0.5 * sin(ang * 28.0 + r * 18.0 - uTime * 14.0);
        float shockFront = exp(-pow((uR - 0.88) * 15.5, 2.0));
        float wake = smoothstep(0.06, 0.85, uR) * (1.0 - smoothstep(0.88, 1.0, uR)) * (0.28 + 0.62 * ray1);
        float energy = (shockFront * (0.95 + 0.38 * ray2) + wake * 0.55) * fade;
        vec3 col = mix(uAccentColor, uBaseColor, clamp(uR * 0.78 + ray1 * 0.32, 0.0, 1.0)) * energy
                 + vec3(1.00, 0.94, 0.76) * shockFront * fade * 0.64;
        fragColor = vec4(col, clamp(energy, 0.0, 1.0));
        return;
    }

    // 2A-3. Planetary Magnetosphere Aurora & Solar-Wind Bow-Shock Shield (uBodyId == 109)
    if (uBodyId == 109) {
        float shieldStr = clamp(uHighlight, 0.0, 1.0);
        vec3 pCenter = uModel[3].xyz;
        vec3 sunDir  = normalize(uSunPos - pCenter);
        float sunFace = dot(N0, sunDir);
        if (sunFace < -0.28) discard;
        float bowMask = smoothstep(-0.26, 0.65, sunFace);
        float rimGlow = 0.08 + 0.96 * pow(1.0 - abs(dot(N0, V)), 2.25);
        float az = atan(vLocalPos.z, vLocalPos.x);
        float curtain = 0.64 + 0.36 * sin(az * 10.0 + uTime * 11.0 + vLocalPos.y * 9.0);
        float polarAurora = exp(-pow((abs(vLocalPos.y) - 0.78) * 6.0, 2.0)) * 0.52;
        float e = (bowMask * rimGlow * curtain + polarAurora * rimGlow) * shieldStr;
        vec3 col = mix(uAccentColor, uBaseColor, clamp(sunFace * 0.7 + 0.35, 0.0, 1.0)) * e
                 + vec3(0.88, 0.99, 1.00) * pow(max(sunFace, 0.0), 4.0) * rimGlow * shieldStr * 0.32;
        fragColor = vec4(col, clamp(e, 0.0, 1.0));
        return;
    }

    vec3 L = normalize(uSunPos - vWorldPos);
    vec3 T = normalize(vWorldTan - N0 * dot(vWorldTan, N0));
    vec3 B = cross(T, N0);

    // 2B. Earth Elevated 3D Parallax Cloud & Monsoon Mist Shell (uBodyId == 103 at 1.009xR)
    //     Uses 3 hardware trilinear uCloudVolTex TMU fetches in Orbital Mode 3 (ZERO software fbm() ALU stalls!)
    if (uBodyId == 103) {
        if (uHasAuxTex == 0) discard;
        vec2 cUV = (uMoonSkyMode == 3)
            ? vec2(mapUV.x - 0.012 - uTime * 0.00045, mapUV.y)
            : vec2(mapUV.x - uTime * 0.0042, mapUV.y);
        float cCenter = texture(uAuxTex, cUV).b;

        float density = 0.0;
        float dCloudE = 0.0, dCloudS = 0.0;
        if (uPerfLite == 1 && uMoonSkyMode != 1) {
            density = smoothstep(0.18, 0.82, cCenter);
            dCloudE = clamp(dFdx(cCenter) * 3.2, -0.35, 0.35);
            dCloudS = clamp(dFdy(cCenter) * 3.2, -0.35, 0.35);
        } else if (uMoonSkyMode == 3 && uHasCloudVol == 1) {
            float cEast   = texture(uAuxTex, cUV + vec2(1.0 / 2048.0, 0.0)).b;
            float cSouth  = texture(uAuxTex, cUV + vec2(0.0, 1.0 / 1024.0)).b;
            // Hardware 3D Volume Cloud + Parallax Cirrus Synthesis (replaces 13 software fbm() loops -> 10x faster!)
            vec3 q0 = vLocalPos * 2.1 + vec3(0.0, uTime * 0.004, 0.0);
            vec4 vw = texture(uCloudVolTex, vec3(q0.x, fract(q0.y) * 0.84 + 0.08, q0.z));
            vec3 wp = vLocalPos + (vec3(vw.r, vw.g, vw.a) - vec3(0.5)) * 0.16;

            vec3 q1 = wp * 4.8 + vec3(uTime * 0.005, 0.0, -uTime * 0.004);
            vec4 vc1 = texture(uCloudVolTex, vec3(q1.x, fract(q1.y) * 0.84 + 0.08, q1.z));

            // Parallax-offset Upper Stratospheric Ice-Cirrus Veil folded into single pass!
            vec3 q2 = (vLocalPos + V * 0.012) * 11.5 - vec3(uTime * 0.008, uTime * 0.003, uTime * 0.006);
            vec4 vc2 = texture(uCloudVolTex, vec3(q2.x, fract(q2.y) * 0.84 + 0.08, q2.z));

            float fbmMacro = vc1.r;
            float fbmMid   = vc1.g;
            float fbmFine  = vc2.g;
            float cirrusVeil = smoothstep(0.46, 0.86, vc2.r * 0.65 + vc2.a * 0.35) * 0.34;

            vec2 dAsia = (mapUV - vec2(0.818, 0.348)) / vec2(0.046, 0.056);
            float asiaWindow  = exp(-dot(dAsia, dAsia) * 1.15);
            float plateauVeil = smoothstep(0.795, 0.742, mapUV.x) * smoothstep(0.42, 0.26, mapUV.y) * 0.42;
            float limbVeil    = pow(1.0 - ndv0, 1.75) * 0.42;
            float swirlField  = cCenter * 0.56 + fbmMacro * 0.34 + fbmMid * 0.18 + (fbmFine - 0.5) * 0.14 + plateauVeil + limbVeil;
            float fullClouds  = smoothstep(0.36, 0.80, swirlField);
            float brokenWisps = smoothstep(0.50, 0.86, fbmMid * 0.58 + fbmFine * 0.42 + cCenter * 0.28) * 0.48;
            density = clamp(mix(fullClouds * 0.92, brokenWisps, asiaWindow * 0.76) + cirrusVeil * (1.0 - asiaWindow * 0.55), 0.0, 0.96);

            dCloudE = (cEast - cCenter) * 2.6 + (vc1.a - 0.5) * 0.55;
            dCloudS = (cSouth - cCenter) * 2.6 + (vc2.a - 0.5) * 0.55;
        } else {
            float cEast   = texture(uAuxTex, cUV + vec2(1.0 / 2048.0, 0.0)).b;
            float cSouth  = texture(uAuxTex, cUV + vec2(0.0, 1.0 / 1024.0)).b;
            float fbmMacro = fbm(vLocalPos * 15.0 + vec3(uTime * 0.018, 0.0, -uTime * 0.014));
            float fbmMid   = fbm(vLocalPos * 38.0 - vec3(0.0, uTime * 0.016, uTime * 0.018));
            float detail   = (fbmMacro - 0.48) * 0.20 + (fbmMid - 0.48) * 0.10;
            density = smoothstep(0.18, 0.82, cCenter + detail * smoothstep(0.08, 0.45, cCenter));
            float pEast  = fbm((vLocalPos + T * 0.012) * 38.0 - vec3(0.0, uTime * 0.016, uTime * 0.018));
            float pSouth = fbm((vLocalPos + B * 0.012) * 38.0 - vec3(0.0, uTime * 0.016, uTime * 0.018));
            dCloudE = (cEast - cCenter) * 2.4 + (pEast - fbmMid) * 1.8;
            dCloudS = (cSouth - cCenter) * 2.4 + (pSouth - fbmMid) * 1.8;
        }
        if (density < 0.010) discard;

        vec3 Nc = normalize(N0 - T * dCloudE - B * dCloudS);
        float ndl0 = dot(N0, L);
        float ndlC = dot(Nc, L);

        float dayLit = smoothstep(-0.12, 0.48, ndl0) * (0.64 + 0.44 * clamp(ndlC * 0.5 + 0.5, 0.0, 1.0));
        float sunset = smoothstep(-0.18, 0.06, ndl0) * (1.0 - smoothstep(0.06, 0.40, ndl0));
        float silverLining = pow(clamp(dot(-V, L), 0.0, 1.0), 5.0) * (1.0 - density * 0.45) * smoothstep(-0.1, 0.4, ndl0);

        vec3 nightCloudLin = (uMoonSkyMode == 1 || uMoonSkyMode == 3) ? vec3(0.004, 0.007, 0.014) : vec3(0.018, 0.028, 0.052);
        vec3 dayTint       = mix(vec3(0.74, 0.87, 1.00), vec3(0.98, 0.99, 1.00), smoothstep(0.14, 0.66, density));
        vec3 dayCloudLin   = dayTint * dayLit
                           + vec3(1.15, 0.34, 0.09) * sunset * 0.52
                           + vec3(0.85, 0.94, 1.00) * silverLining * 0.35;
        vec3 cloudLin = max(dayCloudLin, nightCloudLin);
        vec3 cloudSrgb = linToSrgb(acesFilm(cloudLin));
        float limbFade = smoothstep(0.015, 0.15, ndv0);
        float maxCloudAlpha = (uMoonSkyMode == 3) ? 0.90 : 0.92;
        fragColor = vec4(cloudSrgb, clamp(density * 0.92 * limbFade, 0.0, maxCloudAlpha) * uPlanetOpacity);
        return;
    }

    // 3. 4K Bathymetric NASA Earth (Sub-Texel Smooth Orbital Filtering + Hardware 3D Volume Detail!)
    if (uBodyId == 3 && uHasPlanetTex == 1) {
        vec3 texSrgb;
        float microLand = 0.5, fineLand = 0.5, grainLand = 0.5, dVolE = 0.0, dVolS = 0.0;
        if (uPerfLite == 0 && uMoonSkyMode == 3 && uHasCloudVol == 1) {
            // Fast 2-fetch Hardware 3D Volume Micro-Detail & Coastline Warp (ZERO software fbm()/noise3() loops!)
            vec3 ql1 = vLocalPos * 9.5;
            vec4 vl1 = texture(uCloudVolTex, vec3(ql1.x, fract(ql1.y) * 0.84 + 0.08, ql1.z));
            vec3 ql2 = vLocalPos * 24.0 + vec3(uTime * 0.008, 0.0, -uTime * 0.006);
            vec4 vl2 = texture(uCloudVolTex, vec3(ql2.x, fract(ql2.y) * 0.84 + 0.08, ql2.z));
            microLand = vl1.r;
            fineLand  = vl1.g;
            grainLand = vl2.g;
            dVolE     = (vl2.r - vl1.r) * 0.34;
            dVolS     = (vl2.a - vl1.a) * 0.34;

            vec2 coastWarp = (vec2(vl1.r, vl1.a) - vec2(0.5)) * 0.00055;
            vec2 bUV = mapUV + coastWarp;
            vec2 du = vec2(0.72 / 4096.0, 0.0);
            vec2 dv = vec2(0.0, 0.72 / 2048.0);
            texSrgb = texture(uPlanetTex, bUV).rgb * 0.40
                    + (texture(uPlanetTex, bUV + du).rgb + texture(uPlanetTex, bUV - du).rgb
                     + texture(uPlanetTex, bUV + dv).rgb + texture(uPlanetTex, bUV - dv).rgb) * 0.15;
        } else {
            texSrgb = texture(uPlanetTex, mapUV).rgb;
        }
        vec3 albedoLin = srgbToLin(texSrgb);
        float oceanMask = 0.0;
        float cityLights = 0.0;
        float cloudShadow = 0.0;
        float lowMist = 0.0;
        if (uHasAuxTex == 1) {
            vec4 aux0 = texture(uAuxTex, mapUV);
            oceanMask = aux0.r;
            cityLights = aux0.g;
            if (uPerfLite == 1 && uMoonSkyMode != 1) {
                lowMist = aux0.b;
                cloudShadow = smoothstep(0.24, 0.80, aux0.b) * 0.55;
            } else {
                vec2 cUV = (uMoonSkyMode == 3)
                    ? vec2(mapUV.x - 0.012 - uTime * 0.00045, mapUV.y)
                    : vec2(mapUV.x - uTime * 0.0042, mapUV.y);
                lowMist = texture(uAuxTex, cUV).b;
                vec2 sunShift = vec2(dot(L, T) * 0.0056, dot(L, B) * 0.0096);
                cloudShadow = smoothstep(0.24, 0.80, texture(uAuxTex, cUV + sunShift).b) * ((uMoonSkyMode == 3) ? 0.62 : 1.0);
            }
        }

        float landMask = 1.0 - oceanMask;
        float dE = 0.0, dS = 0.0;
        if (uPerfLite == 1 && uMoonSkyMode != 1) {
            float hC = luma(texSrgb);
            dE = clamp(dFdx(hC) * 4.2, -0.35, 0.35) * landMask;
            dS = clamp(dFdy(hC) * 4.2, -0.35, 0.35) * landMask;
        } else if (uMoonSkyMode == 3 && uHasCloudVol == 1) {
            if (landMask > 0.08) {
                float vegIdx = clamp((texSrgb.g - max(texSrgb.r * 0.78, texSrgb.b * 0.88)) * 3.2, 0.0, 1.0) * landMask;
                float canopyTex = 0.78 + 0.28 * fineLand + 0.16 * (grainLand - 0.5);
                vec3 lushAsiaLin = vec3(0.020, 0.105, 0.026) * canopyTex;
                albedoLin = mix(albedoLin * (0.88 + 0.24 * fineLand),
                                (albedoLin * vec3(0.84, 1.20, 0.82) + lushAsiaLin * 0.34) * canopyTex,
                                vegIdx * 0.74);
            }
            dE = dVolE * landMask + dVolE * 0.18 * oceanMask;
            dS = dVolS * landMask + dVolS * 0.18 * oceanMask;
        } else {
            microLand = fbm(vLocalPos * 36.0);
            float microE = fbm((vLocalPos + T * 0.006) * 52.0);
            float microS = fbm((vLocalPos + B * 0.006) * 52.0);
            float hC = luma(texSrgb);
            float hE = luma(texture(uPlanetTex, mapUV + vec2(1.0 / 4096.0, 0.0)).rgb);
            float hS = luma(texture(uPlanetTex, mapUV + vec2(0.0, 1.0 / 2048.0)).rgb);
            dE = (hE - hC) * 3.1 * landMask + (microE - microLand) * 0.36 * landMask;
            dS = (hS - hC) * 3.1 * landMask + (microS - microLand) * 0.36 * landMask;
            if (oceanMask > 0.15) {
                float wC = noise3(vLocalPos * 95.0 + vec3(uTime * 0.18, 0.0, -uTime * 0.14));
                float wE = noise3((vLocalPos + T * 0.005) * 95.0 + vec3(uTime * 0.18, 0.0, -uTime * 0.14));
                float wS = noise3((vLocalPos + B * 0.005) * 95.0 + vec3(uTime * 0.18, 0.0, -uTime * 0.14));
                dE += (wE - wC) * 0.08 * oceanMask;
                dS += (wS - wC) * 0.08 * oceanMask;
            }
        }
        vec3 N = normalize(N0 - T * dE - B * dS);

        float rawNdl = dot(N0, L);
        float bumpNdl = max(dot(N, L), 0.0);
        float shadowAtten = 1.0 - cloudShadow * 0.56 * smoothstep(-0.02, 0.28, rawNdl);

        // Vibrant natural sunlight + turquoise shallow-shelf subsurface scatter
        float sunIrrad = (uMoonSkyMode == 1 || uMoonSkyMode == 3)
            ? (1.46 * pow(bumpNdl, 0.88) * shadowAtten)
            : (1.32 * pow(bumpNdl, 0.86) * shadowAtten + 0.055 * (1.0 - smoothstep(-0.15, 0.25, rawNdl)));

        // Shallow turquoise reef brilliance boost on sunlit shelves (South & East China Sea!)
        float turquoiseShelf = oceanMask * clamp((texSrgb.g - texSrgb.r) * 1.6, 0.0, 1.0);
        vec3 surfLin = albedoLin * sunIrrad;
        surfLin += vec3(0.015, 0.15, 0.19) * turquoiseShelf * bumpNdl * shadowAtten * 0.52;

        // Physical GGX + Schlick Fresnel solar glint across sunlit oceans
        vec3 H = normalize(L + V);
        float ndh = max(dot(N, H), 0.0);
        float vdh = max(dot(V, H), 0.0);
        float D = ggxDistribution(ndh, (uMoonSkyMode == 3) ? 0.28 : 0.19);
        float F = 0.022 + 0.36 * pow(1.0 - vdh, 5.0);
        float specGain = (uMoonSkyMode == 3) ? 0.10 : 0.24;
        float spec = (D * F * specGain) * oceanMask * (1.0 - cloudShadow * 0.86) * smoothstep(0.0, 0.22, rawNdl);
        surfLin += vec3(1.00, 0.94, 0.82) * min(spec, (uMoonSkyMode == 3) ? 0.45 : 1.35);

        // Layered Tropospheric Valley/Coastal Mist & Rayleigh Aerial Haze (`大气层云雾掩饰建模粗糙`!)
        float terminator = smoothstep(-0.16, 0.12, rawNdl) * (1.0 - smoothstep(0.12, 0.46, rawNdl));
        if (uMoonSkyMode == 3) {
            float mistSwirl = fbm(vLocalPos * 22.0 + vec3(uTime * 0.015, -uTime * 0.010, uTime * 0.012));
            float mistFine  = fbm(vLocalPos * 58.0 - vec3(uTime * 0.020, 0.0, uTime * 0.018));
            float airMass   = clamp(1.0 / max(ndv0, 0.15) - 1.0, 0.0, 5.5);
            float valleyMist = smoothstep(0.34, 0.84, lowMist * 0.48 + mistSwirl * 0.36 + mistFine * 0.24) * 0.26;
            float aerialHaze = 1.0 - exp(-0.135 * (0.45 + airMass));
            vec3 mistBlueWhite = mix(vec3(0.24, 0.52, 0.96), vec3(0.84, 0.92, 1.00), smoothstep(0.05, 0.32, valleyMist))
                               * max(rawNdl, 0.08);
            surfLin = mix(surfLin, mistBlueWhite, clamp(valleyMist + aerialHaze * 0.58, 0.0, 0.72));
        } else {
            float mistAlpha = smoothstep(0.38, 0.94, lowMist) * 0.16;
            vec3 mistCol = vec3(0.85, 0.92, 1.0) * max(rawNdl, 0.04) + vec3(1.0, 0.36, 0.10) * terminator * 0.30;
            surfLin = mix(surfLin, mistCol, mistAlpha);
        }

        // Night-side golden city lights + nocturnal earthglow
        float nightMask = smoothstep(0.12, -0.22, rawNdl);
        float cityGain  = (uMoonSkyMode == 1 || uMoonSkyMode == 3) ? 1.55 : 1.35;
        vec3 cityLin = vec3(1.00, 0.56, 0.14) * pow(cityLights, 1.35) * nightMask * (1.0 - lowMist * 0.55) * cityGain;
        vec3 nightAmbient = albedoLin * ((uMoonSkyMode == 1 || uMoonSkyMode == 3) ? 0.012 : 0.075) * nightMask;
        surfLin += cityLin + nightAmbient;

        // Rayleigh atmospheric aerial perspective & limb glow (matches outer shell 104 seamlessly!)
        vec3 rayleighDay = mix(vec3(0.055, 0.25, 0.82), vec3(0.15, 0.52, 1.00), smoothstep(-0.1, 0.65, rawNdl));
        vec3 rayleighCol = rayleighDay + vec3(1.10, 0.32, 0.07) * terminator * 0.58;
        float atmoLimb = pow(1.0 - ndv0, 2.25) * (0.18 + 0.82 * smoothstep(-0.26, 0.58, rawNdl));
        surfLin += rayleighCol * atmoLimb * ((uMoonSkyMode == 3) ? 0.88 : ((uMoonSkyMode == 1) ? 0.66 : 0.82));
        surfLin += vec3(0.38, 0.72, 1.00) * (fresnel * 0.30 + 0.025) * uHighlight;

        vec3 outSrgb = linToSrgb(acesFilm(surfLin));
        vec3 minFloor = (uMoonSkyMode == 1 || uMoonSkyMode == 3) ? vec3(0.030, 0.038, 0.056) : vec3(0.072, 0.088, 0.132);
        fragColor = vec4(max(outSrgb, minFloor), uPlanetOpacity);
        return;
    }

    // 4. All Other Planets & 4K Moon / 4K Mars (Linear PBR + Multi-Scale Relief + Saturn Ring Shadow on Globe)
    if (uHasPlanetTex == 1) {
        vec2 sampleUV = mapUV;
        // Subtle zonal jet-stream micro-shear on Gas & Ice Giants
        if (uPerfLite == 0 && (uBodyId == 5 || uBodyId == 6 || uBodyId == 7 || uBodyId == 8)) {
            float turb = fbm(vLocalPos * 14.0 + vec3(uTime * 0.025, 0.0, 0.0)) - 0.5;
            sampleUV.x += turb * ((uBodyId == 5) ? 0.0045 : 0.0022);
        }

        vec3 texSrgb = texture(uPlanetTex, sampleUV).rgb;
        vec3 albedoLin = srgbToLin(texSrgb);

        float bumpStr = 0.55;
        if (uBodyId == 10) bumpStr = 3.85;      // 4K Moon LRO craters & Tycho rays
        else if (uBodyId == 4) bumpStr = 3.10;  // 4K Mars Valles Marineris & Olympus Mons
        else if (uBodyId == 1) bumpStr = 2.85;  // Mercury impact basins
        else if (uBodyId == 9) bumpStr = 1.85;  // Pluto Sputnik Planitia & water-ice mountains
        else if (uBodyId == 5) bumpStr = 0.85;  // Jupiter storm-belt cloud tops

        float hC = luma(texSrgb);
        vec3 N;
        if (uPerfLite == 1) {
            float dHx = clamp(dFdx(hC) * bumpStr * 1.45, -0.42, 0.42);
            float dHy = clamp(dFdy(hC) * bumpStr * 1.45, -0.42, 0.42);
            N = normalize(N0 - T * dHx - B * dHy);
        } else {
            float du = (uBodyId == 10 || uBodyId == 4) ? (1.0 / 4096.0) : (1.0 / 2048.0);
            float dv = du * 2.0;
            float hE = luma(texture(uPlanetTex, sampleUV + vec2(du, 0.0)).rgb);
            float hS = luma(texture(uPlanetTex, sampleUV + vec2(0.0, dv)).rgb);

            // Procedural close-up micro-regolith / canyon grain on rocky worlds
            float microStr = (uBodyId == 10 || uBodyId == 4 || uBodyId == 1 || uBodyId == 9) ? 0.34 : 0.08;
            float mC = fbm(vLocalPos * 38.0);
            float mE = fbm((vLocalPos + T * 0.007) * 38.0);
            float mS = fbm((vLocalPos + B * 0.007) * 38.0);
            N = normalize(N0 - T * ((hE - hC) * bumpStr + (mE - mC) * microStr)
                             - B * ((hS - hC) * bumpStr + (mS - mC) * microStr));
        }

        float rawNdl = dot(N0, L);
        float ndl = max(dot(N, L), 0.0);
        float saturnRingShadow = 1.0;

        // Cast authentic 3D Cassini-slotted Ring Shadow onto Saturn's golden cloud tops!
        if (uBodyId == 6) {
            vec3 center = uModel[3].xyz;
            float planetR = max(length(uModel[0].xyz), 1e-4);
            vec3 poleN = normalize(uModel[1].xyz);
            vec3 sunDir = normalize(uSunPos - center);
            float denom = dot(sunDir, poleN);
            if (abs(denom) > 1e-4) {
                float hPlane = dot(vWorldPos - center, poleN);
                float tHit = -hPlane / denom;
                if (tHit > 0.0) {
                    vec3 hitRel = (vWorldPos - center) + sunDir * tHit;
                    float rRing = length(hitRel) / (planetR * 2.45);
                    if (rRing > 0.48 && rRing < 1.0) {
                        float uRing = clamp((rRing - 0.48) / 0.52, 0.01, 0.99);
                        float ringAlpha = (uHasAuxTex == 1)
                            ? texture(uAuxTex, vec2(uRing, 0.5)).a
                            : (smoothstep(0.03, 0.08, abs(rRing - 0.76)) * 0.75);
                        saturnRingShadow = 1.0 - ringAlpha * 0.78;
                    }
                }
            }
        }

        float lit = 0.0;
        if (uBodyId == 10 || uBodyId == 1) {
            // Airless Lommel-Seeliger + opposition surge for crisp lunar/Mercurian crater contrast
            float lommel = ndl / max(ndl + ndv0 * 0.72, 0.05);
            float opp = 1.0 + 0.22 * pow(clamp(dot(L, V) * 0.5 + 0.5, 0.0, 1.0), 4.0);
            lit = 1.38 * lommel * opp * smoothstep(-0.04, 0.10, rawNdl);
        } else if (uBodyId == 5 || uBodyId == 6 || uBodyId == 7 || uBodyId == 8 || uBodyId == 2) {
            // Minnaert cloud-top scattering for deep atmospheric gas/ice worlds
            lit = 1.26 * pow(ndl, 0.80) * pow(max(ndv0, 0.16), -0.10) * saturnRingShadow;
        } else {
            // Mars & Pluto rocky terrain PBR
            lit = 1.32 * pow(ndl, 0.86);
        }

        float nightFill = (uBodyId == 10 || uBodyId == 1) ? 0.055 : 0.072;
        vec3 surfLin = albedoLin * (lit + nightFill * (1.0 - smoothstep(-0.12, 0.24, rawNdl)));

        // Mars polar ice-cap & mineral frost subtle specular sheen
        if (uBodyId == 4 || uBodyId == 9) {
            vec3 H = normalize(L + V);
            float iceMask = smoothstep(0.52, 0.82, hC);
            surfLin += vec3(0.95, 0.96, 1.0) * pow(max(dot(N, H), 0.0), 28.0) * iceMask * ndl * 0.28;
        }

        // Planet-authentic atmospheric rim (strictly zero fake haze on airless Moon & Mercury!)
        float sunSide = 0.22 + 0.78 * smoothstep(-0.24, 0.55, rawNdl);
        if (uBodyId == 4) {
            surfLin += vec3(0.88, 0.30, 0.09) * fresnel * sunSide * 0.46; // Mars butterscotch CO2 dust limb
        } else if (uBodyId == 2) {
            surfLin += vec3(1.00, 0.66, 0.22) * fresnel * sunSide * 0.55; // Venus dense sulfuric haze
        } else if (uBodyId == 7) {
            surfLin += vec3(0.18, 0.78, 0.96) * fresnel * sunSide * 0.52; // Uranus cyan methane limb
        } else if (uBodyId == 8) {
            surfLin += vec3(0.09, 0.34, 1.00) * fresnel * sunSide * 0.62; // Neptune supersonic cobalt limb
        } else if (uBodyId == 5 || uBodyId == 6) {
            surfLin += srgbToLin(uBaseColor) * fresnel * sunSide * 0.34;  // Jupiter / Saturn high-altitude haze
        } else if (uBodyId == 9) {
            surfLin += vec3(0.22, 0.54, 0.95) * fresnel * sunSide * 0.28; // Pluto New Horizons blue nitrogen haze
        }

        surfLin += vec3(0.55, 0.78, 1.00) * (fresnel * 0.32 + 0.025) * uHighlight;

        vec3 outSrgb = linToSrgb(acesFilm(surfLin));
        vec3 minFloor = (uBodyId == 10 || uBodyId == 1) ? vec3(0.068, 0.070, 0.078) : vec3(0.070, 0.078, 0.105);
        fragColor = vec4(max(outSrgb, minFloor), 1.0);
        return;
    }

    // Fallback procedural shading if textures are still uploading on Frame 0
    float ndl = max(dot(N0, L), 0.0);
    float diff = 0.22 + 0.78 * ndl;
    float cr = fbm(vLocalPos * 5.0);
    vec3 surf = mix(uBaseColor, uAccentColor, cr) * diff + uAccentColor * fresnel * 0.30;
    surf += vec3(1.0, 0.93, 0.78) * (fresnel * 0.80 + 0.08) * uHighlight;
    fragColor = vec4(max(surf, vec3(0.07, 0.08, 0.11)), 1.0);
}
)";

// Batched 3D Volumetric Plasma Ribbon Shader (Meteor Storm Twin-Tail Fireballs & Solar Prominence Magnetic Arches!)
static const char* kRibbonVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aColor;
layout(location = 2) in vec2 aUV;

uniform mat4 uVP;

out vec4 vColor;
out vec2 vUV;

void main() {
    vColor = aColor;
    vUV = aUV;
    gl_Position = uVP * vec4(aPos, 1.0);
}
)";

static const char* kRibbonFS = R"(#version 300 es
precision highp float;
in vec4 vColor;
in vec2 vUV; // x = along ribbon [0..1], y = cross ribbon [-1..+1]

uniform float uTime;

out vec4 fragColor;

void main() {
    float crossD = abs(vUV.y);
    if (crossD >= 1.0) discard;
    float edgeSoft = 1.0 - smoothstep(0.48, 1.0, crossD);
    float coreSpine = exp(-vUV.y * vUV.y * 24.0);
    float outerAura = exp(-vUV.y * vUV.y * 2.8) * edgeSoft;

    // High-speed 72Hz plasma Mach striations & helical filament shimmer
    float flow1 = 0.78 + 0.22 * sin(vUV.x * 30.0 - uTime * 22.0 + vUV.y * 3.0);
    float flow2 = 0.84 + 0.16 * cos(vUV.x * 56.0 - uTime * 34.0 - vUV.y * 4.5);
    float filament = flow1 * flow2;

    vec3 whiteHot = vec3(1.00, 0.99, 0.94);
    vec3 col = vColor.rgb * outerAura * filament * 1.32
             + mix(vColor.rgb, whiteHot, 0.56) * coreSpine * 1.18;
    float alpha = clamp((outerAura * 0.85 + coreSpine) * vColor.a, 0.0, 1.0);
    fragColor = vec4(col * vColor.a, alpha);
}
)";

static const char* kShellVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;

uniform mat4 uMVP;
uniform mat4 uModel;

out vec3 vLocalPos;
out vec3 vWorldPos;
out vec3 vWorldNormal;

void main() {
    vLocalPos = aPos;
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vWorldNormal = normalize(mat3(uModel) * aNormal);
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

static const char* kShellFS = R"(#version 300 es
precision highp float;
in vec3 vLocalPos;
in vec3 vWorldPos;
in vec3 vWorldNormal;

uniform vec3 uEyePos;
uniform float uTime;
uniform vec3 uRipplePos0;
uniform float uRippleStr0;
uniform vec3 uRipplePos1;
uniform float uRippleStr1;
uniform float uFlareProgress;

out vec4 fragColor;

void main() {
    vec3 N = normalize(vWorldNormal);
    vec3 V = normalize(uEyePos - vWorldPos);
    float fresnel = pow(1.0 - abs(dot(N, V)), 2.4);

    vec3 p = normalize(vLocalPos);
    float lat = asin(clamp(p.y, -1.0, 1.0));
    float lon = atan(p.z, p.x);
    float gLat = smoothstep(0.955, 0.996, cos(lat * 18.0));
    float gLon = smoothstep(0.965, 0.996, cos(lon * 18.0));
    float grid = max(gLat, gLon) * 0.26;

    float scan = smoothstep(0.92, 0.99, sin(p.y * 8.0 - uTime * 2.2)) * 0.20;

    float rip = 0.0;
    if (uRippleStr0 > 0.01) {
        float d0 = distance(vWorldPos, uRipplePos0);
        float wave0 = sin(d0 * 65.0 - uTime * 14.0) * 0.5 + 0.5;
        float env0 = exp(-d0 * 11.0) * uRippleStr0;
        rip += env0 * (0.45 + 0.55 * wave0);
    }
    if (uRippleStr1 > 0.01) {
        float d1 = distance(vWorldPos, uRipplePos1);
        float wave1 = sin(d1 * 65.0 - uTime * 14.0) * 0.5 + 0.5;
        float env1 = exp(-d1 * 11.0) * uRippleStr1;
        rip += env1 * (0.45 + 0.55 * wave1);
    }

    vec3 baseCol = mix(vec3(0.32, 0.62, 1.0), vec3(0.85, 0.45, 1.0), 0.35 + grid);
    baseCol = mix(baseCol, vec3(1.0, 0.80, 0.30), rip * 0.45);
    vec3 ripCol = vec3(0.28, 1.0, 0.92) * rip * 1.85;
    float alpha = clamp(fresnel * 0.32 + grid * 0.42 + scan * 0.22 + rip * 0.68, 0.0, 0.78);

    if (uFlareProgress >= 0.0) {
        float f = (1.0 - uFlareProgress) * 0.38;
        baseCol += vec3(1.0, 0.68, 0.18) * f;
        alpha = clamp(alpha + f * 0.4, 0.0, 0.86);
    }

    fragColor = vec4(baseCol + ripCol, alpha);
}
)";

static const char* kSolidVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
uniform mat4 uMVP;
uniform float uPointSize;
void main() {
    gl_Position = uMVP * vec4(aPos, 1.0);
    gl_PointSize = uPointSize;
}
)";

static const char* kSolidFS = R"(#version 300 es
precision highp float;
uniform vec4 uColor;
uniform int uIsPoint;
out vec4 fragColor;
void main() {
    if (uIsPoint == 1) {
        vec2 d = gl_PointCoord - vec2(0.5);
        float r2 = dot(d, d);
        if (r2 > 0.25) discard;
        float soft = smoothstep(0.25, 0.03, r2);
        fragColor = vec4(uColor.rgb, uColor.a * soft);
    } else {
        fragColor = uColor;
    }
}
)";

static const char* kTexVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 2) in vec2 aUV;
uniform mat4 uMVP;
out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

static const char* kTexFS = R"(#version 300 es
precision highp float;
in vec2 vUV;
uniform sampler2D uTex;
uniform vec4 uTint;
uniform int uPremul;
out vec4 fragColor;
void main() {
    vec4 c = texture(uTex, vUV) * uTint;
    if (uPremul == 1) {
        if (c.a < 0.003) discard;
        fragColor = c;
    } else {
        if (c.a < 0.04) discard;
        fragColor = c;
    }
}
)";

// Beautified 3D Sculpted Starlight-Pearl Hand Shaders (2-Pass Depth-Unified Subsurface Skin)
// Strictly warm champagne-ivory-gold celestial aesthetic — 100% zero neon blue wireframe lines!
static const char* kHandVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;

uniform mat4 uVP;
uniform mat4 uModel;
uniform int uIsBone;           // 1 = tapered bone cylinder, 0 = joint sphere
uniform vec3 uBoneParams;      // x = r0, y = r1, z = boneLen
uniform vec4 uSpherePosRad;    // xyz = center, w = radius

out vec3 vWorldPos;
out vec3 vWorldNormal;

void main() {
    if (uIsBone == 1) {
        float r = mix(uBoneParams.x, uBoneParams.y, aPos.y);
        float len = max(uBoneParams.z, 0.001);
        vec3 localPos = vec3(aPos.x * r, aPos.y * len, aPos.z * r);
        float slope = (uBoneParams.x - uBoneParams.y) / max(len, 0.002);
        vec3 localNorm = normalize(vec3(aNormal.x, slope, aNormal.z));
        vec4 wp = uModel * vec4(localPos, 1.0);
        vWorldPos = wp.xyz;
        vWorldNormal = normalize(mat3(uModel) * localNorm);
        gl_Position = uVP * wp;
    } else {
        vec3 wp = uSpherePosRad.xyz + aPos * uSpherePosRad.w;
        vWorldPos = wp;
        vWorldNormal = normalize(aNormal);
        gl_Position = uVP * vec4(wp, 1.0);
    }
}
)";

static const char* kHandFS = R"(#version 300 es
precision highp float;
in vec3 vWorldPos;
in vec3 vWorldNormal;

uniform int uDepthOnly;
uniform vec3 uEyePos;
uniform vec3 uSunPos;
uniform float uTime;
uniform vec3 uWristPos;
uniform vec3 uForearmDir;
uniform vec3 uPalmPos;
uniform vec3 uPalmNormal;
uniform vec3 uFingerTips[5];
uniform vec3 uPinchPos;
uniform float uPinchGlow;
uniform float uPoseGlow;
uniform float uRestDim;
uniform int uXrayPass;

out vec4 fragColor;

void main() {
    float wristDist = dot(vWorldPos - uWristPos, uForearmDir);
    if (wristDist > 0.024) discard;
    if (uDepthOnly == 1) {
        fragColor = vec4(0.0);
        return;
    }

    float wristFade = 1.0 - smoothstep(0.002, 0.022, wristDist) * 0.72;
    vec3 N = normalize(vWorldNormal);
    vec3 V = normalize(uEyePos - vWorldPos);
    float ndv = clamp(dot(N, V), 0.0, 1.0);
    float fresnel = pow(1.0 - ndv, 2.15);
    float rimFine = pow(1.0 - ndv, 4.2);

    if (uXrayPass == 1) {
        // Subtle architectural X-Ray ghost silhouette ONLY for hand segments passing INSIDE Tokyo skyscrapers!
        float tipX = 0.0;
        for (int i = 0; i < 5; ++i) {
            tipX = max(tipX, smoothstep(0.024, 0.002, distance(vWorldPos, uFingerTips[i])));
        }
        float scanLine = 0.80 + 0.20 * sin(dot(vWorldPos, vec3(0.0, 420.0, 0.0)) - uTime * 7.5);
        vec3 xCol = mix(vec3(0.28, 0.84, 1.00), vec3(1.00, 0.82, 0.46), tipX * 0.65) * scanLine;
        float xAlpha = (0.045 + 0.24 * fresnel + 0.16 * tipX) * wristFade * uRestDim;
        fragColor = vec4(xCol, clamp(xAlpha, 0.0, 0.42));
        return;
    }

    vec3 L_sun = normalize(uSunPos - vWorldPos);
    vec3 L_key = normalize(V + vec3(0.18, 0.55, 0.25));
    float sunDiff = max(dot(N, L_sun), 0.0);
    float wrapSun = clamp(dot(N, L_sun) * 0.5 + 0.5, 0.0, 1.0);
    float keyDiff = max(dot(N, L_key), 0.0);
    vec3 H_key = normalize(L_key + V);
    float spec = pow(max(dot(N, H_key), 0.0), 26.0);

    vec3 cShadow = vec3(0.56, 0.43, 0.30);
    vec3 cBody   = vec3(0.92, 0.78, 0.58);
    vec3 cRim    = vec3(1.00, 0.92, 0.74);
    vec3 cSolar  = vec3(1.00, 0.76, 0.36);

    vec3 col = mix(cShadow, cBody, 0.32 + 0.68 * keyDiff);
    col += cSolar * (wrapSun * 0.22 + sunDiff * 0.18);
    col = mix(col, cRim, fresnel * 0.62);
    col += vec3(1.00, 0.96, 0.86) * (spec * 0.34 + rimFine * 0.30);

    float dPalm = distance(vWorldPos, uPalmPos);
    float innerSide = clamp(dot(N, uPalmNormal) * 0.5 + 0.5, 0.0, 1.0);
    float pulse = 0.88 + 0.12 * sin(uTime * 2.8);
    float palmHeart = exp(-dPalm * 30.0) * (0.45 + 0.55 * innerSide) * pulse * (1.0 + 0.45 * uPoseGlow);
    col += vec3(1.00, 0.84, 0.52) * palmHeart * 0.32;

    float tipGlow = 0.0;
    for (int i = 0; i < 5; ++i) {
        float dt = distance(vWorldPos, uFingerTips[i]);
        tipGlow = max(tipGlow, smoothstep(0.022, 0.002, dt));
    }
    col = mix(col, vec3(1.00, 0.94, 0.80), tipGlow * 0.65);
    col += vec3(1.00, 0.86, 0.55) * (tipGlow * tipGlow) * 0.28;

    float pGlow = exp(-distance(vWorldPos, uPinchPos) * 44.0) * uPinchGlow;
    col += vec3(1.00, 0.88, 0.48) * pGlow * 0.55;

    float alpha = (0.27 + 0.46 * fresnel + 0.22 * tipGlow + 0.12 * palmHeart + 0.20 * pGlow + 0.10 * spec) * wristFade * uRestDim;
    alpha = clamp(alpha, 0.0, 0.88);
    fragColor = vec4(col * mix(0.62, 1.0, uRestDim), alpha);
}
)";

// ============================================================================
// 6DoF Stereo-3D Tokyo Night Cityscape Shader (`SCENE_TOKYO_NIGHT`)
// Features 4K 2x2 Photogrammetry Atlas + Stereoscopic Facade Relief +
// Live 12-Point Bare-Hand Skyscraper Pass-Through Rings & Window Illumination!
// ============================================================================
static const char* kTokyoCityVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;

uniform mat4 uMVP;
uniform mat4 uModel;

out vec3 vLocalPos;
out vec3 vWorldPos;
out vec3 vWorldNormal;
out vec2 vUV;

void main() {
    vLocalPos = aPos;
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vWorldNormal = normalize(mat3(uModel) * aNormal);
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

static const char* kTokyoCityFS = R"(#version 300 es
precision highp float;

in vec3 vLocalPos;
in vec3 vWorldPos;
in vec3 vWorldNormal;
in vec2 vUV;

uniform sampler2D uAtlasTex;
uniform vec3 uEyePos;
uniform vec3 uCityUp;
uniform float uTime;
uniform vec3 uHandPts[12];
uniform float uHandTypes[12]; // 0.0 = fingertip, 1.0 = palm center
uniform int uHandCount;

out vec4 fragColor;

void main() {
    vec3 texRgb = texture(uAtlasTex, vUV).rgb;
    vec3 N = normalize(vWorldNormal);
    vec3 V = normalize(uEyePos - vWorldPos);
    float ndv = clamp(abs(dot(N, V)), 0.0, 1.0);
    float fresnel = pow(1.0 - ndv, 2.6);

    bool isPlinth = (vUV.x > 0.501 && vUV.y > 0.501);
    float lum = dot(texRgb, vec3(0.299, 0.587, 0.114));

    vec3 col;
    if (isPlinth) {
        // Brushed dark obsidian diorama plinth + subtle breathing horizon rim
        float rimPulse = 0.88 + 0.12 * sin(uTime * 2.1);
        col = texRgb * (0.90 + 0.22 * fresnel) * rimPulse;
    } else {
        // Crisp 3D stereoscopic nocturnal relief: sky-hemisphere moonlight + emissive skyscraper windows!
        float skyUp = clamp(dot(N, normalize(uCityUp)) * 0.5 + 0.5, 0.0, 1.0);
        vec3 keyDir = normalize(uCityUp * 0.72 + V * 0.45);
        float keyDiff = clamp(dot(N, keyDir) * 0.5 + 0.5, 0.0, 1.0);

        float litWindowMask = smoothstep(0.22, 0.62, lum);
        float shade = mix(0.84 + 0.22 * keyDiff + 0.08 * skyUp, 1.08, litWindowMask);

        // Subtle nocturnal shimmer on bright high-rise windows & Tokyo Tower lights
        float shimmer = 1.0 + 0.055 * litWindowMask * sin(vLocalPos.x * 190.0 + vLocalPos.z * 170.0 + uTime * 3.4);
        col = texRgb * shade * shimmer;

        // Subtle cool moonlight edge definition on 3D high-rise silhouettes for crisp binocular stereopsis
        float heightFactor = smoothstep(0.008, 0.095, vLocalPos.y);
        col += vec3(0.08, 0.14, 0.24) * fresnel * heightFactor * (1.0 - 0.55 * litWindowMask);
    }

    // Live Bare-Hand Building Pass-Through Illumination (`实现手可以穿过大楼的城市模型`)!
    // Renders crisp 3D holographic intersection rings right where fingers/palms pierce skyscraper walls
    // and warms nearby office windows as the hand passes inside the building volume!
    if (uHandCount > 0 && !isPlinth) {
        float ringGlow = 0.0;
        float auraGlow = 0.0;
        for (int i = 0; i < 12; ++i) {
            if (i >= uHandCount) break;
            float d = distance(vWorldPos, uHandPts[i]);
            bool isPalm = (uHandTypes[i] > 0.5);
            float rShell = isPalm ? 0.038 : 0.0165;
            float wShell = isPalm ? 0.0085 : 0.0052;
            float ring = exp(-pow((d - rShell) / wShell, 2.0));
            float aura = exp(-d * (isPalm ? 24.0 : 38.0));
            ringGlow = max(ringGlow, ring * (isPalm ? 0.72 : 1.0));
            auraGlow = max(auraGlow, aura * (isPalm ? 0.85 : 1.0));
        }
        if (auraGlow > 0.004 || ringGlow > 0.004) {
            float floorScan = 0.65 + 0.35 * smoothstep(0.45, 0.96, sin(vLocalPos.y * 560.0 - uTime * 5.0));
            vec3 winWarm = vec3(1.00, 0.78, 0.40) * auraGlow * (0.30 + 0.75 * lum) * floorScan;
            vec3 holoRing = mix(vec3(0.26, 0.92, 1.00), vec3(1.00, 0.84, 0.44), 0.38) * ringGlow * 0.88;
            col += winWarm + holoRing;
        }
    }

    // XREAL Optical-See-Through Solid Volume Floor: keep city >= RGB(16,19,27) so dark buildings stay 100% solid!
    fragColor = vec4(max(col, vec3(0.063, 0.075, 0.106)), 1.0);
}
)";

static void build_cylinder_mesh(MeshGL* out, int slices) {
    int vcount = (slices + 1) * 2;
    int icount = slices * 6;
    float* verts = (float*)malloc(vcount * 8 * sizeof(float));
    uint16_t* idx = (uint16_t*)malloc(icount * sizeof(uint16_t));

    int vi = 0;
    for (int i = 0; i <= slices; ++i) {
        float u = (float)i / (float)slices;
        float theta = u * 2.0f * 3.14159265f;
        float cx = cosf(theta), sz = sinf(theta);
        // Bottom ring (y = 0)
        verts[vi++] = cx; verts[vi++] = 0.0f; verts[vi++] = sz;
        verts[vi++] = cx; verts[vi++] = 0.0f; verts[vi++] = sz;
        verts[vi++] = u;  verts[vi++] = 0.0f;
        // Top ring (y = 1)
        verts[vi++] = cx; verts[vi++] = 1.0f; verts[vi++] = sz;
        verts[vi++] = cx; verts[vi++] = 0.0f; verts[vi++] = sz;
        verts[vi++] = u;  verts[vi++] = 1.0f;
    }

    int ii = 0;
    for (int i = 0; i < slices; ++i) {
        uint16_t b0 = (uint16_t)(i * 2);
        uint16_t t0 = (uint16_t)(b0 + 1);
        uint16_t b1 = (uint16_t)(b0 + 2);
        uint16_t t1 = (uint16_t)(b0 + 3);
        idx[ii++] = b0; idx[ii++] = t0; idx[ii++] = b1;
        idx[ii++] = b1; idx[ii++] = t0; idx[ii++] = t1;
    }

    glGenVertexArrays(1, &out->vao);
    glGenBuffers(1, &out->vbo);
    glGenBuffers(1, &out->ibo);
    glBindVertexArray(out->vao);
    glBindBuffer(GL_ARRAY_BUFFER, out->vbo);
    glBufferData(GL_ARRAY_BUFFER, vcount * 8 * sizeof(float), verts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, icount * sizeof(uint16_t), idx, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);

    out->index_count = icount;
    free(verts);
    free(idx);
}

// Builds right-handed orthonormal transform with origin at 'a' and +Y axis pointing along (b - a).
static float mat4_from_segment(float* out, Vec3 a, Vec3 b) {
    Vec3 diff = v3_sub(b, a);
    float len = v3_len(diff);
    if (len < 1e-4f) {
        mat4_identity(out);
        return 0.0f;
    }
    Vec3 y_axis = v3_scale(diff, 1.0f / len);
    Vec3 up_ref = (fabsf(y_axis.y) < 0.92f) ? v3(0.0f, 1.0f, 0.0f) : v3(1.0f, 0.0f, 0.0f);
    Vec3 x_axis = v3_norm(v3_cross(up_ref, y_axis));
    Vec3 z_axis = v3_cross(x_axis, y_axis);

    out[0] = x_axis.x; out[4] = y_axis.x; out[8]  = z_axis.x; out[12] = a.x;
    out[1] = x_axis.y; out[5] = y_axis.y; out[9]  = z_axis.y; out[13] = a.y;
    out[2] = x_axis.z; out[6] = y_axis.z; out[10] = z_axis.z; out[14] = a.z;
    out[3] = 0.0f;     out[7] = 0.0f;     out[11] = 0.0f;     out[15] = 1.0f;
    return len;
}

static void build_sphere_mesh(MeshGL* out, int stacks, int slices) {
    int vcount = (stacks + 1) * (slices + 1);
    int icount = stacks * slices * 6;
    float* verts = (float*)malloc(vcount * 8 * sizeof(float));
    uint16_t* idx = (uint16_t*)malloc(icount * sizeof(uint16_t));

    int vi = 0;
    for (int i = 0; i <= stacks; ++i) {
        float v = (float)i / (float)stacks;
        float phi = v * 3.14159265f;
        float sp = sinf(phi), cp = cosf(phi);
        for (int j = 0; j <= slices; ++j) {
            float u = (float)j / (float)slices;
            float theta = u * 2.0f * 3.14159265f;
            float x = sp * cosf(theta);
            float y = cp;
            float z = sp * sinf(theta);
            verts[vi++] = x; verts[vi++] = y; verts[vi++] = z;
            verts[vi++] = x; verts[vi++] = y; verts[vi++] = z;
            verts[vi++] = u; verts[vi++] = v;
        }
    }

    int ii = 0;
    for (int i = 0; i < stacks; ++i) {
        for (int j = 0; j < slices; ++j) {
            uint16_t p0 = (uint16_t)(i * (slices + 1) + j);
            uint16_t p1 = (uint16_t)(p0 + slices + 1);
            idx[ii++] = p0;     idx[ii++] = p1; idx[ii++] = p0 + 1;
            idx[ii++] = p0 + 1; idx[ii++] = p1; idx[ii++] = p1 + 1;
        }
    }

    glGenVertexArrays(1, &out->vao);
    glGenBuffers(1, &out->vbo);
    glGenBuffers(1, &out->ibo);
    glBindVertexArray(out->vao);
    glBindBuffer(GL_ARRAY_BUFFER, out->vbo);
    glBufferData(GL_ARRAY_BUFFER, vcount * 8 * sizeof(float), verts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, icount * sizeof(uint16_t), idx, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);

    out->index_count = icount;
    free(verts);
    free(idx);
}

static void build_sphere_mesh_u32(MeshGL* out, int stacks, int slices) {
    int vcount = (stacks + 1) * (slices + 1);
    int icount = stacks * slices * 6;
    float* verts = (float*)malloc((size_t)vcount * 8u * sizeof(float));
    uint32_t* idx = (uint32_t*)malloc((size_t)icount * sizeof(uint32_t));

    int vi = 0;
    for (int i = 0; i <= stacks; ++i) {
        float v = (float)i / (float)stacks;
        float phi = v * 3.14159265f;
        float sp = sinf(phi), cp = cosf(phi);
        for (int j = 0; j <= slices; ++j) {
            float u = (float)j / (float)slices;
            float theta = u * 2.0f * 3.14159265f;
            float x = sp * cosf(theta);
            float y = cp;
            float z = sp * sinf(theta);
            verts[vi++] = x; verts[vi++] = y; verts[vi++] = z;
            verts[vi++] = x; verts[vi++] = y; verts[vi++] = z;
            verts[vi++] = u; verts[vi++] = v;
        }
    }

    int ii = 0;
    for (int i = 0; i < stacks; ++i) {
        for (int j = 0; j < slices; ++j) {
            uint32_t p0 = (uint32_t)(i * (slices + 1) + j);
            uint32_t p1 = p0 + (uint32_t)(slices + 1);
            idx[ii++] = p0;     idx[ii++] = p1; idx[ii++] = p0 + 1;
            idx[ii++] = p0 + 1; idx[ii++] = p1; idx[ii++] = p1 + 1;
        }
    }

    glGenVertexArrays(1, &out->vao);
    glGenBuffers(1, &out->vbo);
    glGenBuffers(1, &out->ibo);
    glBindVertexArray(out->vao);
    glBindBuffer(GL_ARRAY_BUFFER, out->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)vcount * 8u * sizeof(float)), verts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)((size_t)icount * sizeof(uint32_t)), idx, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);

    out->index_count = icount;
    free(verts);
    free(idx);
}

static void build_ring_mesh(MeshGL* out, float inner_r, float outer_r, int slices) {
    int vcount = (slices + 1) * 2;
    int icount = slices * 6;
    float* verts = (float*)malloc(vcount * 8 * sizeof(float));
    uint16_t* idx = (uint16_t*)malloc(icount * sizeof(uint16_t));

    int vi = 0;
    for (int i = 0; i <= slices; ++i) {
        float u = (float)i / (float)slices;
        float a = u * 2.0f * 3.14159265f;
        float c = cosf(a), s = sinf(a);
        verts[vi++] = c * inner_r; verts[vi++] = 0.0f; verts[vi++] = s * inner_r;
        verts[vi++] = 0.0f;        verts[vi++] = 1.0f; verts[vi++] = 0.0f;
        verts[vi++] = u;           verts[vi++] = 0.0f;
        verts[vi++] = c * outer_r; verts[vi++] = 0.0f; verts[vi++] = s * outer_r;
        verts[vi++] = 0.0f;        verts[vi++] = 1.0f; verts[vi++] = 0.0f;
        verts[vi++] = u;           verts[vi++] = 1.0f;
    }

    int ii = 0;
    for (int i = 0; i < slices; ++i) {
        uint16_t p0 = (uint16_t)(i * 2);
        idx[ii++] = p0;     idx[ii++] = p0 + 1; idx[ii++] = p0 + 2;
        idx[ii++] = p0 + 1; idx[ii++] = p0 + 3; idx[ii++] = p0 + 2;
    }

    glGenVertexArrays(1, &out->vao);
    glGenBuffers(1, &out->vbo);
    glGenBuffers(1, &out->ibo);
    glBindVertexArray(out->vao);
    glBindBuffer(GL_ARRAY_BUFFER, out->vbo);
    glBufferData(GL_ARRAY_BUFFER, vcount * 8 * sizeof(float), verts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, icount * sizeof(uint16_t), idx, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);

    out->index_count = icount;
    free(verts);
    free(idx);
}

static void build_quad_mesh(MeshGL* out) {
    const float verts[] = {
        -0.5f, -0.5f, 0.0f,  0, 0, 1,  0.0f, 1.0f,
         0.5f, -0.5f, 0.0f,  0, 0, 1,  1.0f, 1.0f,
         0.5f,  0.5f, 0.0f,  0, 0, 1,  1.0f, 0.0f,
        -0.5f,  0.5f, 0.0f,  0, 0, 1,  0.0f, 0.0f,
    };
    const uint16_t idx[] = {0, 1, 2, 0, 2, 3};
    glGenVertexArrays(1, &out->vao);
    glGenBuffers(1, &out->vbo);
    glGenBuffers(1, &out->ibo);
    glBindVertexArray(out->vao);
    glBindBuffer(GL_ARRAY_BUFFER, out->vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);
    out->index_count = 6;
}

static bool load_smsh_mesh_from_assets(AAssetManager* mgr, const char* asset_path, MeshGL* out) {
    if (!mgr || !asset_path || !out) return false;
    AAsset* asset = AAssetManager_open(mgr, asset_path, AASSET_MODE_BUFFER);
    if (!asset) {
        LOGE("[EarthLaunch] Failed to open asset: %s", asset_path);
        return false;
    }
    size_t len = (size_t)AAsset_getLength(asset);
    const uint8_t* buf = (const uint8_t*)AAsset_getBuffer(asset);
    if (!buf || len < 16) {
        AAsset_close(asset);
        return false;
    }
    uint32_t hdr[4] = {0};
    memcpy(hdr, buf, 16);
    uint32_t magic = hdr[0], ver = hdr[1], vcount = hdr[2], icount = hdr[3];
    size_t vbytes = (size_t)vcount * 8 * sizeof(float);
    size_t ibytes = (size_t)icount * sizeof(uint32_t);
    if (magic != 0x48534D53u || ver != 1u || vcount == 0 || icount == 0 || (16 + vbytes + ibytes) > len) {
        LOGE("[EarthLaunch] Invalid SMSH header in %s (len=%zu)", asset_path, len);
        AAsset_close(asset);
        return false;
    }

    if (out->vao) { glDeleteVertexArrays(1, &out->vao); out->vao = 0; }
    if (out->vbo) { glDeleteBuffers(1, &out->vbo); out->vbo = 0; }
    if (out->ibo) { glDeleteBuffers(1, &out->ibo); out->ibo = 0; }

    glGenVertexArrays(1, &out->vao);
    glGenBuffers(1, &out->vbo);
    glGenBuffers(1, &out->ibo);
    glBindVertexArray(out->vao);
    glBindBuffer(GL_ARRAY_BUFFER, out->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vbytes, buf + 16, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)ibytes, buf + 16 + vbytes, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);

    out->index_count = (GLsizei)icount;
    AAsset_close(asset);
    LOGI("[EarthLaunch] Loaded %s -> %u verts, %u tris", asset_path, vcount, icount / 3u);
    return true;
}

// Exact 15-vertex, 9-triangle X-Wing Canopy Window Glass Mesh (baked at SCALE = 1.12, Ry(180))
static void build_cockpit_glass_mesh(MeshGL* out) {
    static const float kWinPos[15][3] = {
        { 0.5870f, -0.1189f,  0.2467f}, { 0.4310f,  0.2292f,  0.2166f},
        { 0.3763f, -0.0783f, -0.9426f}, { 0.4133f, -0.1613f, -0.9288f},
        {-0.5874f, -0.1189f,  0.2467f}, {-0.4137f, -0.1613f, -0.9288f},
        {-0.3767f, -0.0783f, -0.9426f}, {-0.4314f,  0.2292f,  0.2166f},
        { 0.2957f, -0.1264f, -1.2381f}, { 0.3556f,  0.2736f,  0.2110f},
        {-0.3560f,  0.2736f,  0.2110f}, {-0.2961f, -0.1264f, -1.2381f},
        {-0.2000f, -0.1522f, -1.3335f}, {-0.0002f, -0.1522f, -1.3346f},
        { 0.1996f, -0.1522f, -1.3335f}
    };
    static const uint32_t kWinIdx[27] = {
        0, 1, 2,   0, 2, 3,     // Right-Side Canopy Glass (右侧玻璃)
        4, 5, 6,   4, 6, 7,     // Left-Side Canopy Glass
        10, 8, 9,  8, 10, 14,   14, 10, 13,  13, 10, 12,  12, 10, 11 // Overhead Canopy Glass
    };
    float verts[15 * 8];
    for (int i = 0; i < 15; ++i) {
        Vec3 n = (i <= 3) ? v3_norm({-0.907f, -0.394f, 0.147f})
               : ((i <= 7) ? v3_norm({ 0.907f, -0.394f, 0.147f})
                           : v3_norm({ 0.000f, -0.964f, 0.265f}));
        verts[i * 8 + 0] = kWinPos[i][0];
        verts[i * 8 + 1] = kWinPos[i][1];
        verts[i * 8 + 2] = kWinPos[i][2];
        verts[i * 8 + 3] = n.x;
        verts[i * 8 + 4] = n.y;
        verts[i * 8 + 5] = n.z;
        verts[i * 8 + 6] = (i <= 3) ? 1.0f : 0.0f;
        verts[i * 8 + 7] = clampf((0.25f - kWinPos[i][2]) / 1.58f, 0.0f, 1.0f);
    }
    if (out->vao) glDeleteVertexArrays(1, &out->vao);
    if (out->vbo) glDeleteBuffers(1, &out->vbo);
    if (out->ibo) glDeleteBuffers(1, &out->ibo);
    glGenVertexArrays(1, &out->vao);
    glGenBuffers(1, &out->vbo);
    glGenBuffers(1, &out->ibo);
    glBindVertexArray(out->vao);
    glBindBuffer(GL_ARRAY_BUFFER, out->vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kWinIdx), kWinIdx, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);
    out->index_count = 27;
}

// Coplanar 16:9 Right-Window Smart-Glass Video Mesh (`贴合玻璃窗 + 严格保持原视频 16:9 完整比例`!)
//   - Lies 5.5mm coplanar on the inner face of Right-Side Canopy Glass (WinV[0..3]), aligned with window slope (+9.19°)
//   - Exact 16:9 dimensions: 35.60 cm x 20.025 cm -> 100% uncropped [0..1]x[0..1] video, 0% stretching, 0% frame overflow!
static void build_right_glass_conformal_video_mesh(MeshGL* out) {
    const Vec3 u_g    = v3_norm({ 0.09611f,  0.14680f,  0.98449f}); // Front -> Rear along glass window centerline
    const Vec3 v_g    = v3_norm({-0.40926f,  0.90742f, -0.09536f}); // Sill  -> Canopy rail perpendicular on glass
    const Vec3 p_cen  = { 0.46735f, -0.00361f, -0.14484f};            // Coplanar on glass, symmetric 2.2cm..6.6cm frame margin!
    const float W_16_9 = 0.35600f;
    const float H_16_9 = W_16_9 * (9.0f / 16.0f);                   // Exact 0.20025m -> strict 16:9!

    const int NU = 8, NV = 6;
    std::vector<float> verts((NU + 1) * (NV + 1) * 8);
    std::vector<uint16_t> idx;
    idx.reserve(NU * NV * 6);

    int vi = 0;
    for (int j = 0; j <= NV; ++j) {
        // [-0.05..1.05] slight coplanar pad ONLY for sci-fi cross-flash spikes; [0..1] = exact 16:9 full video!
        float vf = -0.05f + 1.10f * ((float)j / (float)NV); // 0 = top edge, 1 = bottom edge
        for (int i = 0; i <= NU; ++i) {
            float uf = -0.05f + 1.10f * ((float)i / (float)NU); // 0 = left edge, 1 = right edge
            Vec3 p = v3_add(p_cen,
                     v3_add(v3_scale(u_g, (uf - 0.5f) * W_16_9),
                            v3_scale(v_g, (0.5f - vf) * H_16_9)));
            float u_vid = clampf(uf, 0.0f, 1.0f);
            float v_vid = clampf(vf, 0.0f, 1.0f);

            verts[vi++] = p.x; verts[vi++] = p.y; verts[vi++] = p.z;
            verts[vi++] = uf;  verts[vi++] = vf;  verts[vi++] = 1.0f;
            verts[vi++] = u_vid; verts[vi++] = v_vid;
        }
    }

    for (int j = 0; j < NV; ++j) {
        for (int i = 0; i < NU; ++i) {
            uint16_t a = (uint16_t)(j * (NU + 1) + i);
            uint16_t b = (uint16_t)(a + 1);
            uint16_t c = (uint16_t)(a + (NU + 1) + 1);
            uint16_t d = (uint16_t)(a + (NU + 1));
            idx.push_back(a); idx.push_back(b); idx.push_back(c);
            idx.push_back(a); idx.push_back(c); idx.push_back(d);
        }
    }

    if (out->vao) glDeleteVertexArrays(1, &out->vao);
    if (out->vbo) glDeleteBuffers(1, &out->vbo);
    if (out->ibo) glDeleteBuffers(1, &out->ibo);
    glGenVertexArrays(1, &out->vao);
    glGenBuffers(1, &out->vbo);
    glGenBuffers(1, &out->ibo);
    glBindVertexArray(out->vao);
    glBindBuffer(GL_ARRAY_BUFFER, out->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size() * sizeof(float)), verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size() * sizeof(uint16_t)), idx.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);
    out->index_count = (GLsizei)idx.size();
}

// ============================================================================
// Pre-Baked Hardware 3D Cloud Volume (64x32x64 RGBA8 = 512 KB) & 256x256 Puff Sprite!
// Eliminates 100% of per-pixel Worley/PCG3D/Shadow-Ray ALU loops on the 72Hz GPU!
// ============================================================================
static inline uint32_t pcg_hash_u32(uint32_t v) {
    uint32_t state = v * 747796405u + 2891336453u;
    uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

static inline float phash3_01(int x, int y, int z, int px, int py, int pz, uint32_t salt) {
    int wx = ((x % px) + px) % px;
    int wy = ((y % py) + py) % py;
    int wz = ((z % pz) + pz) % pz;
    uint32_t h = pcg_hash_u32((uint32_t)wx * 73856093u ^ (uint32_t)wy * 19349663u ^ (uint32_t)wz * 83492791u ^ salt);
    return (float)(h >> 8u) * (1.0f / 16777215.0f);
}

static float pnoise3_tile(float x, float y, float z, int px, int py, int pz, uint32_t salt) {
    int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z);
    float fx = x - (float)ix, fy = y - (float)iy, fz = z - (float)iz;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    fz = fz * fz * (3.0f - 2.0f * fz);
    float c000 = phash3_01(ix,     iy,     iz,     px, py, pz, salt);
    float c100 = phash3_01(ix + 1, iy,     iz,     px, py, pz, salt);
    float c010 = phash3_01(ix,     iy + 1, iz,     px, py, pz, salt);
    float c110 = phash3_01(ix + 1, iy + 1, iz,     px, py, pz, salt);
    float c001 = phash3_01(ix,     iy,     iz + 1, px, py, pz, salt);
    float c101 = phash3_01(ix + 1, iy,     iz + 1, px, py, pz, salt);
    float c011 = phash3_01(ix,     iy + 1, iz + 1, px, py, pz, salt);
    float c111 = phash3_01(ix + 1, iy + 1, iz + 1, px, py, pz, salt);
    float x00 = c000 + (c100 - c000) * fx;
    float x10 = c010 + (c110 - c010) * fx;
    float x01 = c001 + (c101 - c001) * fx;
    float x11 = c011 + (c111 - c011) * fx;
    float y0  = x00  + (x10  - x00)  * fy;
    float y1  = x01  + (x11  - x01)  * fy;
    return y0 + (y1 - y0) * fz;
}

// ============================================================================
// 3D Spaceport Base Apron + Distant Green Vegetation & Exposed Natural Earth (`周围先包围一圈发射基地，远处才是绿色植被和裸露土地`)
static float eval_spaceport_height(float x, float z, float* out_veg) {
    float r = sqrtf(x * x + z * z);
    float az = atan2f(x, -z); // 0 = straight ahead (+launch_ahead_w), +pi/2 = right, -pi/2 = left

    const float y_pad = -18.0f;
    // Winding base arterial roads radiating out from the 360-deg launch base ring (R = 250..680m)
    float az_r1 =  0.86f + 0.12f * sinf((r - 220.0f) * 0.011f);
    float az_r2 = -0.94f - 0.11f * sinf((r - 220.0f) * 0.010f);
    float d_ang1 = atan2f(sinf(az - az_r1), cosf(az - az_r1));
    float d_ang2 = atan2f(sinf(az - az_r2), cosf(az - az_r2));
    float road_cut = expf(-powf(d_ang1 * r * (1.0f / 16.0f), 2.0f))
                   + expf(-powf(d_ang2 * r * (1.0f / 16.0f), 2.0f));
    road_cut = clampf(road_cut, 0.0f, 1.0f) * (1.0f - smoothstepf(520.0f, 760.0f, r));

    // Outer launch-base perimeter security embankment at R = 272m (enclosing the entire 360-deg base complex!)
    float berm = 4.2f * expf(-powf((r - 272.0f) * (1.0f / 18.0f), 2.0f)) * (1.0f - 0.85f * road_cut);

    if (r <= 248.0f) {
        if (out_veg) *out_veg = 0.0f;
        return y_pad;
    }

    // Multi-octave non-repeating Perlin + Ridged FBM across [-5.2..+5.2] km
    float ux = (x + 8192.0f) * 0.00105f;
    float uz = (z + 8192.0f) * 0.00105f;
    float n0 = pnoise3_tile(ux,         0.35f, uz,         64,  4, 64,  1301u);
    float n1 = pnoise3_tile(ux * 2.35f, 0.65f, uz * 2.35f, 128, 4, 128, 2411u);
    float n2 = pnoise3_tile(ux * 5.60f, 0.15f, uz * 5.60f, 256, 4, 256, 3517u);
    float n3 = pnoise3_tile(ux * 13.5f, 0.85f, uz * 13.5f, 256, 4, 256, 4621u);

    float ridge0 = 1.0f - fabsf(2.0f * n0 - 1.0f);
    float ridge1 = 1.0f - fabsf(2.0f * n1 - 1.0f);
    float hill_fbm = n0 * 0.38f + ridge0 * ridge0 * 0.30f + ridge1 * 0.18f + n2 * 0.09f + n3 * 0.05f;

    float fwd_pass = expf(-powf(az * 1.45f, 2.0f));
    float az_swell = 1.04f - 0.22f * fwd_pass + 0.10f * sinf(az * 2.0f - 0.55f) + 0.06f * cosf(az * 3.0f + 0.8f);

    // Distant Hills & Exposed Earth/Greenery Basin BEYOND the 360-deg Launch Base (R = 290..5,200m!):
    float w1 = smoothstepf(285.0f, 980.0f,  r);
    float w2 = smoothstepf(820.0f, 2520.0f, r);
    float w3 = smoothstepf(2120.0f, 5050.0f, r);

    float h_hills = w1 * (18.0f + 62.0f * hill_fbm)
                  + w2 * (64.0f + 220.0f * (hill_fbm * 0.76f + ridge0 * 0.24f))
                  + w3 * (130.0f + 335.0f * (ridge0 * 0.52f + hill_fbm * 0.48f));
    h_hills *= az_swell * (1.0f - 0.45f * road_cut);

    if (out_veg) {
        // Patchy biome mask beyond R = 330m so distant hills naturally alternate lush green forest & exposed bare earth/rock!
        float biome_a = pnoise3_tile(ux * 3.8f, 0.48f, uz * 3.8f, 128, 4, 128, 5737u);
        float biome_b = pnoise3_tile(ux * 9.5f, 0.22f, uz * 9.5f, 256, 4, 256, 6841u);
        float dist_gate = smoothstepf(315.0f, 680.0f, r + (biome_a - 0.5f) * 180.0f);
        float patch_mosaic = smoothstepf(0.32f, 0.68f, biome_a * 0.65f + biome_b * 0.35f + 0.06f);
        float veg = dist_gate * patch_mosaic * (1.0f - 0.92f * road_cut);
        *out_veg = clampf(veg, 0.0f, 1.0f);
    }
    return y_pad + berm + h_hills;
}

// ============================================================================
// 360-Degree Encircling White-Grey Aerospace Launch Base Complex (`周围先包围一圈发射基地`, R = 52..245m)
//   - Single static VBO draw call using uMode == 1 white-grey painted civil aerospace PBR!
//   - Includes: Pad Blast-Deflector Walls, 8 Perimeter Floodlight Masts, 4 Cryogenic Pipe-Rack Bridges,
//     Monumental VAB High-Bay Hangar, Launch Control Blockhouses + Twin White Geodesic Radomes,
//     LOX/LH2 Spherical & Cylindrical Cryo Tank Farms, and 360-deg Support Hangars!
// ============================================================================
static void build_launch_base_complex_mesh(MeshGL* out) {
    std::vector<float> verts;
    std::vector<uint32_t> idx;
    verts.reserve(16000 * 8);
    idx.reserve(36000);

    const float y0 = -18.0f;
    auto h_uv = [&](float y) -> float { return clampf((y - y0) * (1.0f / 48.0f), 0.0f, 1.0f); };

    auto push_quad = [&](Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, Vec3 nrm, int mat_id, float sub_f) {
        uint32_t base = (uint32_t)(verts.size() / 8);
        const Vec3 pts[4] = {p0, p1, p2, p3};
        for (int k = 0; k < 4; ++k) {
            verts.push_back(pts[k].x); verts.push_back(pts[k].y); verts.push_back(pts[k].z);
            verts.push_back(nrm.x);    verts.push_back(nrm.y);    verts.push_back(nrm.z);
            verts.push_back(h_uv(pts[k].y));
            verts.push_back((float)mat_id + clampf(sub_f, 0.01f, 0.98f));
        }
        idx.push_back(base + 0); idx.push_back(base + 1); idx.push_back(base + 2);
        idx.push_back(base + 0); idx.push_back(base + 2); idx.push_back(base + 3);
    };

    // Oriented box centered at (cx, y_bot, cz), yaw around +Y, size (sx, sy, sz)
    auto add_obox = [&](float cx, float y_bot, float cz, float sx, float sy, float sz, float yaw, int mat_wall, int mat_roof) {
        float c = cosf(yaw), s = sinf(yaw);
        Vec3 ux = {c, 0.0f, -s};
        Vec3 uz = {s, 0.0f,  c};
        float hx = sx * 0.5f, hz = sz * 0.5f;
        auto pt = [&](float lx, float ly, float lz) -> Vec3 {
            return {cx + ux.x * lx + uz.x * lz, y_bot + ly, cz + ux.z * lx + uz.z * lz};
        };
        Vec3 b00 = pt(-hx, 0, -hz), b10 = pt(hx, 0, -hz), b11 = pt(hx, 0, hz), b01 = pt(-hx, 0, hz);
        Vec3 t00 = pt(-hx, sy, -hz), t10 = pt(hx, sy, -hz), t11 = pt(hx, sy, hz), t01 = pt(-hx, sy, hz);
        push_quad(b01, b11, t11, t01, uz,                    mat_wall, 0.25f); // +Z face
        push_quad(b10, b00, t00, t10, v3_scale(uz, -1.0f),   mat_wall, 0.25f); // -Z face
        push_quad(b11, b10, t10, t11, ux,                    mat_wall, 0.55f); // +X face
        push_quad(b00, b01, t01, t00, v3_scale(ux, -1.0f),   mat_wall, 0.55f); // -X face
        push_quad(t01, t11, t10, t00, {0.0f, 1.0f, 0.0f},    mat_roof, 0.50f); // Roof
    };

    // Vertical cylinder / tapered frustum
    auto add_frustum = [&](float cx, float y_bot, float cz, float r0, float r1, float h, int segs, int mat_id, bool cap_top) {
        uint32_t base = (uint32_t)(verts.size() / 8);
        float slope_y = (r0 - r1) / fmaxf(h, 0.01f);
        for (int i = 0; i <= segs; ++i) {
            float u = (float)i / (float)segs;
            float a = u * 6.2831853f;
            float ca = cosf(a), sa = sinf(a);
            Vec3 n = v3_norm({ca, slope_y, sa});
            verts.push_back(cx + ca * r0); verts.push_back(y_bot);     verts.push_back(cz + sa * r0);
            verts.push_back(n.x);          verts.push_back(n.y);       verts.push_back(n.z);
            verts.push_back(h_uv(y_bot));  verts.push_back((float)mat_id + clampf(u, 0.01f, 0.98f));

            verts.push_back(cx + ca * r1); verts.push_back(y_bot + h); verts.push_back(cz + sa * r1);
            verts.push_back(n.x);          verts.push_back(n.y);       verts.push_back(n.z);
            verts.push_back(h_uv(y_bot + h)); verts.push_back((float)mat_id + clampf(u, 0.01f, 0.98f));
        }
        for (int i = 0; i < segs; ++i) {
            uint32_t k = base + (uint32_t)(i * 2);
            idx.push_back(k); idx.push_back(k + 2); idx.push_back(k + 3);
            idx.push_back(k); idx.push_back(k + 3); idx.push_back(k + 1);
        }
        if (cap_top && r1 > 0.04f) {
            uint32_t c_idx = (uint32_t)(verts.size() / 8);
            verts.push_back(cx); verts.push_back(y_bot + h); verts.push_back(cz);
            verts.push_back(0.0f); verts.push_back(1.0f); verts.push_back(0.0f);
            verts.push_back(h_uv(y_bot + h)); verts.push_back((float)mat_id + 0.5f);
            for (int i = 0; i <= segs; ++i) {
                float a = ((float)i / (float)segs) * 6.2831853f;
                verts.push_back(cx + cosf(a) * r1); verts.push_back(y_bot + h); verts.push_back(cz + sinf(a) * r1);
                verts.push_back(0.0f); verts.push_back(1.0f); verts.push_back(0.0f);
                verts.push_back(h_uv(y_bot + h)); verts.push_back((float)mat_id + 0.5f);
            }
            for (int i = 0; i < segs; ++i) {
                idx.push_back(c_idx); idx.push_back(c_idx + 1 + (uint32_t)(i + 1)); idx.push_back(c_idx + 1 + (uint32_t)i);
            }
        }
    };

    // UV Sphere / Geodesic Radome / Cryogenic Spherical Tank
    auto add_sphere = [&](float cx, float cy, float cz, float rad, int stacks, int slices, int mat_id, float phi_max) {
        uint32_t base = (uint32_t)(verts.size() / 8);
        for (int st = 0; st <= stacks; ++st) {
            float v = (float)st / (float)stacks;
            float phi = v * phi_max;
            float sp = sinf(phi), cp = cosf(phi);
            for (int sl = 0; sl <= slices; ++sl) {
                float u = (float)sl / (float)slices;
                float th = u * 6.2831853f;
                Vec3 n = {sp * cosf(th), cp, sp * sinf(th)};
                Vec3 p = {cx + n.x * rad, cy + n.y * rad, cz + n.z * rad};
                verts.push_back(p.x); verts.push_back(p.y); verts.push_back(p.z);
                verts.push_back(n.x); verts.push_back(n.y); verts.push_back(n.z);
                verts.push_back(h_uv(p.y));
                verts.push_back((float)mat_id + clampf(u, 0.01f, 0.98f));
            }
        }
        for (int st = 0; st < stacks; ++st) {
            for (int sl = 0; sl < slices; ++sl) {
                uint32_t a = base + (uint32_t)(st * (slices + 1) + sl);
                uint32_t b = a + 1;
                uint32_t d = a + (uint32_t)(slices + 1);
                uint32_t c = d + 1;
                idx.push_back(a); idx.push_back(d); idx.push_back(b);
                idx.push_back(b); idx.push_back(d); idx.push_back(c);
            }
        }
    };

    // Helper: Aerospace Hangar / Blockhouse with pilasters, dark observation/bay windows, roof HVAC & optional beacon
    auto add_hangar = [&](float az_deg, float rad_m, float w, float d, float h, bool high_bay, bool has_beacon) {
        float az = az_deg * 3.14159265f / 180.0f;
        float cx = rad_m * sinf(az);
        float cz = -rad_m * cosf(az);
        float yaw = -az; // Face inward toward the launch pad!
        add_obox(cx, y0,        cz, w + 3.0f, 1.4f, d + 3.0f, yaw, 2, 2); // Concrete foundation plinth
        add_obox(cx, y0 + 1.4f, cz, w,        h,    d,        yaw, 0, 2); // Titanium off-white main hull
        add_obox(cx, y0 + 1.4f + h * 0.74f, cz, w + 0.5f, h * 0.14f, d + 0.5f, yaw, 4, 2); // Upper fascia band
        // Structural vertical steel pilasters along front & back walls
        int npil = (w > 30.0f) ? 5 : 3;
        float ca = cosf(yaw), sa = sinf(yaw);
        for (int p = 0; p < npil; ++p) {
            float lx = ((float)p / (float)(npil - 1) - 0.5f) * (w - 3.2f);
            add_obox(cx + ca * lx, y0 + 1.4f, cz - sa * lx, 1.35f, h + 0.3f, d + 0.9f, yaw, 2, 2);
        }
        if (high_bay) {
            // Tall dark vertical assembly bay doors facing the pad + rooftop clerestory monitor
            float fz = d * 0.5f + 0.35f;
            add_obox(cx + sa * fz, y0 + 1.4f, cz + ca * fz, w * 0.42f, h * 0.78f, 0.5f, yaw, 7, 2);
            add_obox(cx, y0 + 1.4f + h, cz, w * 0.56f, 4.2f, d * 0.52f, yaw, 4, 2);
        } else {
            // Anti-glare horizontal observation window ribbon facing the launch pad
            float fz = d * 0.5f + 0.30f;
            add_obox(cx + sa * fz, y0 + 1.4f + h * 0.54f, cz + ca * fz, w * 0.76f, fminf(2.6f, h * 0.20f), 0.45f, yaw, 7, 2);
            add_obox(cx - ca * (w * 0.22f), y0 + 1.4f + h, cz + sa * (w * 0.22f), w * 0.32f, 2.4f, d * 0.36f, yaw, 2, 2);
        }
        if (has_beacon) {
            float top_y = y0 + 1.4f + h + (high_bay ? 4.2f : 2.4f);
            add_frustum(cx, top_y, cz, 0.28f, 0.14f, 5.5f, 8, 5, true);
            add_sphere(cx, top_y + 5.7f, cz, 0.34f, 5, 8, 6, 3.14159f);
        }
    };

    // Helper: White Insulated Cryogenic LOX/LH2 Spherical Tank on 4 Steel Legs
    auto add_cryo_sphere = [&](float cx, float cz, float r_tank) {
        float cy = y0 + r_tank + 3.6f;
        add_obox(cx, y0, cz, r_tank * 1.9f, 0.7f, r_tank * 1.9f, 0.0f, 2, 2);
        for (int k = 0; k < 4; ++k) {
            float a = (float)k * 1.5707963f + 0.785398f;
            add_frustum(cx + cosf(a) * r_tank * 0.72f, y0 + 0.7f, cz + sinf(a) * r_tank * 0.72f,
                        0.42f, 0.36f, r_tank + 2.5f, 8, 2, false);
        }
        add_sphere(cx, cy, cz, r_tank, 10, 16, 3, 3.14159265f);
        add_frustum(cx, cy - 0.35f, cz, r_tank * 1.04f, r_tank * 1.04f, 0.7f, 16, 2, false); // Equatorial ring girder
    };

    // 1) Inner Pad Segmented Blast-Deflector Walls & 8 Perimeter Floodlight/Lightning Masts (R = 60..74m)
    for (int i = 0; i < 12; ++i) {
        float az_deg = -165.0f + (float)i * 30.0f;
        if (fabsf(az_deg - 50.0f) < 12.0f || fabsf(az_deg + 54.0f) < 12.0f) continue; // Gate openings for arterial roads
        float az = az_deg * 3.14159265f / 180.0f;
        float cx = 64.0f * sinf(az), cz = -64.0f * cosf(az);
        add_obox(cx, y0,        cz, 12.5f, 4.2f, 2.8f, -az, 2, 2);
        add_obox(cx, y0 + 4.2f, cz, 12.8f, 1.3f, 3.2f, -az, 4, 2);
    }
    for (int i = 0; i < 8; ++i) {
        float az = (-157.5f + (float)i * 45.0f) * 3.14159265f / 180.0f;
        float mx = 74.0f * sinf(az), mz = -74.0f * cosf(az);
        add_obox(mx, y0, mz, 2.2f, 1.2f, 2.2f, -az, 2, 2);
        add_frustum(mx, y0 + 1.2f, mz, 0.52f, 0.24f, 21.0f, 8, 5, true);
        add_obox(mx, y0 + 18.8f, mz, 3.4f, 1.1f, 0.9f, -az, 1, 2); // Floodlight crossbar
        add_sphere(mx, y0 + 22.4f, mz, 0.28f, 5, 8, 6, 3.14159f);
    }

    // 2) 4 Radial Elevated Cryogenic Propellant Pipe-Rack Bridges (R = 62 -> 152m)
    const float kPipeAzDeg[4] = {-58.0f, -19.0f, 19.0f, 58.0f};
    for (int pi = 0; pi < 4; ++pi) {
        float az = kPipeAzDeg[pi] * 3.14159265f / 180.0f;
        float r_mid = 107.0f, len = 88.0f;
        float cx = r_mid * sinf(az), cz = -r_mid * cosf(az);
        add_obox(cx, y0 + 4.6f, cz, 3.2f, 0.8f, len, -az, 2, 2);   // Steel pipe-bridge deck
        add_obox(cx, y0 + 5.4f, cz, 2.2f, 1.1f, len, -az, 3, 3);   // Insulated white twin cryo-ducts
        for (int b = 0; b < 6; ++b) {
            float rb = 66.0f + (float)b * 16.4f;
            add_obox(rb * sinf(az), y0, -rb * cosf(az), 3.4f, 4.6f, 0.9f, -az, 2, 2);
        }
    }

    // 3) Front-Left Gap (az = -19 deg, R = 160m — framed between Left & Center Signal Towers!):
    //    Launch Control Center + Twin White Geodesic Telemetry Radomes!
    add_hangar(-19.5f, 162.0f, 30.0f, 18.0f, 15.5f, false, true);
    {
        float az1 = -26.5f * 3.14159265f / 180.0f, az2 = -12.5f * 3.14159265f / 180.0f;
        float x1 = 148.0f * sinf(az1), z1 = -148.0f * cosf(az1);
        float x2 = 152.0f * sinf(az2), z2 = -152.0f * cosf(az2);
        add_frustum(x1, y0, z1, 4.2f, 3.8f, 9.5f, 14, 0, true);
        add_sphere(x1, y0 + 13.2f, z1, 5.4f, 10, 16, 1, 2.35f); // Geodesic white radome 1
        add_frustum(x2, y0, z2, 3.4f, 3.1f, 7.8f, 14, 0, true);
        add_sphere(x2, y0 + 10.8f, z2, 4.3f, 10, 16, 1, 2.35f); // Geodesic white radome 2
    }

    // 4) Front-Right Gap (az = +19 deg, R = 156m — framed between Center & Right Signal Towers!):
    //    Range Safety Telemetry Annex + LOX Cryogenic Spherical Tank Farm!
    add_hangar(18.5f, 166.0f, 27.0f, 17.0f, 14.0f, false, true);
    for (int k = 0; k < 3; ++k) {
        float az = (13.0f + (float)k * 5.2f) * 3.14159265f / 180.0f;
        add_cryo_sphere(132.0f * sinf(az), -132.0f * cosf(az), 4.8f);
    }

    // 5) Left Window Sector (az = -44..-112 deg): Monumental VAB High-Bay Assembly Building + Payload Hangars + Cryo Tanks
    add_hangar(-56.0f, 182.0f, 44.0f, 34.0f, 39.0f, true,  true);  // Iconic VAB High-Bay!
    add_hangar(-68.0f, 178.0f, 26.0f, 24.0f, 21.0f, false, false); // VAB Low-Bay transfer wing
    add_hangar(-94.0f, 168.0f, 32.0f, 20.0f, 16.5f, true,  true);  // Payload Processing Facility
    for (int k = 0; k < 3; ++k) {
        float az = (-42.0f - (float)k * 5.5f) * 3.14159265f / 180.0f;
        add_cryo_sphere(136.0f * sinf(az), -136.0f * cosf(az), 5.1f);
    }

    // 6) Right Window Sector (az = +44..+112 deg): Booster Integration Hangar + LH2 Tank Farm + Radome Tower
    add_hangar(58.0f,  174.0f, 38.0f, 25.0f, 24.5f, true,  true);  // Booster Integration Hangar
    add_hangar(82.0f,  166.0f, 28.0f, 19.0f, 15.0f, false, false); // Propellant Conditioning Hall
    add_hangar(106.0f, 172.0f, 30.0f, 20.0f, 16.0f, false, true);
    for (int k = 0; k < 4; ++k) {
        float az = (42.0f + (float)k * 5.0f) * 3.14159265f / 180.0f;
        add_cryo_sphere(130.0f * sinf(az), -130.0f * cosf(az), 4.9f);
    }
    {
        float az = 71.0f * 3.14159265f / 180.0f;
        float rx = 144.0f * sinf(az), rz = -144.0f * cosf(az);
        add_frustum(rx, y0, rz, 3.8f, 3.4f, 10.5f, 14, 0, true);
        add_sphere(rx, y0 + 14.0f, rz, 5.0f, 10, 16, 1, 2.35f);
    }

    // 7) Rear & Flank Perimeter Ring (az = -125..+135 deg) completing full 360-deg Launch Base Enclosure!
    add_hangar(-124.0f, 170.0f, 30.0f, 20.0f, 16.0f, false, true);
    add_hangar(-152.0f, 164.0f, 34.0f, 22.0f, 18.0f, true,  false);
    add_hangar( 180.0f, 168.0f, 36.0f, 22.0f, 19.5f, true,  true);
    add_hangar( 148.0f, 164.0f, 30.0f, 20.0f, 15.5f, false, false);
    add_hangar(   0.5f, 208.0f, 28.0f, 18.0f, 13.5f, false, true); // Distant downrange tracking annex behind center tower

    if (out->vao) glDeleteVertexArrays(1, &out->vao);
    if (out->vbo) glDeleteBuffers(1, &out->vbo);
    if (out->ibo) glDeleteBuffers(1, &out->ibo);
    glGenVertexArrays(1, &out->vao);
    glGenBuffers(1, &out->vbo);
    glGenBuffers(1, &out->ibo);
    glBindVertexArray(out->vao);
    glBindBuffer(GL_ARRAY_BUFFER, out->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size() * sizeof(float)), verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size() * sizeof(uint32_t)), idx.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);
    out->index_count = (GLsizei)idx.size();
    LOGI("[EarthLaunch] Built 360-deg Launch Base Complex -> %zu verts, %zu tris", verts.size() / 8, idx.size() / 3);
}

static void build_spaceport_terrain_mesh(MeshGL* out) {
    const int N_ANG = 144;
    const int N_RAD = 68;
    const int vcount = (N_ANG + 1) * (N_RAD + 1);
    std::vector<float> rads(N_RAD + 1);
    for (int j = 0; j <= N_RAD; ++j) {
        float t = (float)j / (float)N_RAD;
        if (t <= 0.35f) {
            float u = t / 0.35f;
            rads[j] = 16.0f + u * u * 244.0f; // 16m .. 260m fine foreground resolution
        } else {
            float u = (t - 0.35f) / 0.65f;
            rads[j] = 260.0f * powf(5200.0f / 260.0f, u); // 260m .. 5200m geometric mid/far rings
        }
    }

    std::vector<float> verts((size_t)vcount * 8u);
    std::vector<uint16_t> idx;
    idx.reserve((size_t)(N_ANG * N_RAD * 6));

    int vi = 0;
    for (int j = 0; j <= N_RAD; ++j) {
        float r = rads[j];
        float eps = fmaxf(1.6f, r * 0.014f);
        for (int i = 0; i <= N_ANG; ++i) {
            int ii_wrap = (i == N_ANG) ? 0 : i; // Exact bit-identical seam closure at 0 == 2*pi!
            float theta = ((float)ii_wrap / (float)N_ANG) * 6.283185307f;
            float x = r * sinf(theta);
            float z = -r * cosf(theta);

            float veg = 0.0f;
            float y  = eval_spaceport_height(x, z, &veg);
            float xp = eval_spaceport_height(x + eps, z, nullptr);
            float xm = eval_spaceport_height(x - eps, z, nullptr);
            float zp = eval_spaceport_height(x, z + eps, nullptr);
            float zm = eval_spaceport_height(x, z - eps, nullptr);

            Vec3 nrm = v3_norm({-(xp - xm), 2.0f * eps, -(zp - zm)});
            float h_avg = 0.25f * (xp + xm + zp + zm);
            float valley_ao = clampf(0.86f + (y - h_avg) * (0.32f / eps), 0.62f, 1.06f);

            verts[vi++] = x;   verts[vi++] = y;         verts[vi++] = z;
            verts[vi++] = nrm.x; verts[vi++] = nrm.y;   verts[vi++] = nrm.z;
            verts[vi++] = veg; verts[vi++] = valley_ao;
        }
    }

    for (int j = 0; j < N_RAD; ++j) {
        for (int i = 0; i < N_ANG; ++i) {
            uint16_t a = (uint16_t)(j * (N_ANG + 1) + i);
            uint16_t b = (uint16_t)(a + 1);
            uint16_t c = (uint16_t)(a + (N_ANG + 1) + 1);
            uint16_t d = (uint16_t)(a + (N_ANG + 1));
            idx.push_back(a); idx.push_back(d); idx.push_back(b);
            idx.push_back(b); idx.push_back(d); idx.push_back(c);
        }
    }

    if (out->vao) glDeleteVertexArrays(1, &out->vao);
    if (out->vbo) glDeleteBuffers(1, &out->vbo);
    if (out->ibo) glDeleteBuffers(1, &out->ibo);
    glGenVertexArrays(1, &out->vao);
    glGenBuffers(1, &out->vbo);
    glGenBuffers(1, &out->ibo);
    glBindVertexArray(out->vao);
    glBindBuffer(GL_ARRAY_BUFFER, out->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size() * sizeof(float)), verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size() * sizeof(uint16_t)), idx.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);
    out->index_count = (GLsizei)idx.size();
}

static void build_launch_cloud_textures() {
    // 1. Seamless Tileable 64 x 32 x 64 Continuous Stratified Vapor/Fog Volume (ZERO cellular Worley lumps!)
    const int NX = 64, NY = 32, NZ = 64;
    const int totalVox = NX * NY * NZ;
    std::vector<float> stratusArr(totalVox, 0.0f);
    std::vector<float> wispArr(totalVox, 0.0f);
    std::vector<float> curlArr(totalVox, 0.0f);
    std::vector<float> extArr(totalVox, 0.0f);

    for (int iz = 0; iz < NZ; ++iz) {
        float w = ((float)iz + 0.5f) * (1.0f / (float)NZ);
        for (int iy = 0; iy < NY; ++iy) {
            float v = ((float)iy + 0.5f) * (1.0f / (float)NY);
            for (int ix = 0; ix < NX; ++ix) {
                float u = ((float)ix + 0.5f) * (1.0f / (float)NX);
                int idx = (iz * NY + iy) * NX + ix;

                // Smooth horizontal wind-advection warp so mist flows in natural atmospheric currents (never grid-aligned!)
                float wx = (pnoise3_tile(u * 2.0f, v * 1.0f, w * 2.0f, 2, 1, 2, 17u) - 0.5f) * 0.16f;
                float wz = (pnoise3_tile(u * 2.0f, v * 1.0f, w * 2.0f, 2, 1, 2, 43u) - 0.5f) * 0.16f;
                float uw = u + wx, ww = w + wz;

                // Horizontally-stratified (3:1 XZ:Y) continuous multi-octave Perlin fog/stratus density
                float n0 = pnoise3_tile(uw * 2.0f, v * 1.0f, ww * 2.0f, 2, 1, 2, 101u);
                float n1 = pnoise3_tile(uw * 4.0f, v * 2.0f, ww * 4.0f, 4, 2, 4, 211u);
                float n2 = pnoise3_tile(uw * 8.0f, v * 4.0f, ww * 8.0f, 8, 4, 8, 307u);
                float stratus = clampf(n0 * 0.54f + n1 * 0.30f + n2 * 0.16f, 0.0f, 1.0f);

                // Fine wind-sheared silky mist filaments
                float f0 = pnoise3_tile(uw * 6.0f + v * 0.35f,  v * 3.0f, ww * 6.0f,  6,  3, 6,  409u);
                float f1 = pnoise3_tile(u  * 12.0f + v * 0.55f, v * 6.0f, w  * 12.0f, 12, 6, 12, 503u);
                float f2 = pnoise3_tile(u  * 20.0f,             v * 10.0f, w * 20.0f, 20, 10, 20, 613u);
                float wisp = clampf(f0 * 0.50f + f1 * 0.32f + f2 * 0.18f, 0.0f, 1.0f);

                float curl = pnoise3_tile(u * 10.0f, v * 8.0f, w * 10.0f, 10, 8, 10, 719u);

                // Smooth vertical condensation profile for optical solar scatter baking
                float vBell = sinf(clampf(v, 0.0f, 1.0f) * 3.14159265f);
                float ext   = smoothstepf(0.22f, 0.78f, stratus * 0.72f + wisp * 0.28f) * vBell;

                stratusArr[idx] = stratus;
                wispArr[idx]    = wisp;
                curlArr[idx]    = curl;
                extArr[idx]     = ext;
            }
        }
    }

    auto sampleExt = [&](float u, float v, float w) -> float {
        if (v <= 0.0f || v >= 1.0f) return 0.0f;
        int x = ((int)floorf(u * NX) % NX + NX) % NX;
        int y = std::clamp((int)(v * NY), 0, NY - 1);
        int z = ((int)floorf(w * NZ) % NZ + NZ) % NZ;
        return extArr[(z * NY + y) * NX + x];
    };

    std::vector<uint8_t> voxRGBA(totalVox * 4);
    const float su = 0.032f, sv = 0.072f, sw = 0.026f;
    for (int iz = 0; iz < NZ; ++iz) {
        float w = ((float)iz + 0.5f) * (1.0f / (float)NZ);
        for (int iy = 0; iy < NY; ++iy) {
            float v = ((float)iy + 0.5f) * (1.0f / (float)NY);
            for (int ix = 0; ix < NX; ++ix) {
                float u = ((float)ix + 0.5f) * (1.0f / (float)NX);
                int idx = (iz * NY + iy) * NX + ix;
                float e0 = extArr[idx];
                float e1 = sampleExt(u + su * 1.2f, v + sv * 1.2f, w + sw * 1.2f);
                float e2 = sampleExt(u + su * 2.8f, v + sv * 2.8f, w + sw * 2.8f);
                float e3 = sampleExt(u + su * 5.0f, v + sv * 5.0f, w + sw * 5.0f);
                float tau = e0 * 0.20f + e1 * 0.35f + e2 * 0.45f + e3 * 0.55f;
                // Multiple-scattering cloud-fog transmittance (high diffuse floor so dense fog stays luminous, never muddy!)
                float trans = clampf(0.32f + 0.68f * (0.58f * expf(-tau * 1.25f) + 0.42f * expf(-tau * 0.35f)), 0.0f, 1.0f);

                voxRGBA[idx * 4 + 0] = (uint8_t)clampf(stratusArr[idx] * 255.0f, 0.0f, 255.0f);
                voxRGBA[idx * 4 + 1] = (uint8_t)clampf(wispArr[idx]    * 255.0f, 0.0f, 255.0f);
                voxRGBA[idx * 4 + 2] = (uint8_t)clampf(trans           * 255.0f, 0.0f, 255.0f);
                voxRGBA[idx * 4 + 3] = (uint8_t)clampf(curlArr[idx]    * 255.0f, 0.0f, 255.0f);
            }
        }
    }

    if (g_launch_cloud_vol_tex) glDeleteTextures(1, &g_launch_cloud_vol_tex);
    glGenTextures(1, &g_launch_cloud_vol_tex);
    glBindTexture(GL_TEXTURE_3D, g_launch_cloud_vol_tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, NX, NY, NZ, 0, GL_RGBA, GL_UNSIGNED_BYTE, voxRGBA.data());
    glGenerateMipmap(GL_TEXTURE_3D);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
    glBindTexture(GL_TEXTURE_3D, 0);

    // 2. Pre-Baked 192 x 192 Seamless Gaussian-Anisotropic Vapor Veil (ZERO round lobes -> pure flowing fog!)
    const int PSZ = 192;
    std::vector<float> veilField(PSZ * PSZ, 0.0f);
    std::vector<float> veilWisp(PSZ * PSZ, 0.0f);
    for (int py = 0; py < PSZ; ++py) {
        float y = ((float)py + 0.5f) / (float)PSZ * 2.0f - 1.0f;
        for (int px = 0; px < PSZ; ++px) {
            float x = ((float)px + 0.5f) / (float)PSZ * 2.0f - 1.0f;
            // Smooth elliptical Gaussian envelope reaching exact 0.0 well before quad border -> zero visible edges!
            float r2 = x * x * 1.05f + y * y * 1.35f;
            if (r2 >= 0.96f) continue;
            float gauss = expf(-r2 * 3.35f) * smoothstepf(0.96f, 0.52f, r2);

            float u2 = x * 0.5f + 0.5f, v2 = y * 0.5f + 0.5f;
            float m1 = pnoise3_tile(u2 * 3.0f, v2 * 2.0f, 0.25f, 6,  4, 4, 823u);
            float m2 = pnoise3_tile(u2 * 7.0f, v2 * 4.0f, 0.65f, 14, 8, 4, 919u);
            float wisp = m1 * 0.64f + m2 * 0.36f;
            veilField[py * PSZ + px] = gauss * (0.52f + 0.48f * smoothstepf(0.18f, 0.82f, wisp));
            veilWisp[py * PSZ + px]  = wisp;
        }
    }

    std::vector<uint8_t> puffRGBA(PSZ * PSZ * 4, 0);
    for (int py = 0; py < PSZ; ++py) {
        float y = ((float)py + 0.5f) / (float)PSZ * 2.0f - 1.0f;
        for (int px = 0; px < PSZ; ++px) {
            float x = ((float)px + 0.5f) / (float)PSZ * 2.0f - 1.0f;
            int idx = py * PSZ + px;
            float dens = veilField[idx];
            float nx = clampf(x * 0.35f, -1.0f, 1.0f);
            float ny = clampf(y * 0.45f + 0.20f, -1.0f, 1.0f);
            float softShade = clampf(0.45f + 0.55f * veilWisp[idx], 0.0f, 1.0f);
            puffRGBA[idx * 4 + 0] = (uint8_t)clampf(dens * 255.0f, 0.0f, 255.0f);
            puffRGBA[idx * 4 + 1] = (uint8_t)clampf((nx * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f);
            puffRGBA[idx * 4 + 2] = (uint8_t)clampf((ny * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f);
            puffRGBA[idx * 4 + 3] = (uint8_t)clampf(softShade * 255.0f, 0.0f, 255.0f);
        }
    }

    if (g_launch_puff_tex) glDeleteTextures(1, &g_launch_puff_tex);
    glGenTextures(1, &g_launch_puff_tex);
    glBindTexture(GL_TEXTURE_2D, g_launch_puff_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, PSZ, PSZ, 0, GL_RGBA, GL_UNSIGNED_BYTE, puffRGBA.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
}

static const char* kLaunchSkyVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
out vec2 vNDC;
void main() {
    vNDC = aPos.xy * 2.0;
    // Far plane z_ndc = +1.0 -> hardware Early-Z skips 100% of Cockpit, Tower & Opaque Earth pixels!
    gl_Position = vec4(vNDC, 1.0, 1.0);
}
)";

#ifdef BEAM_PRO_EDITION
static const char* kLaunchSkyFS = R"(#version 300 es
precision mediump float;
in vec2 vNDC;

uniform sampler3D uCloudVolTex;
uniform vec3 uCamRight;
uniform vec3 uCamUp;
uniform vec3 uCamFwd;
uniform vec4 uFovTan;
uniform vec3 uLaunchRight;
uniform vec3 uWorldZenith;
uniform vec3 uLaunchAhead;
uniform vec3 uSunDir;
uniform float uTime;
uniform float uShipAltM;
uniform float uDayExposure;
uniform float uSpaceBlend;
uniform float uRedBurst;
uniform float uFlameGlow;
uniform float uSteamDensity;
uniform float uSmokePhase;
uniform float uOmsBluePulse;

out vec4 fragColor;

void main() {
    vec2 uv = vNDC * 0.5 + 0.5;
    float vx = mix(uFovTan.x, uFovTan.y, uv.x);
    float vy = mix(uFovTan.z, uFovTan.w, uv.y);
    vec3 d = normalize(uCamFwd + uCamRight * vx + uCamUp * vy);
    vec3 Z = normalize(uWorldZenith);
    vec3 S = normalize(uSunDir);
    vec3 X_p = normalize(uLaunchRight);
    vec3 F_p = normalize(uLaunchAhead);
    vec3 dPad = normalize(vec3(dot(d, X_p), dot(d, Z), dot(d, F_p)));
    vec3 sPad = normalize(mix(normalize(vec3(dot(S, X_p), dot(S, Z), dot(S, F_p))),
                              normalize(vec3(0.66, 0.53, 0.53)), 0.65));

    float elev = dPad.y;
    float altKm = uShipAltM * 0.001;
    float sunDot = clamp(dot(dPad, sPad), 0.0, 1.0);

    float tropoKeep = 1.0 - smoothstep(0.02, 0.50, uSpaceBlend);
    float stratGlow = smoothstep(0.03, 0.44, uSpaceBlend) * (1.0 - smoothstep(0.56, 0.98, uSpaceBlend));
    float mesoLimb  = smoothstep(0.28, 0.74, uSpaceBlend) * (1.0 - smoothstep(0.86, 1.00, uSpaceBlend));
    float atmTotal  = 1.0 - smoothstep(0.20, 0.98, uSpaceBlend);

    float hCurve = clamp(elev * 0.88 + 0.14, 0.0, 1.0);
    vec3 dayZenith  = vec3(0.056, 0.248, 0.688) * uDayExposure;
    vec3 dayMid     = vec3(0.162, 0.495, 0.908) * uDayExposure;
    vec3 dayHorizon = vec3(0.545, 0.790, 0.985) * uDayExposure;
    vec3 tropoSky   = mix(dayHorizon, mix(dayMid, dayZenith, smoothstep(0.16, 0.88, hCurve)), smoothstep(0.0, 0.40, hCurve));
    vec3 belowHaze  = mix(vec3(0.40, 0.66, 0.93), dayHorizon, smoothstep(-0.38, 0.04, elev)) * uDayExposure;
    tropoSky = mix(belowHaze, tropoSky, smoothstep(-0.14, 0.06, elev));

    float bandStrat = exp(-((elev + 0.035) * (elev + 0.035)) * 17.6);
    vec3 stratSky   = mix(vec3(0.012, 0.038, 0.140), vec3(0.065, 0.225, 0.585), smoothstep(0.62, -0.08, elev))
                    + vec3(0.16, 0.48, 0.92) * bandStrat * 0.82;
    float bandMeso  = exp(-((elev + 0.055) * (elev + 0.055)) * 42.0);
    vec3 mesoSky    = vec3(0.004, 0.012, 0.045) * smoothstep(0.50, -0.16, elev)
                    + vec3(0.12, 0.42, 0.88) * bandMeso * 0.72;

    vec3 col = tropoSky * tropoKeep + stratSky * stratGlow * 0.95 + mesoSky * mesoLimb;
    float s2 = sunDot * sunDot;
    col += vec3(1.00, 0.94, 0.82) * (s2 * s2 * s2) * 0.28 * atmTotal * uDayExposure;

    float cloudVis = 1.0 - smoothstep(26.0, 62.0, altKm);
    if (cloudVis > 0.01) {
        // 1-fetch Liftoff Smoke (0..0.95km)
        if (uSteamDensity > 0.01 && altKm < 0.95) {
            float burst = smoothstep(0.50, 0.94, uSteamDensity);
            float hPadRel = clamp(1.0 - altKm * 1.30, 0.0, 1.0);
            float plumeH  = 1.0 - smoothstep(mix(-0.02, 0.28, burst), mix(0.18, 0.92, burst), elev);
            if (plumeH > 0.01) {
                float wy = 0.50 + 0.38 * sin((elev * 1.15 - uSmokePhase * 0.095) * 3.14159);
                vec4 vp1 = textureLod(uCloudVolTex, vec3(dPad.x * 0.78 - uSmokePhase * 0.028, wy, dPad.z * 0.78 + uSmokePhase * 0.022), 0.5);
                float billow = smoothstep(0.32, 0.68, vp1.r * 0.62 + vp1.g * 0.38);
                float aLow = clamp(1.0 - exp(-uSteamDensity * hPadRel * plumeH * mix(0.9, 3.6, burst) * (0.45 + billow)), 0.0, mix(0.62, 0.985, burst));
                vec3 cLow = mix(vec3(0.46, 0.55, 0.68), vec3(0.97, 0.97, 0.96), billow) * uDayExposure;
                cLow += (vec3(0.95, 0.30, 0.06) * uRedBurst + vec3(0.88, 0.45, 0.12) * uFlameGlow) * smoothstep(0.38, -0.45, elev) * 0.65;
                col = mix(col, clamp(cLow, 0.0, 1.0), aLow);
            }
        }
        // Single-fetch Stratus Sheet + Cloud-Pass Immersion (1.25..12km -> ZERO 6-step raymarch!)
        float deckBuild = smoothstep(1.25, 2.20, altKm) * (1.0 - smoothstep(5.0, 12.5, altKm));
        float effElev = elev - 0.0045 * sqrt(max(0.0, altKm - 4.9));
        float sPlane = (3.55 - (altKm + 0.028)) / (abs(effElev) < 0.03 ? (effElev < 0.0 ? -0.03 : 0.03) : effElev);
        if (sPlane > 0.03 && sPlane < 58.0 && deckBuild > 0.01) {
            vec2 pXZ = dPad.xz * sPlane;
            vec4 vox = textureLod(uCloudVolTex, vec3(pXZ.x * 0.085 + uTime * 0.007, 0.52, pXZ.y * 0.085 + uTime * 0.005), clamp(sPlane * 0.06, 0.0, 2.4));
            float dens = smoothstep(0.35, 0.70, vox.r * 0.68 + vox.g * 0.32) * deckBuild * exp(-sPlane * 0.022);
            vec3 cCloud = mix(vec3(0.58, 0.72, 0.90), vec3(1.02, 1.00, 0.98), smoothstep(0.25, 0.85, vox.b)) * uDayExposure;
            col = mix(col, cCloud, clamp(dens * 0.88 * cloudVis, 0.0, 0.90));
        }
        float immEnv = smoothstep(1.90, 2.55, altKm) * (1.0 - smoothstep(4.35, 5.20, altKm));
        if (immEnv > 0.01) {
            float fy = 0.50 + 0.40 * sin((altKm * 0.95 - dPad.y * 0.45) * 3.14159);
            vec4 vf = textureLod(uCloudVolTex, vec3(dPad.x * 0.75 + uTime * 0.022, fy, dPad.z * 0.75 - uTime * 0.016), 0.5);
            float wv = smoothstep(0.34, 0.68, vf.r * 0.65 + vf.g * 0.35);
            vec3 cImm = mix(vec3(0.52, 0.68, 0.86), vec3(0.98, 0.99, 1.00), wv) * uDayExposure
                      + (vec3(1.10, 0.28, 0.06) * uRedBurst + vec3(0.90, 0.46, 0.12) * uFlameGlow) * 0.45;
            col = mix(col, clamp(cImm, 0.0, 1.0), clamp(immEnv * (0.58 + 0.38 * wv) * cloudVis, 0.0, 0.94));
        }
    }

    if (uRedBurst > 0.004 || uFlameGlow > 0.004) {
        float smokeShield = 1.0 - 0.82 * smoothstep(0.55, 0.92, uSteamDensity) * (1.0 - smoothstep(0.18, 0.38, altKm));
        float underSpread = smoothstep(0.88, -0.45, elev);
        col += (vec3(0.95, 0.18, 0.04) * uRedBurst + vec3(0.95, 0.48, 0.12) * uFlameGlow) * smokeShield * underSpread * 0.58;
    }
    if (uOmsBluePulse > 0.004) {
        col += vec3(0.45, 0.82, 1.00) * uOmsBluePulse * (0.25 + 0.45 * (1.0 - smoothstep(-0.08, 0.72, elev)));
    }
    fragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
)";
#else
static const char* kLaunchSkyFS = R"(#version 300 es
precision highp float;
in vec2 vNDC;

uniform sampler3D uCloudVolTex;
uniform vec3 uCamRight;
uniform vec3 uCamUp;
uniform vec3 uCamFwd;
uniform vec4 uFovTan;
uniform vec3 uLaunchRight;
uniform vec3 uWorldZenith;
uniform vec3 uLaunchAhead;
uniform vec3 uSunDir;
uniform float uTime;
uniform float uShipAltM;
uniform float uDayExposure;
uniform float uSpaceBlend;
uniform float uRedBurst;
uniform float uFlameGlow;
uniform float uSteamDensity;
uniform float uSmokePhase;
uniform float uOmsBluePulse;

out vec4 fragColor;

float hgPhase(float cosTheta, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (4.0 * 3.14159265 * pow(max(1.0 + g2 - 2.0 * g * cosTheta, 0.02), 1.5));
}

// Continuous Stratified Atmospheric Cloud-Fog Density (ZERO cellular blocks, ZERO raymarch stripes, rich natural mist depth!)
float sampleStratusFogLayer(vec3 pKm, float hNorm, float tSec, float distKm, float deckBuild, out float sunTrans, out float mistGrad) {
    float lod = clamp(distKm * 0.048, 0.0, 2.6);
    vec2 windA = vec2(tSec * 0.0075, tSec * 0.0050);
    vec2 windB = vec2(-tSec * 0.0115, tSec * 0.0088);
    vec3 uvwA  = vec3(pKm.x * 0.078 + windA.x, clamp(hNorm, 0.03, 0.97), pKm.z * 0.078 + windA.y);
    vec4 voxA  = textureLod(uCloudVolTex, uvwA, lod);

    vec3 uvwB  = vec3(pKm.x * 0.195 + windB.x, clamp(hNorm * 1.20 - 0.08, 0.03, 0.97), pKm.z * 0.195 + windB.y);
    vec4 voxB  = textureLod(uCloudVolTex, uvwB, lod + 0.30);

    // Remap CLT-centered Perlin sum [0.34..0.68] -> full continuous [0..1] undulating fog banks & misty hollows!
    float macro = voxA.r * 0.64 + voxB.r * 0.36;
    float fine  = mix(voxA.g, voxA.g * 0.52 + voxB.g * 0.48, exp(-distKm * 0.065));
    float vertProfile = pow(sin(clamp(hNorm, 0.0, 1.0) * 3.14159265), 0.72);

    float rawField = macro * 0.76 + fine * 0.24;
    // Below 1.25 km: light scattered wisps (~18%) in clear azure sky;
    // Inside [2.2..4.9 km]: continuous dense cloud-fog;
    // Above 5.0 km: clouds part naturally so looking down NEVER looks like white Antarctica — revealing lush green Asia!
    float fairWisps = smoothstep(0.56, 0.76, rawField) * 0.22;
    float fullSea   = 0.10 + 0.90 * smoothstep(0.33, 0.68, rawField);
    float dens = mix(fairWisps, fullSea, deckBuild) * vertProfile;

    sunTrans = clamp((voxA.b * 0.68 + voxB.b * 0.32 - 0.32) * 1.47, 0.08, 1.0);
    mistGrad = clamp((voxB.r - voxA.r) * 2.2 + fine * 0.65 + 0.20, 0.0, 1.0);
    return dens;
}

void main() {
    vec2 uv = vNDC * 0.5 + 0.5;
    float vx = mix(uFovTan.x, uFovTan.y, uv.x);
    float vy = mix(uFovTan.z, uFovTan.w, uv.y);
    vec3 d = normalize(uCamFwd + uCamRight * vx + uCamUp * vy);
    vec3 Z = normalize(uWorldZenith);
    vec3 S = normalize(uSunDir);

    vec3 X_p = normalize(uLaunchRight);
    vec3 F_p = normalize(uLaunchAhead);
    vec3 dPad = normalize(vec3(dot(d, X_p), dot(d, Z), dot(d, F_p)));
    vec3 sPadRaw = normalize(vec3(dot(S, X_p), dot(S, Z), dot(S, F_p)));
    vec3 sPad = normalize(mix(sPadRaw, normalize(vec3(0.66, 0.53, 0.53)), 0.65));

    float elev = dPad.y;
    float altKm = uShipAltM * 0.001;
    float sunDot = clamp(dot(dPad, sPad), 0.0, 1.0);

    // 1. Crisp Clear Vibrant Azure Sky (`蔚蓝的天空`, 0 km Pad -> 165 km LEO)
    float tropoKeep = 1.0 - smoothstep(0.02, 0.50, uSpaceBlend);
    float stratGlow = smoothstep(0.03, 0.44, uSpaceBlend) * (1.0 - smoothstep(0.56, 0.98, uSpaceBlend));
    float mesoLimb  = smoothstep(0.28, 0.74, uSpaceBlend) * (1.0 - smoothstep(0.86, 1.00, uSpaceBlend));
    float atmTotal  = 1.0 - smoothstep(0.20, 0.98, uSpaceBlend);

    float hCurve = clamp(elev * 0.88 + 0.14, 0.0, 1.0);
    vec3 dayZenith  = vec3(0.056, 0.248, 0.688) * uDayExposure;
    vec3 dayMid     = vec3(0.162, 0.495, 0.908) * uDayExposure;
    vec3 dayHorizon = vec3(0.545, 0.790, 0.985) * uDayExposure;
    vec3 tropoSky   = mix(dayHorizon, mix(dayMid, dayZenith, smoothstep(0.16, 0.88, hCurve)), smoothstep(0.0, 0.40, hCurve));
    vec3 belowHaze  = mix(vec3(0.40, 0.66, 0.93), dayHorizon, smoothstep(-0.38, 0.04, elev)) * uDayExposure;
    tropoSky = mix(belowHaze, tropoSky, smoothstep(-0.14, 0.06, elev));

    float bandStrat = exp(-pow((elev + 0.035) * 4.2, 2.0));
    vec3 stratSky   = mix(vec3(0.012, 0.038, 0.140), vec3(0.065, 0.225, 0.585), smoothstep(0.62, -0.08, elev))
                    + vec3(0.16, 0.48, 0.92) * bandStrat * 0.82;

    float bandMeso  = exp(-pow((elev + 0.055) * 6.5, 2.0));
    vec3 mesoSky    = vec3(0.004, 0.012, 0.045) * smoothstep(0.50, -0.16, elev)
                    + vec3(0.12, 0.42, 0.88) * bandMeso * 0.72;

    vec3 col = tropoSky * tropoKeep + stratSky * stratGlow * 0.95 + mesoSky * mesoLimb;
    col += vec3(1.00, 0.94, 0.82) * pow(sunDot, 7.5) * 0.28 * atmTotal * uDayExposure;

    // 2. 5-Stage Atmospheric Cloud & Jet-Mist System:
    //    Stage 1 (0..13.1s): 0% pad mist, vibrant azure sky | Stage 2 (13.2..53.5s): Rocket-jet mist (`云雾缭绕`)
    //    Stage 3 (55.5..64s): Clear high-climb azure sky    | Stage 4 (65..71.8s): Dense cloud-fog pass (`穿越云层`)
    float cloudVis = 1.0 - smoothstep(26.0, 66.0, altKm);
    if (cloudVis > 0.005) {
        vec3 camKm = vec3(0.0, altKm + 0.028, 0.0);
        float cosSun = dot(dPad, sPad);
        float phase = clamp(mix(hgPhase(cosSun, 0.58), hgPhase(cosSun, -0.25), 0.38) * 1.65, 0.28, 2.55);

        vec3 sunLightCol = mix(vec3(1.06, 1.01, 0.97), vec3(1.05, 0.87, 0.70), smoothstep(0.55, 0.92, uSpaceBlend)) * uDayExposure;
        vec3 skyAmbCol   = mix(vec3(0.46, 0.62, 0.82), vec3(0.24, 0.38, 0.60), smoothstep(0.0, 0.7, uSpaceBlend)) * uDayExposure;
        vec3 fireGlowCol = vec3(1.45, 0.32, 0.07) * uRedBurst + vec3(1.15, 0.56, 0.14) * uFlameGlow;

        vec3  L_acc = vec3(0.0);
        float T_acc = 1.0;
        float ignRaw = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
        float ign = 0.25 + 0.50 * ignRaw;

        // (2A) Pre-Flight Ground Cryo-Mist + Massive 360-deg Liftoff Rocket Exhaust Smoke Plume (`爆发的大量浓烟`!)
        if (uSteamDensity > 0.004 && altKm < 0.95 && elev > mix(-0.42, -0.98, smoothstep(0.55, 0.92, uSteamDensity))) {
            float burst = smoothstep(0.50, 0.94, uSteamDensity);
            float hPadRel = clamp(1.0 - altKm * 1.30, 0.0, 1.0);
            float topCap  = mix(0.18, 0.92, burst);
            float plumeHeight = 1.0 - smoothstep(mix(-0.02, 0.28, burst), topCap, elev);
            // Monotonic uSmokePhase + continuous sine-bell Y coordinate (ZERO uTime*burst velocity flash, ZERO fract() seam!)
            float wy1 = 0.50 + 0.38 * sin((elev * 0.95 - uSmokePhase * 0.085) * 3.14159265);
            float wy2 = 0.50 + 0.38 * sin((elev * 2.10 - uSmokePhase * 0.135) * 3.14159265);
            vec3 uvwPad1 = vec3(dPad.x * 0.65 - uSmokePhase * 0.025, wy1, dPad.z * 0.65 + uSmokePhase * 0.020);
            vec3 uvwPad2 = vec3(dPad.x * 1.55 + uSmokePhase * 0.035, wy2, dPad.z * 1.55 - uSmokePhase * 0.030);
            vec4 vp1 = textureLod(uCloudVolTex, uvwPad1, 0.25);
            vec4 vp2 = textureLod(uCloudVolTex, uvwPad2, 0.55);
            float billowMacro = smoothstep(0.33, 0.65, vp1.r * 0.60 + vp2.r * 0.40);
            float billowFine  = smoothstep(0.32, 0.68, vp1.g * 0.55 + vp2.a * 0.45);
            float billow = billowMacro * 0.64 + billowFine * 0.36;

            float jetMist = uSteamDensity * hPadRel * plumeHeight * mix(0.48 + 1.15 * billow, 2.60 + 3.20 * billow, burst);
            float maxSmokeA = mix(0.62, 0.992, burst);
            float aLow = clamp(1.0 - exp(-jetMist * mix(1.55, 3.40, burst)), 0.0, maxSmokeA);

            // High-relief 3D rolling rocket smoke: deep slate-charcoal folds -> cool ash-silver -> sunlit bright crests + fiery core!
            vec3 smokeDeep  = mix(vec3(0.58, 0.70, 0.85), vec3(0.33, 0.38, 0.46), burst) * uDayExposure;
            vec3 smokeMid   = mix(vec3(0.80, 0.88, 0.95), vec3(0.64, 0.69, 0.76), burst) * uDayExposure;
            vec3 smokeCrest = mix(vec3(0.99, 0.99, 1.00), vec3(0.97, 0.96, 0.94), burst) * uDayExposure;
            vec3 cLow = (billow < 0.50) ? mix(smokeDeep, smokeMid, billow * 2.0)
                                        : mix(smokeMid, smokeCrest, (billow - 0.50) * 2.0);
            float underFire = smoothstep(0.38, -0.45, elev);
            cLow += (vec3(0.95, 0.30, 0.06) * uRedBurst + vec3(0.90, 0.46, 0.12) * uFlameGlow)
                  * underFire * (0.30 + 0.70 * (1.0 - billowMacro)) * 0.75;
            L_acc += T_acc * clamp(cLow, 0.0, 1.0) * aLow;
            T_acc *= (1.0 - aLow);
        }

        // (2B) High-Altitude Continuous Stratified Cloud-Fog Layer [2.20 .. 4.90 km] (`然后再穿越云层`)
        //      Below 1.25 km: light fair-weather wisps in clear azure sky; thickens smoothly at 1.25..2.15 km!
        const float kBaseKm = 2.20;
        const float kTopKm  = 4.90;
        const float kSpanKm = 2.70;
        // Parts cloud deck cleanly above 5.0..12.5 km so looking down from outside the atmosphere reveals Asia's landmass & greenery!
        float deckBuild = smoothstep(1.25, 2.15, altKm) * (1.0 - smoothstep(5.0, 12.5, altKm));
        float effElev = elev - 0.0045 * sqrt(max(0.0, altKm - 4.9));
        bool lookingThroughDeck = (camKm.y <= kBaseKm && effElev > 0.018) ||
                                  (camKm.y >= kTopKm  && effElev < -0.012) ||
                                  (camKm.y > kBaseKm  && camKm.y < kTopKm && abs(effElev) > 0.025);
        if (lookingThroughDeck && T_acc > 0.03) {
            float absE = max(abs(effElev), 0.032);
            float slantScale = min(1.0 / absE, mix(3.2, 7.5, deckBuild));
            float dhKm = (kSpanKm * (1.0 / 6.0)) * slantScale;
            bool topDown = (effElev < 0.0);

            for (int k = 0; k < 6; ++k) {
                if (T_acc < 0.03) break;
                int layerIdx = topDown ? (5 - k) : k;
                float hN = (float(layerIdx) + ign) * (1.0 / 6.0);
                float yPlane = kBaseKm + hN * kSpanKm;
                float s = (yPlane - camKm.y) / effElev;
                if (s <= 0.02 || s > (64.0 + altKm * 1.85)) continue;

                vec3 p = camKm + vec3(dPad.x, effElev, dPad.z) * s;
                float sunT = 0.7, mistG = 0.5;
                float fogDens = sampleStratusFogLayer(p, hN, uTime, s, deckBuild, sunT, mistG);
                if (fogDens > 0.006) {
                    float sunExposure = clamp(sunT * (0.45 + 0.45 * mistG) * (0.58 + 0.36 * phase) + 0.30 * hN * hN, 0.0, 1.10);
                    vec3 fogTrough = mix(vec3(0.42, 0.58, 0.80), vec3(0.56, 0.71, 0.89), hN) * uDayExposure;
                    vec3 fogMid    = vec3(0.80, 0.88, 0.96) * uDayExposure;
                    vec3 fogSunlit = sunLightCol * 1.06;
                    vec3 cLayer    = (sunExposure < 0.46)
                                   ? mix(fogTrough, fogMid, sunExposure * (1.0 / 0.46))
                                   : mix(fogMid, fogSunlit, clamp((sunExposure - 0.46) * (1.0 / 0.54), 0.0, 1.0));
                    cLayer += sunLightCol * clamp(phase - 0.60, 0.0, 1.4) * (0.22 + 0.22 * hN) * (1.0 - fogDens * 0.35);
                    cLayer += fireGlowCol * (1.05 - 0.65 * hN) * exp(-length(p.xz) * 0.28);

                    float aerial = exp(-s * (0.017 - 0.009 * smoothstep(4.9, 38.0, altKm)));
                    vec3 horHaze = mix(dayHorizon, vec3(0.30, 0.58, 0.94) * uDayExposure, smoothstep(0.0, 0.58, uSpaceBlend));
                    cLayer = mix(horHaze, cLayer, clamp(aerial, 0.22, 1.0));

                    float aLayer = (1.0 - exp(-fogDens * dhKm * 0.92)) * cloudVis;
                    L_acc += T_acc * cLayer * aLayer;
                    T_acc *= (1.0 - aLayer);
                }
            }
        }

        // (2C) True 360-Degree Cockpit-Enveloping Swirling Dense Cloud-Fog Immersion (1.90 .. 5.20 km, t = 65..71.8s)!
        //      Starts cleanly ABOVE the 55.5..64.2s clear azure-sky window so high-climb blue sky is 100% crisp!
        float immEnv = smoothstep(1.90, 2.55, altKm) * (1.0 - smoothstep(4.35, 5.20, altKm));
        if (immEnv > 0.003) {
            float hInCloud = clamp((altKm - 2.05) * (1.0 / 2.95), 0.0, 1.0);
            // Continuous C1-smooth vapor currents rushing downward past climbing spacecraft (zero fract() clamp seam!)
            float fy1 = 0.50 + 0.40 * sin((altKm * 0.85 - dPad.y * 0.42) * 3.14159265);
            float fy2 = 0.50 + 0.40 * sin((altKm * 1.75 - dPad.y * 0.72) * 3.14159265);
            vec3 uvwFlow1 = vec3(dPad.x * 0.62 + uTime * 0.022, fy1, dPad.z * 0.62 - uTime * 0.016);
            vec3 uvwFlow2 = vec3(dPad.x * 1.45 - uTime * 0.032, fy2, dPad.z * 1.45 + uTime * 0.026);
            vec4 vf1 = textureLod(uCloudVolTex, uvwFlow1, 0.25);
            vec4 vf2 = textureLod(uCloudVolTex, uvwFlow2, 0.55);
            float rawWave = vf1.r * 0.54 + vf1.g * 0.28 + vf2.a * 0.18;
            // High-relief CLT contrast so swirling thick-and-thin cloud-fog currents are visibly rushing past!
            float streamVapor = smoothstep(0.36, 0.66, rawWave);
            float fineTendril = smoothstep(0.34, 0.68, vf2.g * 0.58 + vf1.a * 0.42);

            float dirPath = 0.65 + 0.50 * (1.0 - smoothstep(0.02, 0.92, abs(elev)));
            float tauFog  = immEnv * (0.55 + 2.35 * streamVapor + 0.65 * fineTendril) * dirPath;
            float fogWrap = clamp((1.0 - exp(-tauFog)) * cloudVis, 0.0, 0.95);

            // Rich 3-tone atmospheric fog scattering: cool slate-azure mist valleys -> soft silver-pearl -> sunlit snow-white crests!
            vec3 fogDeep   = mix(vec3(0.40, 0.55, 0.77), vec3(0.52, 0.68, 0.86), hInCloud) * uDayExposure;
            vec3 fogMid    = vec3(0.76, 0.85, 0.95) * uDayExposure;
            vec3 fogCrest  = mix(vec3(0.97, 0.99, 1.00), vec3(1.03, 1.01, 0.99), smoothstep(0.45, 0.96, hInCloud)) * uDayExposure;

            float shadeWave = clamp(0.12 + 0.30 * hInCloud + 0.52 * (1.0 - streamVapor * 0.70 + fineTendril * 0.60)
                                  + 0.16 * clamp(phase * 0.45, 0.0, 1.0), 0.0, 1.0);
            vec3 fogInscatter = (shadeWave < 0.50)
                              ? mix(fogDeep, fogMid, shadeWave * 2.0)
                              : mix(fogMid, fogCrest, (shadeWave - 0.50) * 2.0);
            fogInscatter += sunLightCol * pow(sunDot, 3.5) * 0.22 * smoothstep(0.40, 1.0, hInCloud)
                          + fireGlowCol * (0.85 - 0.50 * hInCloud) * 0.65;

            vec3 preFog = col * T_acc + L_acc;
            col = mix(preFog, fogInscatter, fogWrap);
            T_acc = 0.0;
            L_acc = col;
        }

        // (2D) Soft Upper-Troposphere Ice-Mist Veil (9.2 km, ultra-delicate high-altitude haze)
        if (T_acc > 0.05 && altKm < 24.0) {
            float effE2 = elev - 0.003 * sqrt(max(0.0, altKm - 9.2));
            if (abs(effE2) > 0.025) {
                float sH = (9.20 - camKm.y) / effE2;
                if (sH > 0.05 && sH < 72.0) {
                    vec3 pH = camKm + vec3(dPad.x, effE2, dPad.z) * sH;
                    vec4 vc = textureLod(uCloudVolTex, vec3(pH.x * 0.032 + uTime * 0.004, 0.62, pH.z * 0.055 - uTime * 0.003), 0.8);
                    float maskH = smoothstep(0.36, 0.82, vc.r * 0.65 + vc.g * 0.35) * 0.28 * exp(-sH * 0.024) * cloudVis;
                    if (maskH > 0.004) {
                        vec3 cHigh = mix(vec3(0.78, 0.88, 0.99), vec3(1.03, 1.00, 0.97), 0.50 + 0.50 * clamp(phase * 0.5, 0.0, 1.0)) * uDayExposure;
                        L_acc += T_acc * cHigh * maskH;
                        T_acc *= (1.0 - maskH);
                    }
                }
            }
        }

        if (T_acc > 0.0) {
            col = col * T_acc + L_acc;
        } else {
            col = L_acc;
        }
    }

    // 3. Synchronized Rocket Acceleration Crimson-Red Plasma Burst (attenuated inside thick low-alt smoke so sky & terrain match 100%!)
    if (uRedBurst > 0.004 || uFlameGlow > 0.004) {
        float smokeShield = 1.0 - 0.85 * smoothstep(0.55, 0.92, uSteamDensity) * (1.0 - smoothstep(0.18, 0.38, altKm));
        float tyBurst = 0.50 + 0.38 * sin((elev * 0.7 - uSmokePhase * 0.16) * 3.14159265);
        vec4 vt = textureLod(uCloudVolTex, vec3(dPad.x * 0.9, tyBurst, dPad.z * 0.9), 0.5);
        float turb = vt.r;
        float streaks = smoothstep(0.50, 0.86, vt.g);
        float underSpread = smoothstep(0.88, -0.45, elev);
        float burstMask = clamp(uRedBurst * smokeShield * (0.42 + 0.58 * underSpread) * (0.65 + 0.55 * turb), 0.0, 0.90);
        vec3 crimsonCore = mix(vec3(0.92, 0.09, 0.02), vec3(1.00, 0.42, 0.08), streaks * 0.65 + turb * 0.35);
        col = mix(col, crimsonCore, burstMask * 0.76);
        col += vec3(1.00, 0.22, 0.04) * (uRedBurst * smokeShield * streaks * 0.52)
             + vec3(1.00, 0.52, 0.12) * (uFlameGlow * smokeShield * underSpread * (0.55 + 0.45 * turb) * 0.40);
    }

    // 4. Orbital Insertion Attitude Thruster Cyan-White Pulse (t = 98s)
    if (uOmsBluePulse > 0.004) {
        float horizMask = 1.0 - smoothstep(-0.08, 0.72, elev);
        col += vec3(0.45, 0.82, 1.00) * uOmsBluePulse * (0.25 + 0.45 * horizMask);
    }

    fragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
)";
#endif

// ============================================================================
// Stereo-3D Near-Field Cumulus & Vapor Billows (48 Lightweight Sprite Billboards!)
// Rendered AFTER opaque cockpit so Early-Z skips ~65% of screen pixels with 0% overdraw leak!
// ============================================================================
static void build_launch_cloud_field(MeshGL* out) {
    struct PuffDef {
        float cx, alt_m, cz, radius, seed, band, r_horiz;
    };
    const int kTotalPuffs = 62;
    std::vector<PuffDef> puffs;
    puffs.reserve(kTotalPuffs);

    uint32_t rng = 20261121u;
    auto rnd01 = [&]() -> float {
        rng = rng * 1664525u + 1013904223u;
        return (float)((rng >> 8) & 0xFFFFu) / 65535.0f;
    };

    // Band 0 (30 puffs): 360-deg Launchpad Cryo-Venting Mist & Thick Liftoff Rocket Smoke Billows!
    for (int i = 0; i < 30; ++i) {
        float ang = (i < 18) ? ((rnd01() * 2.0f - 1.0f) * 1.45f) : ((rnd01() * 2.0f - 1.0f) * 3.14159f);
        float r   = 18.0f + rnd01() * 52.0f;
        float cx  = sinf(ang) * r;
        float cz  = cosf(ang) * r;
        float alt = -14.0f + (float)i * (210.0f / 30.0f) + rnd01() * 8.0f;
        float rad = 9.5f + rnd01() * 13.5f;
        puffs.push_back({cx, alt, cz, rad, rnd01() * 100.0f, 0.0f, r});
    }

    // Band 1 (24 puffs): Towering Stereo-3D Cumulus Canyon Turrets (recycled across 1.2..5.2 km!)
    for (int i = 0; i < 24; ++i) {
        float side = (i & 1) ? 1.0f : -1.0f;
        float ang  = side * (0.20f + rnd01() * 0.90f);
        if ((i % 6) == 0) ang = (rnd01() * 2.0f - 1.0f) * 0.32f;
        float r   = (fabsf(ang) < 0.30f) ? (44.0f + rnd01() * 68.0f) : (26.0f + rnd01() * 78.0f);
        float cx  = sinf(ang) * r;
        float cz  = cosf(ang) * r;
        float alt = (float)i * (640.0f / 24.0f) + rnd01() * 10.0f;
        float rad = 14.0f + rnd01() * 20.0f;
        puffs.push_back({cx, alt, cz, rad, rnd01() * 100.0f, 1.0f, r});
    }

    // Band 2 (8 puffs): High-Altitude Ice-Crystal Cirrus Wisps (alt 6800..12200m)
    for (int i = 0; i < 8; ++i) {
        float ang = (rnd01() * 2.0f - 1.0f) * 1.10f;
        float r   = 32.0f + rnd01() * 75.0f;
        float cx  = sinf(ang) * r;
        float cz  = cosf(ang) * r;
        float alt = 6800.0f + (float)i * (5400.0f / 8.0f) + (rnd01() - 0.5f) * 120.0f;
        float rad = 20.0f + rnd01() * 20.0f;
        puffs.push_back({cx, alt, cz, rad, rnd01() * 100.0f, 2.0f, r});
    }

    std::sort(puffs.begin(), puffs.end(), [](const PuffDef& a, const PuffDef& b) {
        return a.r_horiz > b.r_horiz;
    });

    std::vector<float> verts;
    std::vector<uint16_t> idx;
    verts.reserve(kTotalPuffs * 4 * 8);
    idx.reserve(kTotalPuffs * 6);

    static const float kCorners[4][2] = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}};
    for (int i = 0; i < kTotalPuffs; ++i) {
        const PuffDef& p = puffs[i];
        uint16_t base = (uint16_t)(i * 4);
        for (int c = 0; c < 4; ++c) {
            verts.push_back(p.cx);
            verts.push_back(p.alt_m);
            verts.push_back(p.cz);
            verts.push_back(p.seed);
            verts.push_back(kCorners[c][0]);
            verts.push_back(kCorners[c][1]);
            verts.push_back(p.radius);
            verts.push_back(p.band);
        }
        idx.push_back(base + 0); idx.push_back(base + 1); idx.push_back(base + 2);
        idx.push_back(base + 0); idx.push_back(base + 2); idx.push_back(base + 3);
    }

    if (out->vao) glDeleteVertexArrays(1, &out->vao);
    if (out->vbo) glDeleteBuffers(1, &out->vbo);
    if (out->ibo) glDeleteBuffers(1, &out->ibo);
    glGenVertexArrays(1, &out->vao);
    glGenBuffers(1, &out->vbo);
    glGenBuffers(1, &out->ibo);
    glBindVertexArray(out->vao);
    glBindBuffer(GL_ARRAY_BUFFER, out->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size() * sizeof(float)), verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size() * sizeof(uint16_t)), idx.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(4 * sizeof(float)));
    glBindVertexArray(0);
    out->index_count = (GLsizei)idx.size();
}

static const char* kLaunchCloudPuffVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec4 aPuffPosSeed;
layout(location = 1) in vec4 aCornerMeta;

uniform mat4 uVP;
uniform vec3 uEyeOrigin;
uniform vec3 uEyePos;
uniform vec3 uLaunchRight;
uniform vec3 uWorldZenith;
uniform vec3 uLaunchAhead;
uniform vec3 uCamRight;
uniform vec3 uCamUp;
uniform vec3 uCamFwd;
uniform float uShipAltM;
uniform float uTime;
uniform float uFlameGlow;
uniform float uSteamDensity;
uniform float uSmokePhase;

out vec2 vUV;
out vec3 vWorldPos;
out float vBand;
out float vDistFade;

void main() {
    float band = aCornerMeta.w;
    float altM = aPuffPosSeed.y;
    float cx   = aPuffPosSeed.x;
    float cz   = aPuffPosSeed.z;
    float seed = aPuffPosSeed.w;
    float slabEnv  = 1.0;
    float wrapFade = 1.0;
    float relAlt   = 0.0;

    if (band < 0.5) {
        // Band 0: Monotonic uSmokePhase + fixed 190m cycle + sine-bell wrapFade (ZERO mod() pop or white flash!)
        float uC0 = fract((altM + 16.0 + uSmokePhase * 4.2 + seed * 3.7) * (1.0 / 190.0));
        altM = -16.0 + uC0 * 190.0;
        cx  += sin(uTime * 0.35 + seed) * 5.8;
        cz  += cos(uTime * 0.28 + seed * 1.3) * 4.6;
        relAlt   = altM - uShipAltM;
        wrapFade = sin(uC0 * 3.14159265) * (1.0 - smoothstep(185.0, 290.0, abs(relAlt)));
        slabEnv  = uSteamDensity * (1.0 - smoothstep(175.0, 310.0, uShipAltM));
    } else if (band < 1.5) {
        // Band 1: High-altitude dense cloud-fog stereo veils ([1.85..5.25 km], smooth sine-bell wrap at both ends!)
        slabEnv  = smoothstep(1850.0, 2450.0, uShipAltM) * (1.0 - smoothstep(4600.0, 5250.0, uShipAltM));
        float uC1 = fract((altM - uShipAltM + 260.0) * (1.0 / 640.0));
        relAlt   = uC1 * 640.0 - 260.0;
        wrapFade = sin(uC1 * 3.14159265);
        cx += sin(uTime * 0.14 + seed) * 6.5;
        cz += cos(uTime * 0.11 + seed * 0.7) * 5.5;
    } else {
        cx += sin(uTime * 0.18 + seed) * 14.0;
        relAlt   = altM - uShipAltM;
        wrapFade = 1.0 - smoothstep(260.0, 445.0, abs(relAlt));
        slabEnv  = smoothstep(4800.0, 6400.0, uShipAltM) * (1.0 - smoothstep(11800.0, 13400.0, uShipAltM));
    }

    if (slabEnv <= 0.004 || wrapFade <= 0.004 || abs(relAlt) > 460.0) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        vDistFade = 0.0;
        return;
    }

    vec3 centerW = uEyeOrigin + uLaunchRight * cx + uLaunchAhead * cz + uWorldZenith * relAlt;
    float rad = aCornerMeta.z;
    float sx = (band > 1.5) ? (rad * 2.45) : (rad * 2.15);
    float sy = (band > 1.5) ? (rad * 0.85) : (rad * 1.48);

    vec3 relEye = centerW - uEyePos;
    float dist  = length(relEye);
    float zEye  = dot(relEye, normalize(uCamFwd));
    // View-direction-independent radial near clearance so turning head NEVER pops billboards on/off!
    float minClearDist = (band < 0.5) ? 22.0 : max(26.0, sx * 1.22 + 10.0);
    if (zEye <= 1.5 || dist <= minClearDist) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        vDistFade = 0.0;
        return;
    }

    float nearFade = smoothstep(minClearDist, minClearDist + ((band < 0.5) ? 20.0 : 32.0), dist);
    float farFade  = 1.0 - smoothstep(220.0, 440.0, dist);
    vDistFade = nearFade * farFade * wrapFade * slabEnv;
    if (vDistFade <= 0.004) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    vec3 wp = centerW + uCamRight * (aCornerMeta.x * sx) + uCamUp * (aCornerMeta.y * sy);
    float flipX = (mod(floor(seed), 2.0) < 0.5) ? 1.0 : -1.0;
    float ang = (fract(seed * 0.37) - 0.5) * 0.36;
    float ca = cos(ang), sa = sin(ang);
    vec2 cr = vec2(aCornerMeta.x * flipX * ca - aCornerMeta.y * sa,
                   aCornerMeta.x * flipX * sa + aCornerMeta.y * ca);
    vUV       = cr * 0.5 + 0.5;
    vWorldPos = wp;
    vBand     = band;
    gl_Position = uVP * vec4(wp, 1.0);
}
)";

// Ultra-fast 1-texture-fetch Stereo Vapor-Fog Veil FS (seamless translucent mist, ZERO discrete blobs!)
static const char* kLaunchCloudPuffFS = R"(#version 300 es
precision highp float;

in vec2 vUV;
in vec3 vWorldPos;
in float vBand;
in float vDistFade;

uniform sampler2D uPuffTex;
uniform vec3 uEyePos;
uniform vec3 uCamRight;
uniform vec3 uCamUp;
uniform vec3 uSunDir;
uniform vec3 uWorldZenith;
uniform float uTime;
uniform float uDayExposure;
uniform float uSpaceBlend;
uniform float uRedBurst;
uniform float uFlameGlow;

out vec4 fragColor;

void main() {
    vec4 sp = texture(uPuffTex, vUV);
    // Smooth non-flickering plume density gain (decoupled from uRedBurst strobe!)
    float burstSmoke = clamp(uFlameGlow * 1.15, 0.0, 1.0);
    float bandGain = (vBand > 1.5) ? 0.16 : ((vBand < 0.5) ? mix(0.46, 0.72, burstSmoke) : 0.28);
    float maxA     = (vBand < 0.5) ? mix(0.38, 0.68, burstSmoke) : 0.30;
    float alpha = clamp(sp.r * bandGain * vDistFade, 0.0, maxA);

    vec2 nxy = sp.gb * 2.0 - 1.0;
    vec3 viewRay = normalize(vWorldPos - uEyePos);
    vec3 N_puff = normalize(uCamRight * nxy.x + uCamUp * nxy.y - viewRay * 0.68);

    vec3 S = normalize(uSunDir);
    vec3 Z = normalize(uWorldZenith);
    float ndl = clamp(dot(N_puff, S) * 0.55 + 0.45, 0.0, 1.0);
    float upH = clamp(dot(N_puff, Z) * 0.5 + 0.5, 0.0, 1.0);
    float wispShade = sp.a;
    float silver = pow(clamp(dot(viewRay, S), 0.0, 1.0), 3.5) * (1.0 - alpha * 0.40);

    vec3 mistCool   = mix(vec3(0.56, 0.70, 0.87), vec3(0.32, 0.48, 0.70), smoothstep(0.0, 0.7, uSpaceBlend)) * uDayExposure;
    vec3 mistSunlit = vec3(1.03, 1.01, 0.98) * uDayExposure;
    float litMix    = clamp((ndl * 0.62 + upH * 0.38) * (0.58 + 0.42 * wispShade), 0.0, 1.0);
    vec3 col        = mix(mistCool, mistSunlit, smoothstep(0.15, 0.90, litMix));
    col += vec3(1.04, 0.98, 0.88) * silver * 0.38 * uDayExposure;
    vec3 fireCol = vec3(1.10, 0.25, 0.06) * uRedBurst + vec3(0.95, 0.48, 0.14) * uFlameGlow;
    col += fireCol * (1.0 - upH * 0.60) * 0.75;

    fragColor = vec4(clamp(col, 0.0, 1.0), alpha);
}
)";

static const char* kCockpitPbrVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;

uniform mat4 uMVP;
uniform mat4 uModel;

out vec3 vLocalPos;
out vec3 vWorldPos;
out vec3 vWorldNormal;
out vec2 vUV;

void main() {
    vLocalPos = aPos;
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vWorldNormal = normalize(mat3(uModel) * aNormal);
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

#ifdef BEAM_PRO_EDITION
static const char* kCockpitPbrFS = R"(#version 300 es
precision mediump float;
in vec3 vLocalPos;
in vec3 vWorldPos;
in vec3 vWorldNormal;
in vec2 vUV;

uniform int uMode;
uniform mat4 uModel;
uniform sampler2D uBaseTex;
uniform sampler2D uMRTex;
uniform sampler2D uEmissiveTex;
uniform vec3 uEyePos;
uniform vec3 uSunDir;
uniform vec3 uWorldZenith;
uniform float uTime;
uniform float uDayExposure;
uniform float uSpaceBlend;
uniform float uRedBurst;
uniform float uFlameGlow;
uniform float uSteamDensity;
uniform float uSmokePhase;
uniform float uShipAltM;
uniform float uCheckReadyRatio;

out vec4 fragColor;

float hash21C(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float vnoise2C(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash21C(i), hash21C(i + vec2(1.0, 0.0)), u.x),
               mix(hash21C(i + vec2(0.0, 1.0)), hash21C(i + vec2(1.0, 1.0)), u.x), u.y);
}

void main() {
    vec3 V = normalize(uEyePos - vWorldPos);
    vec3 N = normalize(vWorldNormal);
    if (dot(N, V) < 0.0) N = -N;
    float ndv = max(dot(N, V), 0.02);
    vec3 L_sun = normalize(uSunDir);
    vec3 Z_up  = normalize(uWorldZenith);

    if (uMode == 2) {
        float om = 1.0 - ndv;
        float fres = om * om * om;
        vec3 skyTint = mix(vec3(0.32, 0.64, 0.96) * uDayExposure, vec3(0.14, 0.28, 0.52), uSpaceBlend);
        vec3 redRefl = vec3(1.00, 0.20, 0.06) * uRedBurst * 0.85 + vec3(1.00, 0.56, 0.16) * uFlameGlow * 0.45;
        vec3 gcol = (skyTint + redRefl) * (0.35 + 0.65 * fres);
        fragColor = vec4(gcol, clamp(0.055 + 0.11 * fres + 0.09 * uRedBurst * fres, 0.04, 0.24));
        return;
    }

    if (uMode == 3) {
        vec2 xz = vLocalPos.xz;
        float r = length(xz);
        float padMask = 1.0 - smoothstep(246.0, 266.0, r);
        float nMacro = vnoise2C(xz * 0.008);
        float nMed   = vnoise2C(xz * 0.055);
        vec3 earthCol = mix(vec3(0.50, 0.40, 0.29), vec3(0.57, 0.48, 0.36), nMed);
        vec3 greenCol = mix(vec3(0.30, 0.41, 0.20), vec3(0.16, 0.30, 0.14), nMacro);
        float veg = clamp(vUV.x, 0.0, 1.0) * (1.0 - padMask);
        vec3 surf = mix(mix(earthCol, greenCol, veg), vec3(0.46, 0.47, 0.48), padMask);

        float ndl = max(dot(N, L_sun), 0.0);
        float atmDay = (1.0 - 0.75 * uSpaceBlend) * uDayExposure;
        vec3 lit = surf * (0.42 + 0.72 * ndl) * atmDay;
        lit += surf * (vec3(1.2, 0.22, 0.05) * uRedBurst + vec3(1.0, 0.48, 0.12) * uFlameGlow) * exp(-r * 0.0055);

        float distKm = length(vWorldPos - uEyePos) * 0.001;
        float altKm  = uShipAltM * 0.001;
        lit = mix(lit, vec3(0.565, 0.798, 0.985) * uDayExposure, clamp((1.0 - exp(-distKm * 0.28)) * 0.88, 0.0, 0.86));

        if (uSteamDensity > 0.01) {
            float burst = smoothstep(0.50, 0.94, uSteamDensity);
            float preM  = exp(-max(vLocalPos.y + 18.0, 0.0) * 0.025) * clamp(uSteamDensity * 1.4, 0.0, 0.78) * (1.0 - smoothstep(0.18, 0.45, altKm));
            float erpM  = burst * (1.0 - smoothstep(0.19, 0.36, altKm)) * 0.96;
            float gm    = clamp(max(preM, erpM), 0.0, 0.98);
            vec3 sCol   = mix(vec3(0.58, 0.68, 0.80), vec3(0.96, 0.96, 0.95), nMed) * uDayExposure
                        + (vec3(0.85, 0.26, 0.06) * uRedBurst + vec3(0.78, 0.42, 0.12) * uFlameGlow) * 0.42;
            lit = mix(lit, clamp(sCol, 0.0, 1.0), gm);
        }
        float veil = smoothstep(1.85, 2.78, altKm);
        lit = mix(lit, vec3(0.68, 0.79, 0.92) * uDayExposure, veil);
        fragColor = vec4(max(lit, vec3(0.045, 0.052, 0.064)), 1.0);
        return;
    }

    if (uMode == 1) {
        float hNorm = clamp(vUV.x, 0.0, 1.0);
        int matId   = int(floor(vUV.y + 0.0005));
        vec3 paint  = (matId == 2) ? vec3(0.65, 0.68, 0.72)
                    : (matId == 6) ? vec3(0.65, 0.10, 0.06)
                    : (matId == 7) ? vec3(0.22, 0.26, 0.30)
                    : vec3(0.87, 0.89, 0.91);
        float ndl = max(dot(N, L_sun), 0.0);
        float upDot = dot(N, Z_up);
        float atmDay = (1.0 - 0.75 * uSpaceBlend) * uDayExposure;
        vec3 lit = paint * (0.46 + 0.66 * ndl) * atmDay;
        lit += paint * (vec3(1.1, 0.20, 0.05) * uRedBurst + vec3(0.95, 0.45, 0.12) * uFlameGlow) * exp(-hNorm * 1.1);
        if (matId == 6) {
            lit += vec3(0.85, 0.08, 0.02) * (0.3 + 0.7 * (0.5 + 0.5 * sin(uSmokePhase * 2.6)));
        }
        if (uSteamDensity > 0.01) {
            float burst = smoothstep(0.50, 0.94, uSteamDensity);
            float wrap = clamp(max((1.0 - smoothstep(0.08, 0.52, hNorm)) * uSteamDensity,
                                   burst * (1.0 - smoothstep(0.55, 0.95, hNorm)) * (1.0 - smoothstep(0.20, 0.38, uShipAltM * 0.001))), 0.0, 0.96);
            lit = mix(lit, vec3(0.84, 0.89, 0.95) * uDayExposure, wrap * (1.0 - uSpaceBlend));
        }
        fragColor = vec4(max(clamp(lit, 0.0, 1.0), vec3(0.045, 0.052, 0.064)), 1.0);
        return;
    }

    // Mode 0: Fast Cockpit Interior Shader (1x texture pass, fast hemisphere + instrument glow, zero pow/GGX!)
    vec3 baseSrgb = texture(uBaseTex, vUV).rgb;
    vec3 mrSample = texture(uMRTex, vUV).rgb;
    vec3 emisSrgb = texture(uEmissiveTex, vUV).rgb;
    float ao = mix(0.70, 1.0, mrSample.r);
    float ndlSun = max(dot(N, L_sun), 0.0);
    float skyFactor = mix(1.0, 0.35, uSpaceBlend) * uDayExposure;
    float upHemi = 0.5 + 0.5 * dot(N, Z_up);
    vec3 lit = baseSrgb * ((0.38 + 0.68 * ndlSun) * skyFactor + mix(0.18, 0.36, upHemi)) * ao;
    vec3 consoleGlow = mix(vec3(0.08, 0.06, 0.04), vec3(0.04, 0.11, 0.09), uCheckReadyRatio);
    lit += baseSrgb * consoleGlow + (vec3(0.55, 0.08, 0.02) * uRedBurst + vec3(0.42, 0.20, 0.05) * uFlameGlow) * ao;
    lit += emisSrgb * (1.35 + 0.35 * uRedBurst);
    fragColor = vec4(max(clamp(lit, 0.0, 1.0), vec3(0.062, 0.072, 0.088)), 1.0);
}
)";
#else
static const char* kCockpitPbrFS = R"(#version 300 es
precision highp float;
in vec3 vLocalPos;
in vec3 vWorldPos;
in vec3 vWorldNormal;
in vec2 vUV;

uniform int uMode;           // 0 = Cockpit PBR, 1 = White-Grey Tower, 2 = Canopy Glass, 3 = 3D Spaceport Earth & Greenery
uniform mat4 uModel;
uniform sampler2D uBaseTex;
uniform sampler2D uMRTex;
uniform sampler2D uEmissiveTex;
uniform vec3 uEyePos;
uniform vec3 uSunDir;
uniform vec3 uWorldZenith;
uniform float uTime;
uniform float uDayExposure;
uniform float uSpaceBlend;
uniform float uRedBurst;
uniform float uFlameGlow;
uniform float uSteamDensity;
uniform float uSmokePhase;
uniform float uShipAltM;
uniform float uCheckReadyRatio; // 0.0 -> 1.0 as pre-flight checklist buttons turn emerald green

out vec4 fragColor;

vec3 srgbToLinC(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
vec3 linToSrgbC(vec3 c) { return pow(max(c, vec3(0.0)), vec3(1.0 / 2.2)); }
vec3 acesC(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }

float ggxC(float ndh, float rough) {
    float a = max(rough * rough, 0.002);
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / max(3.14159265 * d * d, 1e-5);
}

// Zero-transcendental polynomial FMA hash (6x faster on Adreno than sin() -> zero SFU stalls!)
float hash21C(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float vnoise2C(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21C(i);
    float b = hash21C(i + vec2(1.0, 0.0));
    float c = hash21C(i + vec2(0.0, 1.0));
    float d = hash21C(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

void main() {
    vec3 V = normalize(uEyePos - vWorldPos);
    vec3 N = normalize(vWorldNormal);
    // Double-sided normal alignment for thin interior cockpit ribs & steel tower lattice bars
    if (dot(N, V) < 0.0) N = -N;
    float ndv = max(dot(N, V), 0.02);
    vec3 L_sun = normalize(uSunDir);
    vec3 Z_up  = normalize(uWorldZenith);

    // Mode 3: 3D Spaceport Surrounding Earth & Distant Lush Greenery (`周围的大地 + 远处的绿化`)
    if (uMode == 3) {
        vec2 xz = vLocalPos.xz;
        float r = length(xz);
        float vegVert = clamp(vUV.x, 0.0, 1.0);
        float valleyAO = clamp(vUV.y, 0.60, 1.08);
        float upDot = clamp(dot(N, Z_up), 0.05, 1.0);

        // Multi-scale terrain detail (fast sin-less polynomial value noise)
        float nMacro = vnoise2C(xz * 0.0052);
        float nMed   = vnoise2C(xz * 0.036);
        float nFine  = vnoise2C(xz * 0.195);
        float nMicro = vnoise2C(xz * 0.85);

        // 1) Engineered 360-deg Spaceport Launch Base Apron (R < 262m), Ring Taxiways & Arterial Roads (R = 245..700m)
        float padMask   = 1.0 - smoothstep(246.0, 266.0, r);
        float innerCore = 1.0 - smoothstep(68.0, 78.0, r);
        float roadPaved = 0.0, roadGravel = 0.0;
        if (r < 735.0) {
            float az = atan(xz.x, -xz.y);
            float azR1 =  0.86 + 0.12 * sin((r - 220.0) * 0.011);
            float azR2 = -0.94 - 0.11 * sin((r - 220.0) * 0.010);
            float dR1  = abs(atan(sin(az - azR1), cos(az - azR1))) * r;
            float dR2  = abs(atan(sin(az - azR2), cos(az - azR2))) * r;
            float dRoad = min(dR1, dR2);
            float ringRoad = exp(-pow((r - 118.0) * 0.16, 2.0)) + exp(-pow((r - 196.0) * 0.14, 2.0));
            float radialSpoke = (1.0 - smoothstep(4.2, 5.8, abs(sin(az * 4.0)) * r * 0.25)) * smoothstep(68.0, 80.0, r) * padMask;
            roadPaved = clamp((1.0 - smoothstep(4.0, 5.2, dRoad)) * smoothstep(240.0, 255.0, r) * (1.0 - smoothstep(540.0, 700.0, r))
                            + clamp(ringRoad, 0.0, 1.0) * padMask + radialSpoke, 0.0, 1.0);
            roadGravel = (1.0 - smoothstep(5.0, 9.0, dRoad)) * smoothstep(245.0, 262.0, r) * (1.0 - smoothstep(560.0, 730.0, r));
        }

        // 2) Distant Exposed Natural Earth & Rock Strata (`远处裸露土地` — warm ochre-terracotta soil, dry ridges & cliffs)
        vec3 soilOchre  = vec3(0.505, 0.395, 0.282);
        vec3 soilSandy  = vec3(0.575, 0.478, 0.358);
        vec3 rockStrata = vec3(0.425, 0.398, 0.368) * (0.92 + 0.16 * nFine);
        float cliffRock = (1.0 - smoothstep(0.40, 0.66, upDot)) * smoothstep(0.42, 0.80, nMacro);
        vec3 earthSrgb  = mix(soilOchre, soilSandy, smoothstep(0.26, 0.74, nMed * 0.65 + nFine * 0.35));
        earthSrgb = mix(earthSrgb, rockStrata, clamp(cliffRock * 0.72, 0.0, 0.78));
        earthSrgb *= (0.90 + 0.18 * nMicro);

        // 3) Distant Lush Green Vegetation (`远处绿色植被` — strictly beyond R = 310m launch base perimeter!)
        float vegPatch = clamp(vegVert * smoothstep(0.38, 0.66, upDot)
                             + (nMacro - 0.50) * 0.34 * smoothstep(320.0, 620.0, r), 0.0, 1.0);
        vegPatch *= (1.0 - padMask) * (1.0 - roadGravel * 0.94);

        vec3 meadowSrgb = vec3(0.318, 0.422, 0.205);
        vec3 woodsSrgb  = vec3(0.205, 0.345, 0.158);
        vec3 pineSrgb   = vec3(0.125, 0.242, 0.122);
        float forestMix = smoothstep(0.24, 0.76, nMacro * 0.52 + nMed * 0.34 + (1.0 - valleyAO) * 0.45);
        vec3 greenSrgb  = mix(meadowSrgb, mix(woodsSrgb, pineSrgb, forestMix), smoothstep(0.15, 0.85, vegPatch));
        greenSrgb *= (0.86 + 0.26 * nFine);

        vec3 surfSrgb = mix(earthSrgb, greenSrgb, smoothstep(0.22, 0.74, vegPatch));

        // Spaceport launch-base concrete apron, asphalt compound yards, scorch zone & yellow safety markings
        if (padMask > 0.004 || roadGravel > 0.004) {
            vec2 g2 = abs(fract(xz * (1.0 / 8.0) + 0.5) - 0.5);
            float joint = 1.0 - smoothstep(0.010, 0.028, min(g2.x, g2.y));
            float scorch = 0.66 + 0.34 * smoothstep(16.0, 64.0, r);
            float safetyLine = exp(-pow((r - 61.5) * 1.3, 2.0)) + exp(-pow((r - 244.0) * 1.1, 2.0));
            vec3 baseYardCol = mix(vec3(0.455, 0.462, 0.472), vec3(0.535, 0.528, 0.510), innerCore)
                             * scorch * (1.0 - 0.11 * joint) * (0.95 + 0.09 * nMicro);
            baseYardCol = mix(baseYardCol, vec3(0.335, 0.348, 0.365) * (0.94 + 0.10 * nMicro), roadPaved * 0.85);
            baseYardCol = mix(baseYardCol, vec3(0.84, 0.72, 0.25), clamp(safetyLine, 0.0, 1.0) * 0.68);
            surfSrgb = mix(surfSrgb, vec3(0.53, 0.46, 0.37), roadGravel * 0.75);
            surfSrgb = mix(surfSrgb, vec3(0.33, 0.34, 0.36), roadPaved * (1.0 - padMask));
            surfSrgb = mix(surfSrgb, baseYardCol, padMask);
        }

        // 4) Fast 2-Sample 3D Tree-Crown & Soil Micro-Normal Relief (cuts 50% bump noise calls!)
        float bumpScale = mix(0.08, 0.24, vegPatch) * exp(-r * 0.00042) * (1.0 - padMask * 0.88);
        if (bumpScale > 0.012) {
            float hX = vnoise2C((xz + vec2(2.2, 0.0)) * 0.085);
            float hZ = vnoise2C((xz + vec2(0.0, 2.2)) * 0.085);
            float hC = nMed * 0.55 + nFine * 0.45;
            vec3 padRight = normalize(uModel[0].xyz);
            vec3 padBack  = normalize(uModel[2].xyz);
            N = normalize(N - (padRight * (hX - hC) + padBack * (hZ - hC)) * (bumpScale * 2.8));
        }

        // 5) Linear PBR Sun + Sky Hemisphere Lighting + Rocket Plume Ground Bounce
        vec3 albedo = srgbToLinC(surfSrgb);
        float rough = mix(0.84, 0.72, padMask);
        float ndl   = max(dot(N, L_sun), 0.0);
        vec3 H      = normalize(L_sun + V);
        float D     = ggxC(max(dot(N, H), 0.0), rough);

        float atmDay = (1.0 - 0.75 * uSpaceBlend) * uDayExposure;
        vec3 sunRad  = vec3(2.40, 2.30, 2.15) * atmDay;
        vec3 skyAmb  = mix(vec3(0.14, 0.22, 0.36), vec3(0.28, 0.44, 0.66), 0.5 + 0.5 * dot(N, Z_up)) * atmDay;

        vec3 lo = (albedo * (1.0 / 3.14159) + vec3(0.035) * D * 0.15) * sunRad * ndl;
        lo += albedo * skyAmb * 1.52 * valleyAO;

        if (uRedBurst > 0.004 || uFlameGlow > 0.004) {
            float padGlowAtten = exp(-r * 0.0055);
            vec3 fireBounce = (vec3(2.60, 0.35, 0.08) * uRedBurst + vec3(2.20, 1.00, 0.24) * uFlameGlow) * padGlowAtten;
            lo += albedo * fireBounce * 0.80;
        }

        vec3 mapped = linToSrgbC(acesC(lo));

        // 6) Physical Rayleigh Aerial Perspective + Ambient Coastal Ground Haze (softens distant terrain!)
        float distKm = length(vWorldPos - uEyePos) * 0.001;
        float altKm  = uShipAltM * 0.001;
        vec3 horizonAzure = vec3(0.565, 0.798, 0.985) * uDayExposure;
        float rayleigh = 1.0 - exp(-distKm * (0.285 + 0.045 * smoothstep(0.4, 2.2, altKm)));
        mapped = mix(mapped, horizonAzure, clamp(rayleigh * 0.90, 0.0, 0.88));

        // 7) Pre-Flight Ground Cryo-Mist (`一开始就要有一些烟雾掩饰建模粗糙`) + Massive Liftoff Rocket Smoke (`爆发的大量浓烟`)!
        if (uSteamDensity > 0.004) {
            float burst = smoothstep(0.50, 0.94, uSteamDensity);
            vec2 dirOut = (r > 1.0) ? (xz / r) : vec2(0.0, -1.0);
            float sw1 = vnoise2C(xz * 0.018 - dirOut * (uSmokePhase * 0.32));
            float sw2 = vnoise2C(xz * 0.048 - dirOut * (uSmokePhase * 0.54) + vec2(3.7, -2.1));
            float sw3 = vnoise2C(xz * 0.115 + vec2(uTime * 0.22, -uTime * 0.35));
            float groundBillow = smoothstep(0.18, 0.82, sw1 * 0.50 + sw2 * 0.32 + sw3 * 0.18);

            // Near-cockpit optical smoke wall matching kLaunchSkyFS 100% seamlessly (monotonic uSmokePhase -> zero flash!)
            vec3 padRight = normalize(uModel[0].xyz);
            vec3 padBack  = normalize(uModel[2].xyz);
            vec3 vRay = -V;
            float elevRay = dot(vRay, Z_up);
            vec2 rayAng = vec2(dot(vRay, padRight) + dot(vRay, padBack) * 0.65, elevRay);
            float bA = vnoise2C(rayAng * 4.5 - vec2(uSmokePhase * 0.18, uSmokePhase * 0.36));
            float bB = vnoise2C(rayAng * 10.8 + vec2(uSmokePhase * 0.24, -uSmokePhase * 0.52));
            float viewBillow = smoothstep(0.22, 0.78, bA * 0.60 + bB * 0.40);

            // Pre-flight (uSteamDensity ~ 0.44): visible drifting ground cryo-smoke across pad, base & hillside seam!
            float preMist = (0.45 + 0.55 * groundBillow) * exp(-max(vLocalPos.y + 18.0, 0.0) * 0.024)
                          + 0.46 * exp(-pow((r - 275.0) * 0.0075, 2.0)) * (0.55 + 0.45 * groundBillow)
                          + 0.28 * viewBillow * (1.0 - smoothstep(-0.04, 0.12, elevRay));
            float preMask = clamp(preMist * (uSteamDensity / 0.44) * 0.85, 0.0, 0.86) * (1.0 - smoothstep(0.18, 0.45, altKm));

            // Liftoff Eruption (burst -> 1.0): 96%..99.6% opaque 3-tone sculptural rocket smoke (ZERO ridge silhouette!)
            float eruptEnv  = clamp(1.0 - smoothstep(0.19, 0.36, altKm), 0.0, 1.0);
            float eruptMask = burst * eruptEnv * (0.955 + 0.041 * viewBillow);
            float padPool   = exp(-r * 0.0028) * (0.58 + 0.36 * groundBillow) * (1.0 - smoothstep(1.2, 2.2, altKm)) * 0.80;

            float groundMist = clamp(max(max(preMask, eruptMask), padPool * smoothstep(0.20, 0.45, altKm)), 0.0, 0.996);
            float shadeMix   = mix(groundBillow * 0.60 + viewBillow * 0.40, viewBillow * 0.78 + groundBillow * 0.22, burst);
            vec3 smokeDeep   = mix(vec3(0.62, 0.74, 0.88), vec3(0.38, 0.43, 0.52), burst) * uDayExposure;
            vec3 smokeMid    = mix(vec3(0.84, 0.90, 0.96), vec3(0.66, 0.71, 0.78), burst) * uDayExposure;
            vec3 smokeCrest  = mix(vec3(0.99, 0.99, 1.00), vec3(0.96, 0.95, 0.93), burst) * uDayExposure;
            vec3 steamCol    = (shadeMix < 0.50) ? mix(smokeDeep, smokeMid, shadeMix * 2.0)
                                                 : mix(smokeMid, smokeCrest, (shadeMix - 0.50) * 2.0);
            float underFire  = exp(-max(elevRay + 0.14, 0.0) * 4.5);
            steamCol += (vec3(0.88, 0.28, 0.06) * uRedBurst + vec3(0.82, 0.44, 0.12) * uFlameGlow)
                      * underFire * (0.35 + 0.65 * (1.0 - shadeMix)) * 0.62;
            mapped = mix(mapped, clamp(steamCol, 0.0, 1.0), groundMist);
        }

        // 8) Seamless Cloud-Base Entry Veil (1.85 -> 2.78 km) right before entering the [2.20..4.90 km] cloud sea!
        float cloudEntryVeil = smoothstep(1.85, 2.78, altKm);
        if (cloudEntryVeil > 0.002) {
            vec3 underCloudCol = vec3(0.68, 0.79, 0.92) * uDayExposure;
            mapped = mix(mapped, underCloudCol, cloudEntryVeil);
        }

        mapped = max(mapped, vec3(0.045, 0.052, 0.064));
        fragColor = vec4(mapped, 1.0);
        return;
    }

    // Mode 2: Translucent Aerospace Anti-Reflective Canopy Glass
    if (uMode == 2) {
        float fres = pow(1.0 - ndv, 3.0);
        vec3 skyTint = mix(vec3(0.32, 0.64, 0.96) * uDayExposure, vec3(0.14, 0.28, 0.52), uSpaceBlend);
        vec3 redRefl = vec3(1.00, 0.20, 0.06) * uRedBurst * 0.85 + vec3(1.00, 0.56, 0.16) * uFlameGlow * 0.45;
        vec3 gcol = skyTint * (0.35 + 0.65 * fres) + redRefl * (0.35 + 0.65 * fres);
        float alpha = clamp(0.055 + 0.11 * fres + 0.09 * uRedBurst * fres, 0.04, 0.24);
        fragColor = vec4(gcol, alpha);
        return;
    }

    // Mode 1: White-Grey Painted Civil Aerospace Launch Service Tower (`白灰色涂漆风格` — NASA LC-39B / JAXA Style!)
    if (uMode == 1) {
        float hNorm   = clamp(vUV.x, 0.0, 1.0);
        int   matId   = int(floor(vUV.y + 0.0005));
        float subFrac = clamp(vUV.y - float(matId), 0.0, 1.0);

        // Authentic Polyurethane Anti-Corrosion Painted Steel Palette (dielectric paint coat, NEVER dark military gunmetal!):
        vec3 paintSrgb = vec3(0.855, 0.872, 0.892); // mat 0: Warm Titanium Off-White primary truss (#DAE0E4)
        float metallic = 0.06;
        float rough    = 0.54;

        if (matId == 1) {
            // Spun-Aluminum Matte-White Parabolic Telemetry Dishes & S-Band Radomes
            float radRib = smoothstep(0.92, 0.995, abs(cos(subFrac * 37.699)));
            paintSrgb = mix(vec3(0.905, 0.918, 0.935), vec3(0.795, 0.818, 0.845), radRib * 0.55);
            metallic  = 0.05;
            rough     = 0.46;
        } else if (matId == 2) {
            // Cool Light-Medium Aerospace Grey Painted Girders, Catwalks, Handrails & Pipe Clamps
            paintSrgb = vec3(0.640, 0.674, 0.714); // #A3ACB6
            metallic  = 0.12;
            rough     = 0.50;
        } else if (matId == 3) {
            // Insulated White Cryogenic LOX/LH2 Standpipes & GN2 Accumulator Vessels
            float jacketSeam = exp(-pow(sin(vLocalPos.y * 125.0), 2.0) * 85.0);
            paintSrgb = vec3(0.918, 0.930, 0.945) * (1.0 - 0.10 * jacketSeam);
            metallic  = 0.04;
            rough     = 0.56;
        } else if (matId == 4) {
            // Recessed Dove-Grey Painted Shelter Cladding with Subtle Vertical Panel Seams
            float vSeam = exp(-pow(sin((vLocalPos.x + vLocalPos.z) * 145.0), 2.0) * 90.0);
            paintSrgb = vec3(0.780, 0.806, 0.836) * (1.0 - 0.09 * vSeam);
            metallic  = 0.07;
            rough     = 0.55;
        } else if (matId == 5) {
            // Tapered Summit Lightning-Arrester & Telemetry Masts (Off-White & Cool-Grey Painted Collars)
            float collar = step(0.55, fract(hNorm * 22.0));
            paintSrgb = mix(vec3(0.895, 0.910, 0.928), vec3(0.680, 0.715, 0.755), collar);
            metallic  = 0.10;
            rough     = 0.45;
        } else if (matId == 7) {
            // Recessed Dark Slate HVAC Louvers & Anti-Glare Tinted Observation Slits (zero fake neon!)
            paintSrgb = vec3(0.215, 0.252, 0.298);
            metallic  = 0.16;
            rough     = 0.26;
        } else if (matId == 6) {
            // Compact FAA L-864 Red Aviation Obstruction Beacon Housing
            paintSrgb = vec3(0.55, 0.08, 0.05);
            metallic  = 0.10;
            rough     = 0.24;
        } else {
            // Subtle architectural structural joint variation on primary truss
            float bayJoint = step(0.86, fract(vLocalPos.y * 16.0));
            paintSrgb = mix(vec3(0.858, 0.876, 0.896), vec3(0.725, 0.755, 0.790), bayJoint * 0.65);
        }

        // Subtle real-world coastal weathering: gentle vertical rain streaking (3.5%) + underside structural AO!
        float rainStreak = sin(vLocalPos.x * 92.0 + vLocalPos.z * 87.0) * 0.5 + 0.5;
        float weather = 0.965 + 0.035 * rainStreak;
        float upDot   = dot(N, Z_up);
        float structAO = mix(0.72, 1.00, smoothstep(-0.85, 0.35, upDot));
        rough = clamp(rough + (rainStreak - 0.5) * 0.05, 0.20, 0.78);

        vec3 albedo = srgbToLinC(paintSrgb * weather);
        float ndl = max(dot(N, L_sun), 0.0);
        vec3 H = normalize(L_sun + V);
        float D = ggxC(max(dot(N, H), 0.0), rough);
        vec3 F0 = mix(vec3(0.04), albedo, metallic);
        vec3 F  = F0 + (vec3(1.0) - F0) * pow(1.0 - max(dot(H, V), 0.0), 5.0);

        float atmDay = (1.0 - 0.75 * uSpaceBlend) * uDayExposure;
        vec3 sunRadiance = vec3(2.35, 2.28, 2.18) * atmDay;
        vec3 skyAmb = mix(vec3(0.16, 0.24, 0.37), vec3(0.30, 0.43, 0.62), 0.5 + 0.5 * upDot) * atmDay;

        vec3 lo = (albedo * (1.0 - metallic) * (1.0 / 3.14159) + F * D * 0.20) * sunRadiance * ndl;
        lo += (albedo * skyAmb * 1.48 + F0 * skyAmb * 0.85) * structAO;

        // Fiery crimson-orange rocket exhaust illumination from below the launchpad during ignition!
        float fromBelow = clamp(0.55 - 0.55 * upDot, 0.12, 1.0) * exp(-hNorm * 1.05);
        vec3 padFire = (vec3(2.55, 0.34, 0.08) * uRedBurst + vec3(2.15, 0.98, 0.22) * uFlameGlow) * fromBelow;
        lo += (albedo * 0.48 + F0 * 0.55) * padFire;

        // Compact Blinking FAA Red Aviation Obstruction Beacons ONLY on the true 23cm beacon caps (matId == 6)!
        if (matId == 6) {
            float blink = 0.22 + 0.78 * smoothstep(0.18, 0.84, 0.5 + 0.5 * sin(uSmokePhase * 2.6 + vWorldPos.x * 0.25));
            lo += vec3(3.40, 0.18, 0.05) * blink;
        }

        vec3 mapped = linToSrgbC(acesC(lo));
        // Distance aerial perspective on base hangars & towers + Pre-Flight Cryo-Mist & Massive Liftoff Smoke!
        float distKmB = length(vWorldPos - uEyePos) * 0.001;
        float altKmB  = uShipAltM * 0.001;
        vec3 horAzB   = vec3(0.565, 0.798, 0.985) * uDayExposure;
        mapped = mix(mapped, horAzB, clamp((1.0 - exp(-distKmB * 0.32)) * 0.78, 0.0, 0.72) * (1.0 - uSpaceBlend));

        if (uSteamDensity > 0.004) {
            float burst = smoothstep(0.50, 0.94, uSteamDensity);
            float tb1 = vnoise2C(vWorldPos.xz * 0.045 + vec2(uTime * 0.18, -uSmokePhase * 0.52));
            float tb2 = vnoise2C(vec2(vWorldPos.x * 0.11, vWorldPos.y * 0.09 - uSmokePhase * 0.78));
            float billowT = smoothstep(0.18, 0.82, tb1 * 0.58 + tb2 * 0.42);

            // Pre-flight: gentle cryo-vapor wrapping base buildings & lower 45% of signal towers (masking base seams!);
            // Liftoff eruption: dense 94%..99% churning rocket smoke engulfing base & lower 88% of towers!
            float preWrap   = (1.0 - smoothstep(0.08, 0.56, hNorm)) * (0.42 + 0.52 * billowT) * clamp(uSteamDensity / 0.44, 0.0, 1.0) * 0.72;
            float eruptWrap = burst * (1.0 - smoothstep(0.55, 0.96, hNorm)) * (0.90 + 0.095 * billowT) * (1.0 - smoothstep(0.20, 0.38, altKmB));
            float jetWrap   = clamp(max(preWrap, eruptWrap), 0.0, 0.992) * (1.0 - uSpaceBlend);

            vec3 mistShadow = mix(vec3(0.64, 0.75, 0.88), vec3(0.48, 0.55, 0.64), burst * 0.58) * uDayExposure;
            vec3 mistCrest  = vec3(0.98, 0.99, 1.00) * uDayExposure;
            vec3 mistCol    = mix(mistShadow, mistCrest, billowT)
                            + (vec3(1.02, 0.30, 0.07) * uRedBurst + vec3(0.90, 0.46, 0.14) * uFlameGlow) * (1.0 - hNorm * 0.75) * 0.68;
            mapped = mix(mapped, clamp(mistCol, 0.0, 1.0), jetWrap);
        }
        mapped = max(mapped, vec3(0.045, 0.052, 0.064));
        fragColor = vec4(mapped, 1.0);
        return;
    }

    // Mode 0: X-Wing Spacecraft Cockpit & Semi-Reclined Astronaut Launch Couch (2K BaseColor + AO/MR + Emissive)
    vec3 baseSrgb = texture(uBaseTex, vUV).rgb;
    vec3 mrSample = texture(uMRTex, vUV).rgb;
    vec3 emisSrgb = texture(uEmissiveTex, vUV).rgb;

    vec3 albedo   = srgbToLinC(baseSrgb);
    float ao      = mix(0.66, 1.0, clamp(mrSample.r, 0.0, 1.0)); // glTF R = Ambient Occlusion (quilted seams & ribs!)
    float rough   = clamp(mrSample.g, 0.15, 0.94);               // glTF G = Roughness (mipmap-stable, zero head-turn shimmer!)
    float metal   = clamp(mrSample.b, 0.0, 0.96);                // glTF B = Metallic
    vec3 emissive = srgbToLinC(emisSrgb);

    vec3 F0 = mix(vec3(0.04), albedo, metal);

    // 1) Overhead Canopy Skylight + Direct Sun Key + Subtle Aft Cabin Fill (illuminates reclined couch & struts cleanly!)
    float ndlSun = max(dot(N, L_sun), 0.0);
    vec3 H_sun = normalize(L_sun + V);
    float D_sun = ggxC(max(dot(N, H_sun), 0.0), rough);
    vec3 F_sun = F0 + (vec3(1.0) - F0) * pow(1.0 - max(dot(H_sun, V), 0.0), 5.0);

    float skyFactor = mix(1.0, 0.30, uSpaceBlend) * uDayExposure;
    vec3 sunCol = vec3(1.85, 1.78, 1.68) * skyFactor;
    vec3 lo = (albedo * (1.0 - metal) * (1.0 / 3.14159) + F_sun * D_sun * 0.22) * sunCol * (0.26 + 0.74 * ndlSun) * ao;

    // 2) Cockpit Overhead Canopy Ambient + Console & Aft ECLSS Fill (never pitch black!)
    float upHemi = 0.5 + 0.5 * dot(N, Z_up);
    float viewFill = 0.35 + 0.65 * ndv;
    vec3 ambSky  = mix(vec3(0.082, 0.104, 0.136), vec3(0.21, 0.28, 0.39) * skyFactor + vec3(0.045, 0.065, 0.105), upHemi);
    vec3 consoleGlow = mix(vec3(0.11, 0.08, 0.05), vec3(0.05, 0.13, 0.11), uCheckReadyRatio);
    lo += (albedo * (ambSky * 1.48 + consoleGlow * 0.62 + vec3(0.032, 0.038, 0.048) * viewFill) + F0 * ambSky * 0.80) * ao;

    // 3) Synchronized Exterior Crimson-Red Acceleration Burst & Thruster Glare Flooding Through Canopy!
    if (uRedBurst > 0.004 || uFlameGlow > 0.004) {
        vec3 L_burst = normalize(Z_up * 0.35 + V * 0.65);
        float bWrap = 0.35 + 0.65 * max(dot(N, L_burst), 0.0);
        vec3 burstRad = vec3(2.35, 0.24, 0.06) * uRedBurst + vec3(1.65, 0.68, 0.14) * uFlameGlow;
        lo += (albedo * (1.0 - metal * 0.5) * 0.55 + F0 * 0.70) * burstRad * bWrap;
    }

    // 4) Glowing Cockpit Instrument Dials, Radar Screens & Indicator Lamps
    float emisPulse = 0.92 + 0.08 * sin(uTime * 3.4);
    lo += emissive * (2.15 * emisPulse + 0.55 * uRedBurst);

    vec3 outSrgb = linToSrgbC(acesC(lo));
    // Strict XREAL non-zero dark floor (#101318 = RGB 16,19,24 -> 0.063..0.094) so solid hull is 100% opaque!
    outSrgb = max(outSrgb, vec3(0.062, 0.072, 0.088));
    fragColor = vec4(outSrgb, 1.0);
}
)";
#endif

static const char* kGlassVideoVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aFrameUV;
layout(location = 2) in vec2 aUV;

uniform mat4 uMVP;
uniform mat4 uStMat;

out vec2 vFrameUV;
out vec2 vVidUV;

void main() {
    vFrameUV = aFrameUV.xy;
    // aUV is undistorted metric 16:9 UV with (0,1) at bottom-left and (1,0) at top-right;
    // Android SurfaceTexture.getTransformMatrix expects OpenGL (0,0) at bottom-left!
    vec4 st = uStMat * vec4(aUV.x, 1.0 - aUV.y, 0.0, 1.0);
    vVidUV = st.xy;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

static const char* kGlassVideoFS_ES3 = R"(#version 300 es
#extension GL_OES_EGL_image_external_essl3 : require
precision highp float;

in vec2 vFrameUV;
in vec2 vVidUV;

uniform samplerExternalOES uVideoTex;
uniform sampler2D uStandbyTex;
uniform int uVideoActive;
uniform float uRedBurst;
uniform float uTime;
uniform float uCloseProgress; // 0.0 = normal open HUD -> 0..1 = sci-fi cross-flash auto-shutdown!
uniform float uQuadExpand;

out vec4 fragColor;

void main() {
    float p = clamp(uCloseProgress, 0.0, 1.0);
    vec2 c = vFrameUV - vec2(0.5); // [-0.5..+0.5] = exact conformal right-window HUD bounds!

    // ------------------------------------------------------------------------
    // A. Normal Conformal Smart-Glass Mode (p <= 0.001)
    // ------------------------------------------------------------------------
    if (p <= 0.001) {
        // Exact 16:9 full-frame viewport ([0..1]x[0..1] uncropped!) with symmetric rounded corners
        vec2 dEdge = abs(c) * 2.0;
        vec2 q = max(dEdge - vec2(0.958, 0.926), vec2(0.0));
        float cornerDist = length(q * vec2(1.0, 0.5625));
        if (cornerDist > 0.042) discard;

        vec4 baseSample;
        if (uVideoActive == 1) {
            vec3 vcol = texture(uVideoTex, vVidUV).rgb;
            float scan = 0.992 + 0.008 * sin(vFrameUV.y * 520.0 - uTime * 4.0);
            vcol = max(vcol * scan, vec3(0.052, 0.072, 0.102));
            // Electro-optical smart-glass lamination translucency (0.90) so it feels fused into the canopy glass!
            baseSample = vec4(vcol, 0.90);
        } else {
            baseSample = texture(uStandbyTex, clamp(vFrameUV, 0.0, 1.0));
        }

        float borderBand = smoothstep(0.024, 0.038, cornerDist) * (1.0 - smoothstep(0.038, 0.0425, cornerDist));
        vec3 borderCol = mix(vec3(0.36, 0.88, 1.00), vec3(1.00, 0.32, 0.10), clamp(uRedBurst * 1.25, 0.0, 1.0));
        vec3 finalRgb = mix(baseSample.rgb, borderCol, borderBand * 0.90);
        float finalA  = max(baseSample.a, borderBand * 0.92);
        if (finalA < 0.02) discard;
        fragColor = vec4(finalRgb, finalA);
        return;
    }

    // ------------------------------------------------------------------------
    // B. Sci-Fi Holographic Cross-Flash Auto-Close (`全息十字星芒坍缩闪烁消失`)!
    // ------------------------------------------------------------------------
    if (p >= 0.998) discard;

    float scaleY = mix(1.0, 0.010, smoothstep(0.06, 0.48, p));
    float scaleX = mix(1.0, 0.014, smoothstep(0.42, 0.84, p));
    float frameVis = 1.0 - smoothstep(0.46, 0.68, p);

    vec3 outCol = vec3(0.0);
    float outA  = 0.0;

    if (frameVis > 0.01 && abs(c.x) < 0.485 * scaleX && abs(c.y) < 0.480 * scaleY) {
        vec2 sqUV = clamp(vec2(c.x / max(scaleX, 0.01), c.y / max(scaleY, 0.01)) + vec2(0.5), 0.01, 0.99);
        vec4 st = vec4(sqUV.x, 1.0 - sqUV.y, 0.0, 1.0);
        vec3 vcol = (uVideoActive == 1) ? texture(uVideoTex, mix(vVidUV, st.xy, 0.85)).rgb : vec3(0.15, 0.55, 0.85);
        float glitchScan = 0.75 + 0.55 * step(0.0, sin(c.y * 320.0 + p * 95.0));
        vec3 holoTint = mix(vcol, vec3(0.42, 0.94, 1.00), smoothstep(0.02, 0.38, p));
        outCol += holoTint * glitchScan * (1.15 + 0.90 * smoothstep(0.08, 0.42, p)) * frameVis;
        outA = max(outA, 0.92 * frameVis);
    }

    // 2) Blazing Orthogonal Sci-Fi Cross-Starburst (`十字闪烁`) + Expanding Holo Reticle Ring!
    float crossEnv = smoothstep(0.04, 0.22, p) * (1.0 - smoothstep(0.86, 1.00, p));
    // Crisp multi-pulse sci-fi digital flicker (`闪烁`!)
    float flicker  = 0.58 + 0.42 * abs(sin(p * 44.0) * cos(p * 23.0));
    float burstBoost = 1.0 + 0.55 * exp(-pow((p - 0.50) * 6.5, 2.0));

    float spanX = 0.64 * smoothstep(0.03, 0.32, p) * (1.0 - smoothstep(0.60, 0.98, p));
    float spanY = 0.58 * smoothstep(0.12, 0.40, p) * (1.0 - smoothstep(0.58, 0.97, p));

    // Sharp horizontal (—) and vertical (|) laser cross arms + soft outer cyan bloom
    float armH_core = exp(-abs(c.y) * 125.0) * pow(clamp(1.0 - abs(c.x) / max(spanX, 0.002), 0.0, 1.0), 1.25);
    float armH_glow = exp(-abs(c.y) * 28.0)  * pow(clamp(1.0 - abs(c.x) / max(spanX * 1.08, 0.002), 0.0, 1.0), 1.80) * 0.48;

    float armV_core = exp(-abs(c.x) * 105.0) * pow(clamp(1.0 - abs(c.y) / max(spanY, 0.002), 0.0, 1.0), 1.25);
    float armV_glow = exp(-abs(c.x) * 24.0)  * pow(clamp(1.0 - abs(c.y) / max(spanY * 1.08, 0.002), 0.0, 1.0), 1.80) * 0.48;

    // Subtle 45-degree X micro-flare + brilliant diamond singularity center + expanding holo shock-ring
    float dDiag1 = abs(c.x * 0.707 - c.y * 0.707 * 0.60);
    float dDiag2 = abs(c.x * 0.707 + c.y * 0.707 * 0.60);
    float rAniso = length(vec2(c.x, c.y * 0.60));
    float diagX  = (exp(-dDiag1 * 90.0) + exp(-dDiag2 * 90.0)) * exp(-rAniso * 9.5) * 0.42;
    float core   = exp(-rAniso * 15.0) * (1.0 - smoothstep(0.84, 1.0, p)) * 1.55;

    float ringR  = 0.03 + 0.34 * smoothstep(0.16, 0.76, p);
    float ring   = exp(-abs(rAniso - ringR) * 62.0) * (1.0 - smoothstep(0.45, 0.82, p)) * 0.55;

    float whiteCore = (armH_core + armV_core + core + diagX) * crossEnv * flicker * burstBoost;
    float cyanBloom = (armH_glow + armV_glow + ring + core * 0.65) * crossEnv * (0.75 + 0.25 * flicker);

    outCol += vec3(1.00, 1.00, 1.00) * whiteCore * 1.35
            + vec3(0.20, 0.88, 1.00) * cyanBloom * 1.25;
    outA = clamp(max(outA, whiteCore + cyanBloom * 0.90), 0.0, 1.0);

    if (outA < 0.008) discard;
    fragColor = vec4(clamp(outCol, 0.0, 1.0), outA);
}
)";

static const char* kGlassVideoVS_ES2 =
    "attribute vec3 aPos;\n"
    "attribute vec2 aUV;\n"
    "uniform mat4 uMVP;\n"
    "uniform mat4 uStMat;\n"
    "varying vec2 vUV;\n"
    "varying vec2 vVidUV;\n"
    "void main() {\n"
    "    vUV = aUV;\n"
    "    vec4 st = uStMat * vec4(aUV.x, 1.0 - aUV.y, 0.0, 1.0);\n"
    "    vVidUV = st.xy;\n"
    "    gl_Position = uMVP * vec4(aPos, 1.0);\n"
    "}\n";

static const char* kGlassVideoFS_ES2 =
    "#extension GL_OES_EGL_image_external : require\n"
    "precision mediump float;\n"
    "varying vec2 vUV;\n"
    "varying vec2 vVidUV;\n"
    "uniform samplerExternalOES uVideoTex;\n"
    "uniform sampler2D uStandbyTex;\n"
    "uniform int uVideoActive;\n"
    "uniform float uRedBurst;\n"
    "uniform float uTime;\n"
    "uniform float uCloseProgress;\n"
    "void main() {\n"
    "    if (uCloseProgress >= 0.99) discard;\n"
    "    vec4 s = (uVideoActive == 1) ? vec4(max(texture2D(uVideoTex, vVidUV).rgb, vec3(0.06,0.08,0.11)), 0.93)\n"
    "                                 : texture2D(uStandbyTex, vUV);\n"
    "    gl_FragColor = s * (1.0 - uCloseProgress);\n"
    "}\n";

static void build_orbit_and_asteroids() {
    float circle[ORBIT_SEGMENTS * 3];
    for (int i = 0; i < ORBIT_SEGMENTS; ++i) {
        float a = (float)i / (float)ORBIT_SEGMENTS * 2.0f * 3.14159265f;
        circle[i * 3 + 0] = cosf(a);
        circle[i * 3 + 1] = 0.0f;
        circle[i * 3 + 2] = sinf(a);
    }
    glGenVertexArrays(1, &g_orbit_vao);
    glGenBuffers(1, &g_orbit_vbo);
    glBindVertexArray(g_orbit_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_orbit_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(circle), circle, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glBindVertexArray(0);

    float ast[ASTEROID_COUNT * 3];
    unsigned int seed = 1337u;
    for (int i = 0; i < ASTEROID_COUNT; ++i) {
        seed = seed * 1664525u + 1013904223u;
        float u = (float)(seed & 0xFFFFu) / 65535.0f;
        seed = seed * 1664525u + 1013904223u;
        float v = (float)(seed & 0xFFFFu) / 65535.0f;
        seed = seed * 1664525u + 1013904223u;
        float w = (float)(seed & 0xFFFFu) / 65535.0f;
        float r = 0.168f + u * 0.016f;
        float a = v * 2.0f * 3.14159265f;
        ast[i * 3 + 0] = cosf(a) * r;
        ast[i * 3 + 1] = (w - 0.5f) * 0.008f;
        ast[i * 3 + 2] = sinf(a) * r;
    }
    glGenVertexArrays(1, &g_asteroid_vao);
    glGenBuffers(1, &g_asteroid_vbo);
    glBindVertexArray(g_asteroid_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_asteroid_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(ast), ast, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glBindVertexArray(0);

    glGenBuffers(1, &g_dyn_line_vbo);
}

// ============================================================================
// 4B. Flagship Ultra-Photorealistic Uncrewed Lunar Surface Engine (OnePlus 13 Edition)
//     - 672,000-Triangle Multi-Scale Cratered Mare & Ridged Apollo Highland Mesh
//     - 340 Spatial-Hashed 3D Impact Craters (13cm Micro-Pits to 32m Hero Basins)
//     - Dual-Cascade 4096x4096 Hardware Solar Shadow Maps (9.7mm Foreground Precision!)
//     - 2x 2048x2048 Seamless Sub-Millimeter Regolith Albedo/AO & Normal/Sparkle Maps
//     - 4 Cleaved-Basalt Rock Archetypes x 1,850 GPU-Instanced Lunar Rocks & Pebbles
// ============================================================================
#include <memory>

static const char* kLunarSkyVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aColSize;

uniform mat4 uMVP;
out vec3 vStarCol;

void main() {
    vStarCol = aColSize.rgb;
    gl_Position = uMVP * vec4(aPos, 1.0);
    gl_PointSize = aColSize.a;
}
)";

static const char* kLunarSkyFS = R"(#version 300 es
precision highp float;
in vec3 vStarCol;
uniform float uTwinkle;
uniform float uStarGain;
out vec4 fragColor;

void main() {
    vec2 d = gl_PointCoord - vec2(0.5);
    float r2 = dot(d, d);
    if (r2 > 0.25) discard;
    float core = exp(-r2 * 18.0);
    fragColor = vec4(vStarCol * (0.90 + 0.10 * uTwinkle) * uStarGain, core * uStarGain);
}
)";

static const char* kLunarShadowVS = R"(#version 300 es
precision highp float;
precision highp int;
layout(location = 0) in vec3 aPos;
layout(location = 3) in vec4 aInstCol0;
layout(location = 4) in vec4 aInstCol1;
layout(location = 5) in vec4 aInstCol2;
layout(location = 6) in vec4 aInstCol3;

uniform mat4 uLightVP;
uniform int uInstanced;

void main() {
    vec3 localPos = aPos;
    if (uInstanced == 1) {
        mat4 instM = mat4(aInstCol0, aInstCol1, aInstCol2, aInstCol3);
        localPos = (instM * vec4(aPos, 1.0)).xyz;
    }
    gl_Position = uLightVP * vec4(localPos, 1.0);
}
)";

static const char* kLunarShadowFS = R"(#version 300 es
precision highp float;
void main() {
}
)";

static const char* kLunarVS = R"(#version 300 es
precision highp float;
precision highp int;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aSurfMeta;
layout(location = 3) in vec4 aInstCol0;
layout(location = 4) in vec4 aInstCol1;
layout(location = 5) in vec4 aInstCol2;
layout(location = 6) in vec4 aInstCol3;
layout(location = 7) in vec4 aInstParams;

uniform mat4 uVP;
uniform mat4 uLunarModel;
uniform int uIsBoulder;

out vec3 vLunarPos;
out vec3 vLunarNormal;
out vec3 vWorldPos;
out vec3 vObjPos;
out vec2 vSurfMeta;
out vec4 vRockParams;

void main() {
    vec3 lPos = aPos;
    vec3 lNrm = aNormal;
    vObjPos = aPos;
    if (uIsBoulder == 1) {
        mat4 instM = mat4(aInstCol0, aInstCol1, aInstCol2, aInstCol3);
        lPos = (instM * vec4(aPos, 1.0)).xyz;
        // Adjugate-transpose safe normal for non-uniform rock scaling:
        mat3 m3 = mat3(instM);
        vec3 c0 = cross(m3[1], m3[2]);
        vec3 c1 = cross(m3[2], m3[0]);
        vec3 c2 = cross(m3[0], m3[1]);
        lNrm = normalize(c0 * aNormal.x + c1 * aNormal.y + c2 * aNormal.z);
        vSurfMeta = vec2(0.15, 1.0);
        vRockParams = aInstParams;
    } else {
        vSurfMeta = aSurfMeta;
        vRockParams = vec4(1.0, 0.0, -100.0, 1.0);
    }
    vLunarPos = lPos;
    vLunarNormal = normalize(lNrm);
    vec4 wp = uLunarModel * vec4(lPos, 1.0);
    vWorldPos = wp.xyz;
    gl_Position = uVP * wp;
}
)";

static const char* kLunarFS = R"(#version 300 es
precision highp float;
precision highp int;

in vec3 vLunarPos;
in vec3 vLunarNormal;
in vec3 vWorldPos;
in vec3 vObjPos;
in vec2 vSurfMeta;
in vec4 vRockParams;

uniform mat4 uLunarModel;
uniform mat4 uLightVPNear;
uniform mat4 uLightVPFar;
uniform vec3 uSunPos;
uniform vec3 uSunLocalDir;
uniform vec3 uEarthPos;
uniform vec3 uEyePos;
uniform int uIsBoulder;
uniform sampler2D uRegAlbedoTex;
uniform sampler2D uRegNormalTex;
uniform highp sampler2DShadow uShadowNear;
uniform highp sampler2DShadow uShadowFar;

out vec4 fragColor;

float hash31(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float vnoise3(vec3 x) {
    vec3 i = floor(x);
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(mix(hash31(i + vec3(0,0,0)), hash31(i + vec3(1,0,0)), f.x),
            mix(hash31(i + vec3(0,1,0)), hash31(i + vec3(1,1,0)), f.x), f.y),
        mix(mix(hash31(i + vec3(0,0,1)), hash31(i + vec3(1,0,1)), f.x),
            mix(hash31(i + vec3(0,1,1)), hash31(i + vec3(1,1,1)), f.x), f.y), f.z);
}

float sampleCascadePCF(highp sampler2DShadow smap, vec3 proj, float radiusTexels, float refBias) {
    float r = radiusTexels * (1.0 / 4096.0);
    float z = proj.z - refBias;
    // Rotated per-pixel 5-tap sub-texel kernel matching real 0.53-deg vacuum solar disc penumbra
    float ang = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) * 6.2831853;
    float ca = cos(ang) * r;
    float sa = sin(ang) * r;
    float s = texture(smap, vec3(proj.xy, z)) * 0.28;
    s += texture(smap, vec3(proj.xy + vec2( ca,  sa), z)) * 0.18;
    s += texture(smap, vec3(proj.xy + vec2(-sa,  ca), z)) * 0.18;
    s += texture(smap, vec3(proj.xy + vec2(-ca, -sa), z)) * 0.18;
    s += texture(smap, vec3(proj.xy + vec2( sa, -ca), z)) * 0.18;
    return s;
}

void main() {
    vec3 N_geom_local = normalize(vLunarNormal);
    vec3 V = normalize(uEyePos - vWorldPos);
    vec3 L = normalize(uSunPos - vWorldPos);
    vec3 E = normalize(uEarthPos - vWorldPos);
    float distEye = length(uEyePos - vWorldPos);

    // ------------------------------------------------------------------------
    // 1. Dual-Cascade 4096x4096 Hardware Solar Shadow Map (9.7mm Near + 7cm Far)
    // ------------------------------------------------------------------------
    float cosSunGeom = clamp(dot(N_geom_local, uSunLocalDir), 0.0, 1.0);
    vec3 pNear = vLunarPos + N_geom_local * mix(0.022, 0.005, cosSunGeom);
    vec3 projNear = (uLightVPNear * vec4(pNear, 1.0)).xyz * 0.5 + 0.5;
    float nearEdge = max(abs(projNear.x - 0.5), abs(projNear.y - 0.5));

    float sunShadow = 1.0;
    if (nearEdge < 0.485 && projNear.z > 0.002 && projNear.z < 0.998) {
        float sNear = sampleCascadePCF(uShadowNear, projNear, 1.55, 0.00038);
        if (nearEdge > 0.425) {
            vec3 pFar = vLunarPos + N_geom_local * mix(0.15, 0.04, cosSunGeom);
            vec3 projFar = (uLightVPFar * vec4(pFar, 1.0)).xyz * 0.5 + 0.5;
            float sFar = (max(abs(projFar.x - 0.5), abs(projFar.y - 0.5)) < 0.495)
                       ? sampleCascadePCF(uShadowFar, projFar, 0.95, 0.00058) : 1.0;
            sunShadow = mix(sNear, sFar, smoothstep(0.425, 0.485, nearEdge));
        } else {
            sunShadow = sNear;
        }
    } else {
        vec3 pFar = vLunarPos + N_geom_local * mix(0.15, 0.04, cosSunGeom);
        vec3 projFar = (uLightVPFar * vec4(pFar, 1.0)).xyz * 0.5 + 0.5;
        if (max(abs(projFar.x - 0.5), abs(projFar.y - 0.5)) < 0.495 && projFar.z > 0.002 && projFar.z < 0.998) {
            sunShadow = sampleCascadePCF(uShadowFar, projFar, 0.95, 0.00058);
        }
    }

    // ------------------------------------------------------------------------
    // 2. 3-Octave Non-Repeating 2048x2048 Soft Velvety Lunar Flour Sampling
    //    (Silky-fine porous moon dust, soft dimples & zero harsh gravel!)
    // ------------------------------------------------------------------------
    const mat2 rot37 = mat2( 0.7986355, -0.6018150, 0.6018150,  0.7986355);
    const mat2 rot61 = mat2( 0.4848096,  0.8746197, -0.8746197, 0.4848096);

    vec2 uvFine  = vLunarPos.xz * 2.10;
    vec2 uvMeso  = (rot37 * vLunarPos.xz) * 0.44 + vec2(0.31, 0.73);
    vec2 uvMacro = (rot61 * vLunarPos.xz) * 0.082 + vec2(0.67, 0.19);

    vec4 albFine  = texture(uRegAlbedoTex, uvFine);
    vec4 albMeso  = texture(uRegAlbedoTex, uvMeso);
    vec4 albMacro = texture(uRegAlbedoTex, uvMacro);

    vec4 nrmFine  = texture(uRegNormalTex, uvFine);
    vec4 nrmMeso  = texture(uRegNormalTex, uvMeso);
    vec4 nrmMacro = texture(uRegNormalTex, uvMacro);

    float nearDetail = 1.0 - smoothstep(5.0, 30.0, distEye);
    float midDetail  = 1.0 - smoothstep(18.0, 96.0, distEye);

    // Gentle velvety powder normal amplitudes (plush soft lunar flour, never harsh concrete)
    vec2 tnFine  = (nrmFine.xy  * 2.0 - 1.0) * (0.52 * nearDetail);
    vec2 tnMeso  = (nrmMeso.xy  * 2.0 - 1.0) * (0.44 * midDetail);
    vec2 tnMacro = (nrmMacro.xy * 2.0 - 1.0) * 0.28;
    vec2 tnTotal = tnFine + tnMeso + tnMacro;

    vec3 T_loc = normalize(vec3(1.0, 0.0, 0.0) - N_geom_local * N_geom_local.x);
    vec3 B_loc = normalize(vec3(0.0, 0.0, 1.0) - N_geom_local * N_geom_local.z);

    vec3 regolithBase = mix(albMacro.rgb, albMeso.rgb, 0.50);
    regolithBase = mix(regolithBase, albFine.rgb, 0.42 * nearDetail);
    float cavityAO = mix(1.0, albFine.a * albMeso.a, 0.28 + 0.28 * nearDetail);
    float sparkleMask = nrmFine.a;
    float microH = mix(nrmMeso.b, nrmFine.b, nearDetail);

    vec3 N_local = N_geom_local;
    vec3 baseAlbedo = regolithBase;

    if (uIsBoulder == 1) {
        // Distant Dust-Draped Lunar Basalt Rock + Deep Soft Regolith Dust Collar
        float hAboveSoil = vLunarPos.y - vRockParams.z;
        float dustCollar = 1.0 - smoothstep(0.002, 0.085 * clamp(vRockParams.w * 3.5, 0.6, 2.4), hAboveSoil);

        vec3 rp = vObjPos * 6.0 + vec3(vRockParams.y * 5.3);
        float vesicA = vnoise3(rp * 2.2);
        float vesicB = vnoise3(rp * 5.4);
        float pits   = smoothstep(0.68, 0.24, vesicB);
        float epsR   = 0.04;
        float gx = vnoise3((rp + vec3(epsR, 0.0, 0.0)) * 3.2) - vnoise3((rp - vec3(epsR, 0.0, 0.0)) * 3.2);
        float gy = vnoise3((rp + vec3(0.0, epsR, 0.0)) * 3.2) - vnoise3((rp - vec3(0.0, epsR, 0.0)) * 3.2);
        float gz = vnoise3((rp + vec3(0.0, 0.0, epsR)) * 3.2) - vnoise3((rp - vec3(0.0, 0.0, epsR)) * 3.2);
        vec3 rockN = normalize(N_geom_local - vec3(gx, gy, gz) * (0.55 * nearDetail + 0.18));

        float clastMask = smoothstep(0.56, 0.74, vesicA);
        vec3 darkBasalt = vec3(0.105, 0.104, 0.102);
        vec3 paleBreccia = vec3(0.195, 0.192, 0.184);
        vec3 rockCol = mix(darkBasalt, paleBreccia, clamp(vRockParams.y * 0.5 + 0.40 + clastMask * 0.28, 0.0, 1.0));
        rockCol *= vRockParams.x * (0.86 + 0.22 * pits);

        vec3 soilN = normalize(N_geom_local + T_loc * tnTotal.x + B_loc * tnTotal.y);
        N_local = normalize(mix(rockN, soilN, dustCollar * 0.92));
        baseAlbedo = mix(rockCol, regolithBase * 1.02, dustCollar * 0.94);
        cavityAO = mix(0.84 + 0.16 * pits, cavityAO, dustCollar);
        sparkleMask = mix(smoothstep(0.82, 0.96, vesicB), sparkleMask, dustCollar);
    } else {
        N_local = normalize(N_geom_local + T_loc * tnTotal.x + B_loc * tnTotal.y);
        float ejectaBright = 1.0 + 0.14 * vSurfMeta.x;
        baseAlbedo = regolithBase * ejectaBright;
        cavityAO *= mix(1.0, vSurfMeta.y, 0.65);
    }

    vec3 N = normalize(mat3(uLunarModel) * N_local);
    vec3 N0 = normalize(mat3(uLunarModel) * N_geom_local);

    // Plush subsurface-wrapped powder terminator (90%-porosity fluffy lunar top-dust!)
    float rawNdl = dot(N, L);
    float ndl = max(rawNdl, 0.0);
    float ndv = max(dot(N, V), 0.02);
    float powderWrap = pow(clamp(rawNdl * 0.82 + 0.18, 0.0, 1.0), 0.86);
    float geomTerm = (uIsBoulder == 1)
                   ? smoothstep(-0.015, 0.055, dot(N0, L))
                   : smoothstep(-0.055, 0.115, dot(N0, L));
    float microSoft = 0.88 + 0.12 * smoothstep(0.25, 0.75, microH);
    float totalShadow = sunShadow * geomTerm;

    // ------------------------------------------------------------------------
    // 3. Plush Porous-Powder Photometry (Hapke + Oren-Nayar + Velvet Dust Sheen)
    // ------------------------------------------------------------------------
    float lommel = mix(ndl / (ndl + ndv * 0.72 + 0.022), powderWrap * 0.74, 0.42) * microSoft;

    // Antisolar opposition surge + grazing matte-velvet fluffy dust sheen (gives tactile softness!)
    float cosPhase = clamp(dot(L, V), -1.0, 1.0);
    float oppAngle = acos(cosPhase);
    float hapkeSurge = 1.0 + 0.40 / (1.0 + oppAngle * 3.8);
    float velvetSheen = pow(1.0 - ndv, 2.15) * (0.14 + 0.16 * powderWrap);
    float forwardScatter = pow(clamp(dot(-L, V), 0.0, 1.0), 3.4) * pow(1.0 - ndv, 1.65) * 0.44;

    vec3 sunIrradiance = vec3(3.55, 3.51, 3.43);
    vec3 directCol = baseAlbedo * sunIrradiance * (lommel * hapkeSurge + velvetSheen + forwardScatter);

    // Delicate fine stardust shimmer in sunlit powder
    vec3 H = normalize(L + V);
    float specFacet = pow(max(dot(N, H), 0.0), 36.0);
    float crystalSpark = smoothstep(0.82, 0.985, sparkleMask) * nearDetail * totalShadow * (0.22 + 0.78 * specFacet);
    directCol += vec3(1.0, 0.985, 0.95) * crystalSpark * 0.15;

    // ------------------------------------------------------------------------
    // 4. Serene Lunar Night Shadows + Gentle Cool-Silver Earthshine & Starlight
    // ------------------------------------------------------------------------
    float earthFacing = max(dot(N, E), 0.0);
    vec3 earthshine = vec3(0.0046, 0.0068, 0.0112) * (0.30 + 0.70 * earthFacing) * cavityAO;

    vec3 hdr = directCol * totalShadow + earthshine * (1.0 - totalShadow * 0.72);

    vec3 mapped = (hdr * (1.0 + hdr * 0.15)) / (1.0 + hdr * 0.90);
    mapped = pow(max(mapped, vec3(0.0)), vec3(0.94));

    fragColor = vec4(clamp(mapped, 0.0, 1.0), 1.0);
}
)";

// Lightweight Initial/Classic Lunar Surface Shader (40k-tri vertex-baked shadows, ultra-low GPU power!)
static const char* kLunarClassicVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aUvShadow;

uniform mat4 uMVP;
uniform mat4 uModel;

out vec3 vLocalPos;
out vec3 vWorldPos;
out vec3 vWorldNormal;
out vec2 vRegUV;
out float vTerrainShadow;

void main() {
    vLocalPos = aPos;
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vWorldNormal = normalize(mat3(uModel) * aNormal);
    vRegUV = aUvShadow.xy;
    vTerrainShadow = aUvShadow.z;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

static const char* kLunarClassicFS = R"(#version 300 es
precision highp float;
in vec3 vLocalPos;
in vec3 vWorldPos;
in vec3 vWorldNormal;
in vec2 vRegUV;
in float vTerrainShadow;

uniform vec3 uSunPos;
uniform vec3 uEarthPos;
uniform vec3 uEyePos;
uniform sampler2D uMoonTex;
uniform int uHasMoonTex;

out vec4 fragColor;

float hash3c(vec3 p) {
    p = fract(p * 0.3183099 + vec3(0.11, 0.23, 0.37));
    p *= 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float noise3c(vec3 x) {
    vec3 i = floor(x);
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(mix(hash3c(i + vec3(0,0,0)), hash3c(i + vec3(1,0,0)), f.x),
            mix(hash3c(i + vec3(0,1,0)), hash3c(i + vec3(1,1,0)), f.x), f.y),
        mix(mix(hash3c(i + vec3(0,0,1)), hash3c(i + vec3(1,0,1)), f.x),
            mix(hash3c(i + vec3(0,1,1)), hash3c(i + vec3(1,1,1)), f.x), f.y), f.z);
}

float fbm3c(vec3 p) {
    float v = 0.0, a = 0.5;
    for (int i = 0; i < 3; ++i) {
        v += a * noise3c(p);
        p = p * 2.07 + vec3(3.1, 7.4, 2.9);
        a *= 0.5;
    }
    return v;
}

vec2 smoothMoonUV(vec2 p) {
    return vec2(p.x, 0.5 - 0.38 * cos(p.y * 6.2831853));
}

void main() {
    vec3 N0 = normalize(vWorldNormal);
    vec3 V  = normalize(uEyePos - vWorldPos);
    vec3 L  = normalize(uSunPos - vWorldPos);
    vec3 E  = normalize(uEarthPos - vWorldPos);
    float distEye = length(uEyePos - vWorldPos);

    vec3 texMacro = vec3(0.56, 0.55, 0.53);
    vec3 texMicro = vec3(0.56, 0.55, 0.53);
    if (uHasMoonTex == 1) {
        mat2 rot = mat2(0.7986, -0.6018, 0.6018, 0.7986);
        texMacro = texture(uMoonTex, smoothMoonUV(vRegUV * 0.022)).rgb;
        texMicro = texture(uMoonTex, smoothMoonUV((rot * vRegUV) * 0.105)).rgb;
    }

    float fineGrain = fbm3c(vLocalPos * 2.1);
    float detailFade = 1.0 - smoothstep(16.0, 82.0, distEye);
    float eps = 0.18;
    float hx = fbm3c((vLocalPos + vec3(eps, 0.0, 0.0)) * 2.1);
    float hz = fbm3c((vLocalPos + vec3(0.0, 0.0, eps)) * 2.1);
    float bumpAmp = 0.58 * (0.30 + 0.70 * detailFade);
    vec3 N = normalize(N0 - vec3((hx - fineGrain) * bumpAmp, 0.0, (hz - fineGrain) * bumpAmp));

    float ndl = max(dot(N, L), 0.0);
    float ndv = max(dot(N, V), 0.02);
    float lommel = (ndl / max(ndl + ndv * 0.78, 0.04)) * 1.42;
    float cosPhase = clamp(dot(L, V), -1.0, 1.0);
    float oppSurge = 1.0 + 0.30 * pow(clamp(cosPhase * 0.5 + 0.5, 0.0, 1.0), 4.0);
    float shadow = smoothstep(0.02, 0.92, vTerrainShadow) * smoothstep(-0.02, 0.09, dot(N0, L) + 0.03);

    vec3 baseAlbedo = mix(texMacro, texMicro, 0.40) * (0.86 + 0.28 * fineGrain);
    float lum = dot(baseAlbedo, vec3(0.299, 0.587, 0.114));
    vec3 regolithAlbedo = mix(vec3(lum * 1.01, lum * 1.00, lum * 0.98), baseAlbedo, 0.28);

    float earthFacing = max(dot(N, E), 0.0);
    vec3 earthshine = vec3(0.040, 0.056, 0.086) * (0.45 + 0.55 * earthFacing);
    vec3 directSun = regolithAlbedo * (lommel * oppSurge) * vec3(1.03, 1.00, 0.96);

    vec3 col = earthshine * (1.0 - shadow * 0.72) + directSun * shadow;
    col = max(col, vec3(0.024, 0.027, 0.034));
    fragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
)";

static const char* kLunarVacuumSkyVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
out vec2 vNDC;

void main() {
    vNDC = aPos.xy * 2.0;
    gl_Position = vec4(vNDC, 1.0, 1.0);
}
)";

static const char* kLunarVacuumSkyFS = R"(#version 300 es
precision highp float;
in vec2 vNDC;

uniform vec3 uCamRight;
uniform vec3 uCamUp;
uniform vec3 uCamFwd;
uniform vec4 uFovTan;    // x=left_tan(-), y=right_tan(+), z=bottom_tan(-), w=top_tan(+)
uniform mat3 uSkyInvRot; // World dir -> Lunar-local sky dir
uniform vec3 uSunDir;    // Normalized world-space Sun direction

out vec4 fragColor;

float hash13(vec3 p3) {
    p3 = fract(p3 * 0.1031);
    p3 += dot(p3, p3.zyx + 31.32);
    return fract((p3.x + p3.y) * p3.z);
}

float vnoise3(vec3 x) {
    vec3 i = floor(x);
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(mix(hash13(i + vec3(0,0,0)), hash13(i + vec3(1,0,0)), f.x),
            mix(hash13(i + vec3(0,1,0)), hash13(i + vec3(1,1,0)), f.x), f.y),
        mix(mix(hash13(i + vec3(0,0,1)), hash13(i + vec3(1,0,1)), f.x),
            mix(hash13(i + vec3(0,1,1)), hash13(i + vec3(1,1,1)), f.x), f.y), f.z);
}

void main() {
    vec2 uv = vNDC * 0.5 + 0.5;
    float vx = mix(uFovTan.x, uFovTan.y, uv.x);
    float vy = mix(uFovTan.z, uFovTan.w, uv.y);
    vec3 d = normalize(uCamFwd + uCamRight * vx + uCamUp * vy);
    vec3 dSky = normalize(uSkyInvRot * d);

    // Exact C-infinity angular distance to Sun (avoids acos(1.0) precision quantization inside solar disc)
    vec3 S = normalize(uSunDir);
    float cs = clamp(dot(d, S), -1.0, 1.0);
    float a  = atan(length(cross(d, S)), cs);

    // Dreamy overhead Milky Way star-cloud band arching across the zenith when lying back stargazing!
    float galPlane = dot(dSky, normalize(vec3(0.68, 0.22, 0.70)));
    float bandCore = exp(-galPlane * galPlane * 14.0);
    float bandWide = exp(-galPlane * galPlane * 3.8);
    float dustA = vnoise3(dSky * 4.2) * 0.60 + vnoise3(dSky * 10.5) * 0.40;
    float rift  = smoothstep(0.32, 0.74, vnoise3(dSky * 7.8 + vec3(2.1, -1.4, 3.3)));
    vec3 mw = (vec3(0.052, 0.066, 0.098) * bandWide * 0.45
             + vec3(0.095, 0.092, 0.118) * bandCore * smoothstep(0.24, 0.85, dustA) * (0.45 + 0.55 * rift))
             * smoothstep(-0.05, 0.25, dSky.y);

    // Visor tangent basis around Sun for diffraction starburst & horizontal anamorphic visor streak
    vec3 refUp = (abs(dot(S, uCamUp)) < 0.94) ? uCamUp : uCamRight;
    vec3 su = normalize(cross(refUp, S));
    vec3 sv = cross(S, su);
    float px = dot(d, su);
    float py = dot(d, sv);
    float pLen = length(vec2(px, py));
    float ang = (pLen > 1e-5) ? atan(py, px) : 0.0;
    float spikeMask = smoothstep(0.002, 0.012, a);

    // Unfiltered Blinding White-Hot Vacuum Solar Photosphere + Physical Cauchy/Exp Glare + Visor Optics
    float R = 0.0165;
    float disc = smoothstep(R * 1.06, R * 0.90, a);
    float glow = exp(-a * 26.0) * 1.28
               + (0.0009 / (a * a + 0.0009)) * 0.56
               + exp(-a * 5.5) * 0.16;
    float spikes = (pow(abs(cos(ang * 3.0)), 90.0) * exp(-a * 5.0) * 0.85
                  + pow(abs(cos(ang * 6.0 + 0.4)), 40.0) * exp(-a * 11.0) * 0.35) * spikeMask;
    float streak = exp(-abs(py) * 260.0) * exp(-a * 3.2) * 0.55;
    float halo   = exp(-pow((a - 0.21) * 34.0, 2.0)) * 0.045;

    vec3 sunCol = vec3(1.0, 0.985, 0.95) * (disc * 3.0 + glow)
                + vec3(1.0, 0.90, 0.74)  * (spikes + streak)
                + vec3(0.70, 0.80, 1.00) * halo;

    float wash = smoothstep(0.10, 0.75, a);
    vec3 c = mw * wash + sunCol;
    c = c / (1.0 + max(c - 0.82, vec3(0.0)) * 0.55);

    float sig = smoothstep(0.001, 0.012, max(c.r, max(c.g, c.b)));
    float dither = ((fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - 0.5) / 255.0) * sig;
    fragColor = vec4(clamp(c + dither, 0.0, 1.0), 1.0);
}
)";

// ============================================================================
// 4C. Real-Time Stereo 3D Gaussian Splatting (3DGS) EWA Shaders (.ply / .splat)
// ============================================================================
static const char* kSplatVS = R"(#version 300 es
precision highp float;
precision highp int;
layout(location = 0) in vec2 aCorner;
layout(location = 1) in uint aSplatId;

uniform highp sampler2D uSplatTex;
uniform mat4 uSplatModel;
uniform mat4 uView;
uniform mat4 uProj;
uniform vec2 uViewport;

out vec2 vCorner;
out vec4 vColor;

void main() {
    int id = int(aSplatId);
    int row = id >> 10;
    int col = (id & 1023) * 3;

    vec4 d0 = texelFetch(uSplatTex, ivec2(col + 0, row), 0);
    vec4 d2 = texelFetch(uSplatTex, ivec2(col + 2, row), 0);

    vec4 pWorld = uSplatModel * vec4(d0.xyz, 1.0);
    vec4 pCam4  = uView * pWorld;
    vec3 t      = pCam4.xyz;
    float depth = -t.z;
    if (depth < 0.08) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    vec4 clip = uProj * pCam4;
    vec2 ndc  = clip.xy / clip.w;
    if (abs(ndc.x) > 1.38 || abs(ndc.y) > 1.38) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    float rg = d0.w;
    float g8 = floor(rg * (1.0 / 256.0));
    float r8 = rg - g8 * 256.0;
    float ba = d2.z;
    float a8 = floor(ba * (1.0 / 256.0));
    float b8 = ba - a8 * 256.0;
    vec4 colRGBA = vec4(r8, g8, b8, a8) * (1.0 / 255.0);
    if (colRGBA.a < 0.005) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    vec4 d1 = texelFetch(uSplatTex, ivec2(col + 1, row), 0);
    mat3 Vrk = mat3(
        d1.x, d1.y, d1.z,
        d1.y, d1.w, d2.x,
        d1.z, d2.x, d2.y
    );

    mat3 W = mat3(uView) * mat3(uSplatModel);
    mat3 covCam = W * Vrk * transpose(W);

    float limX = 1.30 / max(uProj[0][0], 0.1);
    float limY = 1.30 / max(uProj[1][1], 0.1);
    float txz = clamp(t.x / depth, -limX, limX);
    float tyz = clamp(t.y / depth, -limY, limY);

    float fx = 0.5 * uViewport.x * uProj[0][0];
    float fy = 0.5 * uViewport.y * uProj[1][1];

    vec3 j0 = vec3(fx / depth, 0.0, (fx * txz) / depth);
    vec3 j1 = vec3(0.0, fy / depth, (fy * tyz) / depth);
    vec3 cj0 = covCam * j0;
    vec3 cj1 = covCam * j1;

    float cov00 = dot(j0, cj0) + 0.3;
    float cov01 = dot(j0, cj1);
    float cov11 = dot(j1, cj1) + 0.3;

    float mid = 0.5 * (cov00 + cov11);
    float halfDiff = 0.5 * (cov00 - cov11);
    float disc = length(vec2(halfDiff, cov01));
    float lambda1 = max(mid + disc, 0.1);
    float lambda2 = max(mid - disc, 0.1);

    // Filter out sub-pixel dust or degenerate camera-hugging splats
    float r1 = min(2.828427 * sqrt(lambda1), 960.0);
    float r2 = min(2.828427 * sqrt(lambda2), 960.0);
    if (r1 < 0.35) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    vec2 v1;
    if (abs(cov01) > 1e-5) {
        v1 = normalize(vec2(cov01, lambda1 - cov00));
    } else {
        v1 = (cov00 >= cov11) ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
    }
    vec2 v2 = vec2(-v1.y, v1.x);

    vec2 pixOffset = aCorner.x * r1 * v1 + aCorner.y * r2 * v2;
    gl_Position = vec4(ndc + pixOffset * (2.0 / uViewport), clamp(clip.z / clip.w, -0.999, 0.999), 1.0);
    vCorner = aCorner;
    vColor  = colRGBA;
}
)";

static const char* kSplatFS = R"(#version 300 es
precision highp float;
in vec2 vCorner;
in vec4 vColor;
out vec4 fragColor;

void main() {
    float r2 = dot(vCorner, vCorner);
    if (r2 > 1.0) discard;
    float alpha = vColor.a * exp(-4.0 * r2);
    if (alpha < 0.004) discard;
    fragColor = vec4(vColor.rgb * alpha, alpha);
}
)";

// Local Lunar Sky Directions (+X=right, +Y=up, -Z=forward horizon):
// - 4K Earth: ~24 deg left of forward, ~18.5 deg above lunar crater rim
// - Unfiltered Blinding White-Hot Vacuum Sun: ~49.5 deg right of forward, ~22.0 deg above lunar horizon
static Vec3 get_lunar_earth_local_dir() {
    return v3_norm({-0.382f, 0.318f, -0.868f});
}

static Vec3 get_lunar_sun_local_dir() {
    return v3_norm({0.705f, 0.375f, -0.602f});
}

struct LunarCraterSpec {
    float cx, cz, radius, depth, freshness, phase;
    bool central_peak;
};

static const LunarCraterSpec kLunarCraters[] = {
    // Immediate 0..12m sanctuary around user is kept flat, gentle & pillow-soft!
    // Mid-field ancient dust-softened Mare Tranquillitatis saucer craters (13m - 48m)
    { -7.2f, -15.5f,  4.20f, 0.52f, 0.38f, 1.1f, false},
    {  9.4f, -16.8f,  4.80f, 0.58f, 0.42f, 2.7f, false},
    {-11.5f, -25.0f,  9.20f, 1.48f, 0.52f, 1.9f, true },
    { 15.8f, -22.5f,  7.60f, 1.22f, 0.48f, 4.6f, false},
    {  2.4f, -38.5f, 12.60f, 2.05f, 0.56f, 0.8f, true },
    {-24.5f, -13.0f,  8.40f, 1.30f, 0.36f, 2.3f, false},
    { 26.5f,  -6.5f,  8.80f, 1.42f, 0.45f, 3.9f, false},
    // 360-degree surrounding & distant basin craters
    {-17.5f,  19.5f,  7.80f, 1.20f, 0.38f, 5.5f, false},
    { 13.5f,  24.0f,  9.20f, 1.45f, 0.50f, 1.4f, true },
    { -3.5f,  16.5f,  4.10f, 0.48f, 0.34f, 2.9f, false},
    {-36.0f, -35.0f, 15.00f, 2.55f, 0.48f, 4.1f, true },
    { 34.5f, -38.5f, 14.20f, 2.40f, 0.52f, 0.3f, true },
    {-42.0f,  16.0f, 13.50f, 2.15f, 0.36f, 3.1f, false},
    { 38.0f,  28.0f, 14.00f, 2.25f, 0.46f, 5.8f, true },
    {  0.0f,  46.0f, 15.80f, 2.60f, 0.44f, 2.0f, true }
};

// 64 Gentle Ancient Dust-Softened Saucer Depressions (kept outside the calm foreground bed!)
static const int NUM_MICRO_CRATERS = 64;
static LunarCraterSpec g_micro_craters[NUM_MICRO_CRATERS];
static const int CRATER_GRID_DIM = 64;
static const float CRATER_GRID_HALF = 46.0f;
static int g_crater_grid_head[CRATER_GRID_DIM * CRATER_GRID_DIM];
struct CraterGridNode { int crater_idx; int next; };
static CraterGridNode g_crater_grid_nodes[16384];
static int g_crater_grid_node_count = 0;
static bool g_micro_craters_ready = false;

static inline float fast_hash21(int ix, int iz) {
    uint32_t n = (uint32_t)ix * 374761393u + (uint32_t)iz * 668265263u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return (float)((n ^ (n >> 16)) & 0xFFFFu) * (1.0f / 65535.0f);
}

static float vnoise2_terrain(float x, float z) {
    int ix = (int)floorf(x);
    int iz = (int)floorf(z);
    float fx = x - (float)ix;
    float fz = z - (float)iz;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fz = fz * fz * (3.0f - 2.0f * fz);
    float a = fast_hash21(ix,     iz);
    float b = fast_hash21(ix + 1, iz);
    float c = fast_hash21(ix,     iz + 1);
    float d = fast_hash21(ix + 1, iz + 1);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fz;
}

static float fbm2_mare(float x, float z) {
    float v = 0.0f, amp = 0.5f;
    for (int i = 0; i < 4; ++i) {
        v += amp * (vnoise2_terrain(x, z) * 2.0f - 1.0f);
        float nx = x * 1.92f - z * 0.84f + 13.7f;
        float nz = x * 0.84f + z * 1.92f - 7.3f;
        x = nx; z = nz;
        amp *= 0.48f;
    }
    return v;
}

static float ridged_highland2(float x, float z) {
    float sum = 0.0f, amp = 0.52f, weight = 1.0f;
    for (int i = 0; i < 5; ++i) {
        float n = 1.0f - fabsf(vnoise2_terrain(x, z) * 2.0f - 1.0f);
        n = n * n * weight;
        weight = clampf(n * 1.85f, 0.0f, 1.0f);
        sum += n * amp;
        float nx = x * 1.88f + z * 0.92f + 19.1f;
        float nz = -x * 0.92f + z * 1.88f + 5.7f;
        x = nx; z = nz;
        amp *= 0.50f;
    }
    return sum;
}

static void init_lunar_micro_craters_once() {
    if (g_micro_craters_ready) return;
    for (int i = 0; i < CRATER_GRID_DIM * CRATER_GRID_DIM; ++i) g_crater_grid_head[i] = -1;
    g_crater_grid_node_count = 0;

    uint32_t seed = 19721211u; // Apollo 17 Taurus-Littrow landing seed
    auto rnd = [&]() -> float {
        seed = seed * 1664525u + 1013904223u;
        return (float)((seed >> 8) & 0xFFFFu) * (1.0f / 65535.0f);
    };

    const float cell_sz = (2.0f * CRATER_GRID_HALF) / (float)CRATER_GRID_DIM;
    for (int ci = 0; ci < NUM_MICRO_CRATERS; ++ci) {
        float u_dist = rnd();
        // Keep a wide 9.5m gentle flat dust sanctuary around the stargazer!
        float dist = 9.5f + powf(u_dist, 1.15f) * 34.0f;
        float ang = (ci < 46) ? ((rnd() - 0.5f) * 4.4f) : ((rnd() - 0.5f) * 6.2831853f);
        float cx = sinf(ang) * dist;
        float cz = -cosf(ang) * dist;

        // Softly-rounded ancient saucer depressions blanketed in thick lunar powder
        float R = 0.65f + powf(rnd(), 1.6f) * 2.10f;
        float freshness = 0.14f + 0.34f * rnd();
        float depth = R * (0.065f + 0.055f * freshness);

        g_micro_craters[ci] = {cx, cz, R, depth, freshness, rnd() * 6.2831853f, false};

        float reach = R * 2.35f;
        int gx0 = std::max(0, (int)floorf((cx - reach + CRATER_GRID_HALF) / cell_sz));
        int gx1 = std::min(CRATER_GRID_DIM - 1, (int)floorf((cx + reach + CRATER_GRID_HALF) / cell_sz));
        int gz0 = std::max(0, (int)floorf((cz - reach + CRATER_GRID_HALF) / cell_sz));
        int gz1 = std::min(CRATER_GRID_DIM - 1, (int)floorf((cz + reach + CRATER_GRID_HALF) / cell_sz));
        for (int gz = gz0; gz <= gz1; ++gz) {
            for (int gx = gx0; gx <= gx1; ++gx) {
                if (g_crater_grid_node_count < (int)(sizeof(g_crater_grid_nodes) / sizeof(g_crater_grid_nodes[0]))) {
                    int cell = gz * CRATER_GRID_DIM + gx;
                    int nid = g_crater_grid_node_count++;
                    g_crater_grid_nodes[nid] = {ci, g_crater_grid_head[cell]};
                    g_crater_grid_head[cell] = nid;
                }
            }
        }
    }
    g_micro_craters_ready = true;
}

static inline void accum_crater_profile(const LunarCraterSpec& c, float x, float z, float& h, float& ejecta) {
    float dx = x - c.cx;
    float dz = z - c.cz;
    float R0 = c.radius;
    float d2 = dx * dx + dz * dz;
    if (d2 > R0 * R0 * 5.4f) return;

    float th = atan2f(dz, dx);
    // Natural polygonal/scalloped fracture rim perturbation (no artificial lathe-turned circles!)
    float rim_mod = 1.0f + 0.042f * sinf(3.0f * th + c.phase)
                         + 0.026f * cosf(5.0f * th - 1.7f * c.phase)
                         + 0.015f * sinf(8.0f * th + 2.3f * c.phase);
    float R = R0 * rim_mod;
    float u = sqrtf(d2) / R;
    float D = c.depth;
    float fresh = c.freshness;

    if (u < 1.0f) {
        // Smooth C2 saucer bowls softened by meters of soft regolith dust
        float wall_exp = 1.35f + 0.45f * (1.0f - fresh);
        h -= D * powf(1.0f - u * u, wall_exp);
        if (c.central_peak) {
            h += (D * 0.30f) * expf(-u * u * 14.0f);
        }
        if (fresh > 0.45f && u > 0.72f) {
            ejecta = fmaxf(ejecta, (fresh - 0.35f) * smoothstepf(0.72f, 0.98f, u) * 0.65f);
        }
    }
    // Softly-rounded dust-draped rim swell
    float rim_w = 0.13f + 0.10f * (1.0f - fresh);
    float du = u - 1.03f;
    float rim = (D * (0.16f + 0.14f * fresh)) * expf(-(du * du) / rim_w);
    h += rim;

    if (u >= 0.94f && u < 2.28f && fresh > 0.50f) {
        float rays = 0.58f + 0.42f * (0.5f + 0.5f * sinf(7.0f * th + c.phase * 1.3f) * cosf(4.0f * th - c.phase));
        float apron = expf(-fmaxf(0.0f, u - 1.0f) * 2.4f);
        ejecta = fmaxf(ejecta, fresh * apron * rays);
    }
}

static float raw_lunar_height_and_meta(float x, float z, float* out_ejecta) {
    init_lunar_micro_craters_once();
    float r = sqrtf(x * x + z * z);
    float ang = atan2f(x, -z); // 0 = forward (-Z), -ve = left (Earth), +ve = right (Sun)

    // Calm, flat-rolling, pillow-soft Mare Tranquillitatis dust bed right around the stargazer!
    float calm_env = 0.22f + 0.78f * smoothstepf(2.5f, 13.5f, r);
    float h = (0.20f * fbm2_mare(x * 0.048f + 3.1f, z * 0.048f - 1.7f)
             + 0.042f * fbm2_mare(x * 0.19f - 5.2f, z * 0.19f + 4.4f)
             + 0.010f * fbm2_mare(x * 0.65f + 1.3f, z * 0.65f - 2.8f)) * calm_env;

    float ejecta = 0.0f;

    // 1. 19 Hero & Mid-Field Impact Craters
    const int num_c = (int)(sizeof(kLunarCraters) / sizeof(kLunarCraters[0]));
    for (int i = 0; i < num_c; ++i) {
        accum_crater_profile(kLunarCraters[i], x, z, h, ejecta);
    }

    // 2. 320 Spatial-Hashed Foreground & Midground Craters (O(1) cell lookup!)
    if (fabsf(x) < CRATER_GRID_HALF && fabsf(z) < CRATER_GRID_HALF) {
        const float cell_sz = (2.0f * CRATER_GRID_HALF) / (float)CRATER_GRID_DIM;
        int gx = (int)floorf((x + CRATER_GRID_HALF) / cell_sz);
        int gz = (int)floorf((z + CRATER_GRID_HALF) / cell_sz);
        if (gx >= 0 && gx < CRATER_GRID_DIM && gz >= 0 && gz < CRATER_GRID_DIM) {
            int nid = g_crater_grid_head[gz * CRATER_GRID_DIM + gx];
            while (nid >= 0) {
                accum_crater_profile(g_micro_craters[g_crater_grid_nodes[nid].crater_idx], x, z, h, ejecta);
                nid = g_crater_grid_nodes[nid].next;
            }
        }
    }

    // 3. Distant Apollo 15/17 Ridged Multifractal Lunar Highland Massifs along 360-deg Horizon
    if (r > 52.0f) {
        float t = clampf((r - 52.0f) / 95.0f, 0.0f, 1.0f);
        float m_env = t * t * (3.0f - 2.0f * t);
        float highland = ridged_highland2(x * 0.026f + 4.5f, z * 0.026f - 2.2f);
        // Scenic valleys beneath 4K Earth (-0.41 rad) & Blinding Sun (+0.864 rad)
        float d_earth = ang - (-0.41f);
        float d_sun   = ang - ( 0.864f);
        float valley  = 1.0f - 0.56f * expf(-(d_earth * d_earth) / 0.085f)
                             - 0.45f * expf(-(d_sun   * d_sun)   / 0.105f);
        h += m_env * highland * valley * 26.5f;
    }

    if (out_ejecta) *out_ejecta = clampf(ejecta, 0.0f, 1.0f);
    return h;
}

static float g_lunar_origin_h_offset = 0.0f;

static float lunar_height_local(float x, float z) {
    return raw_lunar_height_and_meta(x, z, nullptr) - g_lunar_origin_h_offset;
}

// Cached CPU High-Precision Lunar Assets (Generated once in parallel across 4 Oryon cores!)
static bool g_lunar_cpu_cache_ready = false;
static std::vector<float> g_cached_lunar_verts;
static std::vector<uint32_t> g_cached_lunar_idx;
static const int LUNAR_REG_TEX_SZ = 2048;
static std::vector<uint8_t> g_cached_reg_albedo;
static std::vector<uint8_t> g_cached_reg_normal;

struct RockMeshCPU {
    std::vector<float> verts;
    std::vector<uint16_t> idx;
};
static RockMeshCPU g_cached_rock_meshes[NUM_ROCK_ARCHETYPES];

struct LunarRockInstGPU {
    float m[16];     // Column-major Lunar-Local transform
    float params[4]; // x=albedo_mult, y=warmth_clast, z=ground_y, w=radius
};
static std::vector<LunarRockInstGPU> g_cached_rock_instances[NUM_ROCK_ARCHETYPES];

struct TerrainWorkerArg {
    int r0, r1, rings, slices;
    float* verts;
};

static void* terrain_worker_proc(void* arg_ptr) {
    TerrainWorkerArg* a = (TerrainWorkerArg*)arg_ptr;
    const int rings = a->rings;
    const int slices = a->slices;
    Vec3 sun_dir = get_lunar_sun_local_dir();

    for (int i = a->r0; i <= a->r1; ++i) {
        float ur = (float)i / (float)rings;
        float r  = 165.0f * powf(ur, 1.92f);
        float eps = 0.018f + 0.0045f * r;

        for (int j = 0; j <= slices; ++j) {
            float ua = (float)j / (float)slices;
            float ang = ua * 2.0f * 3.14159265f;
            float x = sinf(ang) * r;
            float z = -cosf(ang) * r;
            float ejecta = 0.0f;
            float y = raw_lunar_height_and_meta(x, z, &ejecta) - g_lunar_origin_h_offset;

            float hx1 = lunar_height_local(x + eps, z);
            float hx0 = lunar_height_local(x - eps, z);
            float hz1 = lunar_height_local(x, z + eps);
            float hz0 = lunar_height_local(x, z - eps);
            Vec3 nrm = v3_norm({hx0 - hx1, 2.0f * eps, hz0 - hz1});

            // Subtle macro cavity AO inside deep crater bowls
            float h_avg = 0.25f * (lunar_height_local(x + 0.9f, z) + lunar_height_local(x - 0.9f, z) +
                                   lunar_height_local(x, z + 0.9f) + lunar_height_local(x, z - 0.9f));
            float cav_ao = clampf(1.0f - fmaxf(0.0f, h_avg - y) * 1.15f, 0.45f, 1.0f);
            (void)sun_dir;

            size_t base = ((size_t)i * (size_t)(slices + 1) + (size_t)j) * 8;
            a->verts[base + 0] = x;
            a->verts[base + 1] = y;
            a->verts[base + 2] = z;
            a->verts[base + 3] = nrm.x;
            a->verts[base + 4] = nrm.y;
            a->verts[base + 5] = nrm.z;
            a->verts[base + 6] = ejecta;
            a->verts[base + 7] = cav_ao;
        }
    }
    return nullptr;
}

// Seamless periodic integer-lattice hash for tileable 2048x2048 close-up regolith textures
static inline uint32_t hash_tile2(int x, int y, int period, uint32_t salt) {
    uint32_t ux = (uint32_t)((x % period + period) % period);
    uint32_t uy = (uint32_t)((y % period + period) % period);
    uint32_t h = ux * 374761393u + uy * 668265263u + salt * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static float tile_vnoise(float u, float v, int freq, uint32_t salt) {
    float px = u * (float)freq;
    float py = v * (float)freq;
    int ix = (int)floorf(px);
    int iy = (int)floorf(py);
    float fx = px - (float)ix;
    float fy = py - (float)iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    float a = (float)(hash_tile2(ix,     iy,     freq, salt) & 0xFFFFu) * (1.0f / 65535.0f);
    float b = (float)(hash_tile2(ix + 1, iy,     freq, salt) & 0xFFFFu) * (1.0f / 65535.0f);
    float c = (float)(hash_tile2(ix,     iy + 1, freq, salt) & 0xFFFFu) * (1.0f / 65535.0f);
    float d = (float)(hash_tile2(ix + 1, iy + 1, freq, salt) & 0xFFFFu) * (1.0f / 65535.0f);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}

// Tileable pillow-soft micrometeorite powder dimples (ZERO harsh protruding gravel stones!)
static void eval_regolith_micro_cell(float u, float v, int cells, uint32_t salt,
                                     float pit_depth, float /*clast_prob*/, float /*clast_h*/,
                                     float& h_acc, float& /*clast_mask*/, float& ao_acc) {
    float gx = u * (float)cells;
    float gy = v * (float)cells;
    int ix = (int)floorf(gx);
    int iy = (int)floorf(gy);
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            uint32_t h = hash_tile2(ix + dx, iy + dy, cells, salt);
            float jx = (float)(h & 0xFFu) * (1.0f / 255.0f);
            float jy = (float)((h >> 8) & 0xFFu) * (1.0f / 255.0f);
            float rad = 0.28f + 0.28f * ((float)((h >> 24) & 0xFFu) * (1.0f / 255.0f));
            float rx = ((float)(ix + dx) + jx) - gx;
            float ry = ((float)(iy + dy) + jy) - gy;
            float d2 = (rx * rx + ry * ry) / (rad * rad);
            if (d2 < 1.0f) {
                // Smooth C2 quintic saucer dimple in soft lunar flour
                float w = 1.0f - d2;
                float w3 = w * w * w;
                h_acc -= pit_depth * w3;
                ao_acc *= (1.0f - 0.10f * w3);
            }
        }
    }
}

struct RegTexWorkerArg {
    int y0, y1, sz;
    float* h_buf;
    uint8_t* albedo_rgba;
    uint8_t* normal_rgba;
    int pass; // 0 = height + albedo, 1 = central-diff normal
};

static void* reg_tex_worker_proc(void* arg_ptr) {
    RegTexWorkerArg* a = (RegTexWorkerArg*)arg_ptr;
    const int sz = a->sz;
    const float inv_sz = 1.0f / (float)sz;

    if (a->pass == 0) {
        for (int y = a->y0; y < a->y1; ++y) {
            float v = ((float)y + 0.5f) * inv_sz;
            for (int x = 0; x < sz; ++x) {
                float u = ((float)x + 0.5f) * inv_sz;

                // Fluffy fairy-castle lunar silt swells + gentle powder flocs (zero stones!)
                float n1 = tile_vnoise(u, v, 6,   11u);
                float n2 = tile_vnoise(u, v, 18,  29u);
                float n3 = tile_vnoise(u, v, 54,  53u);
                float n4 = tile_vnoise(u, v, 144, 97u);
                float grain = tile_vnoise(u, v, 384, 131u);

                float h = (n1 - 0.5f) * 0.28f + (n2 - 0.5f) * 0.14f + (n3 - 0.5f) * 0.065f
                        + (n4 - 0.5f) * 0.028f + (grain - 0.5f) * 0.012f;
                float clast = 0.0f;
                float ao = 1.0f;

                eval_regolith_micro_cell(u, v, 8,  211u, 0.11f, 0.0f, 0.0f, h, clast, ao);
                eval_regolith_micro_cell(u, v, 22, 307u, 0.055f, 0.0f, 0.0f, h, clast, ao);

                size_t idx = (size_t)y * (size_t)sz + (size_t)x;
                a->h_buf[idx] = h;

                // Soft, serene warm-silver lunar flour albedo (smooth & uniform like fine powder)
                float mottling = 0.92f + 0.16f * (0.60f * n1 + 0.28f * n2 + 0.12f * grain);
                float base_l = 0.145f * mottling;
                float r_c = clampf(base_l * 1.022f, 0.04f, 0.42f);
                float g_c = clampf(base_l * 1.004f, 0.04f, 0.42f);
                float b_c = clampf(base_l * 0.972f, 0.04f, 0.42f);

                a->albedo_rgba[idx * 4 + 0] = (uint8_t)clampf(r_c * 255.0f, 0.0f, 255.0f);
                a->albedo_rgba[idx * 4 + 1] = (uint8_t)clampf(g_c * 255.0f, 0.0f, 255.0f);
                a->albedo_rgba[idx * 4 + 2] = (uint8_t)clampf(b_c * 255.0f, 0.0f, 255.0f);
                a->albedo_rgba[idx * 4 + 3] = (uint8_t)clampf(ao * 255.0f, 160.0f, 255.0f);
            }
        }
    } else {
        const float bump_scale = 1.75f; // Silky-soft matte powder slope gradient
        for (int y = a->y0; y < a->y1; ++y) {
            int ym = (y - 1 + sz) % sz;
            int yp = (y + 1) % sz;
            for (int x = 0; x < sz; ++x) {
                int xm = (x - 1 + sz) % sz;
                int xp = (x + 1) % sz;
                float hC = a->h_buf[(size_t)y  * sz + x];
                float hL = a->h_buf[(size_t)y  * sz + xm];
                float hR = a->h_buf[(size_t)y  * sz + xp];
                float hD = a->h_buf[(size_t)ym * sz + x];
                float hU = a->h_buf[(size_t)yp * sz + x];

                Vec3 n = v3_norm({(hL - hR) * bump_scale, (hD - hU) * bump_scale, 1.0f});
                uint32_t spk_h = hash_tile2(x, y, sz, 773u);
                float spk = (float)(spk_h & 0xFFFFu) * (1.0f / 65535.0f);
                float h01 = clampf(hC * 0.85f + 0.5f, 0.0f, 1.0f);

                size_t idx = ((size_t)y * (size_t)sz + (size_t)x) * 4;
                a->normal_rgba[idx + 0] = (uint8_t)clampf((n.x * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f);
                a->normal_rgba[idx + 1] = (uint8_t)clampf((n.y * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f);
                a->normal_rgba[idx + 2] = (uint8_t)clampf(h01 * 255.0f, 0.0f, 255.0f);
                a->normal_rgba[idx + 3] = (uint8_t)clampf(powf(spk, 3.2f) * 255.0f, 0.0f, 255.0f);
            }
        }
    }
    return nullptr;
}

// Builds a sharp planar-cleaved fractured lunar basalt/breccia rock mesh
static void build_fractured_rock_cpu(RockMeshCPU* out, uint32_t seed_in, float flat_y, int num_planes) {
    uint32_t s = seed_in;
    auto rnd = [&]() -> float {
        s = s * 1664525u + 1013904223u;
        return (float)((s >> 8) & 0xFFFFu) * (1.0f / 65535.0f);
    };

    Vec3 p_dir[20];
    float p_dist[20];
    int np = std::min(num_planes, 20);
    for (int k = 0; k < np; ++k) {
        float z = rnd() * 2.0f - 1.0f;
        float th = rnd() * 6.2831853f;
        float rh = sqrtf(fmaxf(0.0f, 1.0f - z * z));
        p_dir[k] = v3_norm({rh * cosf(th), z * 1.15f, rh * sinf(th)});
        p_dist[k] = 0.64f + rnd() * 0.34f;
    }

    auto rock_radius = [&](Vec3 dir) -> float {
        // Smooth-min intersection of planar cleavage fractures -> crisp rock facets & beveled edges!
        float sum_exp = 0.0f;
        const float k_sharp = 16.0f;
        for (int k = 0; k < np; ++k) {
            float dp = fmaxf(0.22f, v3_dot(dir, p_dir[k]));
            float rk = fminf(1.35f, p_dist[k] / dp);
            sum_exp += expf(-k_sharp * rk);
        }
        float r = -logf(fmaxf(1e-12f, sum_exp)) / k_sharp;
        // Chipped mineral sub-facets
        float chip = sinf(dir.x * 9.2f + (float)(seed_in & 7u)) * cosf(dir.y * 8.4f - dir.z * 7.7f);
        float fine = sinf(dir.x * 21.0f - dir.z * 19.0f) * sinf(dir.y * 23.0f);
        r *= (1.0f + 0.055f * chip + 0.018f * fine);
        return r;
    };

    auto rock_pos = [&](Vec3 dir) -> Vec3 {
        float r = rock_radius(dir);
        Vec3 p = v3_scale(dir, r);
        p.y *= flat_y;
        if (p.y < -0.32f * flat_y) {
            p.y = -0.32f * flat_y + (p.y + 0.32f * flat_y) * 0.35f; // Flat embedded base
        }
        return p;
    };

    const int rings = 34;
    const int sectors = 52;
    const int vcount = (rings + 1) * (sectors + 1);
    const int icount = rings * sectors * 6;
    out->verts.resize((size_t)vcount * 8);
    out->idx.resize((size_t)icount);

    size_t vi = 0;
    const float eps = 0.025f;
    for (int r = 0; r <= rings; ++r) {
        float v = (float)r / (float)rings;
        float phi = v * 3.14159265f;
        float sp = sinf(phi), cp = cosf(phi);
        for (int c = 0; c <= sectors; ++c) {
            float u = (float)c / (float)sectors;
            float th = u * 6.2831853f;
            Vec3 d = v3_norm({sp * cosf(th), cp, sp * sinf(th)});
            Vec3 p = rock_pos(d);

            // Orthonormal spherical tangent finite difference for crisp fracture-face normals
            Vec3 t1 = (fabsf(d.y) < 0.94f) ? v3_norm(v3_cross({0.0f, 1.0f, 0.0f}, d))
                                           : v3_norm(v3_cross({1.0f, 0.0f, 0.0f}, d));
            Vec3 t2 = v3_cross(d, t1);
            Vec3 p_u1 = rock_pos(v3_norm(v3_add(d, v3_scale(t1,  eps))));
            Vec3 p_u0 = rock_pos(v3_norm(v3_add(d, v3_scale(t1, -eps))));
            Vec3 p_v1 = rock_pos(v3_norm(v3_add(d, v3_scale(t2,  eps))));
            Vec3 p_v0 = rock_pos(v3_norm(v3_add(d, v3_scale(t2, -eps))));
            Vec3 nrm  = v3_norm(v3_cross(v3_sub(p_u1, p_u0), v3_sub(p_v1, p_v0)));
            if (v3_dot(nrm, d) < 0.0f) nrm = v3_scale(nrm, -1.0f);

            out->verts[vi++] = p.x;   out->verts[vi++] = p.y;   out->verts[vi++] = p.z;
            out->verts[vi++] = nrm.x; out->verts[vi++] = nrm.y; out->verts[vi++] = nrm.z;
            out->verts[vi++] = u;     out->verts[vi++] = v;
        }
    }

    size_t ii = 0;
    for (int r = 0; r < rings; ++r) {
        for (int c = 0; c < sectors; ++c) {
            uint16_t i0 = (uint16_t)(r * (sectors + 1) + c);
            uint16_t i1 = (uint16_t)(i0 + sectors + 1);
            out->idx[ii++] = i0;     out->idx[ii++] = i1;     out->idx[ii++] = (uint16_t)(i0 + 1);
            out->idx[ii++] = (uint16_t)(i0 + 1); out->idx[ii++] = i1; out->idx[ii++] = (uint16_t)(i1 + 1);
        }
    }
}

static GLuint upload_rgba_mip_aniso_tex(const uint8_t* pixels, int w, int h) {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    GLfloat max_aniso = 1.0f;
    glGetFloatv(0x84FF /*GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT*/, &max_aniso);
    if (glGetError() == GL_NO_ERROR && max_aniso > 1.0f) {
        glTexParameterf(GL_TEXTURE_2D, 0x84FE /*GL_TEXTURE_MAX_ANISOTROPY_EXT*/, fminf(max_aniso, 16.0f));
        (void)glGetError();
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

static GLuint create_shadow_depth_tex(int sz) {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, sz, sz, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

static void ensure_lunar_cpu_cache_built() {
    if (g_lunar_cpu_cache_ready) return;
    uint64_t t0 = now_monotonic_ns();

    init_lunar_micro_craters_once();
    g_lunar_origin_h_offset = raw_lunar_height_and_meta(0.0f, 0.0f, nullptr);

    // 1. 672,000-Triangle Radial-Adaptive Lunar Terrain (560 rings x 600 slices across 4 Oryon threads!)
    const int rings = 560;
    const int slices = 600;
    const size_t vcount = (size_t)(rings + 1) * (size_t)(slices + 1);
    const size_t icount = (size_t)rings * (size_t)slices * 6;
    g_cached_lunar_verts.resize(vcount * 8);
    g_cached_lunar_idx.resize(icount);

    pthread_t tids[4];
    TerrainWorkerArg targs[4];
    for (int t = 0; t < 4; ++t) {
        int r0 = (rings * t) / 4;
        int r1 = (t == 3) ? rings : ((rings * (t + 1)) / 4 - 1);
        targs[t] = {r0, r1, rings, slices, g_cached_lunar_verts.data()};
        pthread_create(&tids[t], nullptr, terrain_worker_proc, &targs[t]);
    }
    for (int t = 0; t < 4; ++t) pthread_join(tids[t], nullptr);

    size_t ii = 0;
    for (int i = 0; i < rings; ++i) {
        for (int j = 0; j < slices; ++j) {
            uint32_t p0 = (uint32_t)(i * (slices + 1) + j);
            uint32_t p1 = p0 + (uint32_t)(slices + 1);
            g_cached_lunar_idx[ii++] = p0;     g_cached_lunar_idx[ii++] = p0 + 1; g_cached_lunar_idx[ii++] = p1;
            g_cached_lunar_idx[ii++] = p0 + 1; g_cached_lunar_idx[ii++] = p1 + 1; g_cached_lunar_idx[ii++] = p1;
        }
    }

    // 2. Two 2048x2048 Seamless Sub-Millimeter Regolith PBR Textures (4-thread synthesis!)
    const int sz = LUNAR_REG_TEX_SZ;
    std::vector<float> h_buf((size_t)sz * (size_t)sz);
    g_cached_reg_albedo.resize((size_t)sz * (size_t)sz * 4);
    g_cached_reg_normal.resize((size_t)sz * (size_t)sz * 4);

    RegTexWorkerArg rargs[4];
    for (int pass = 0; pass < 2; ++pass) {
        for (int t = 0; t < 4; ++t) {
            int y0 = (sz * t) / 4;
            int y1 = (sz * (t + 1)) / 4;
            rargs[t] = {y0, y1, sz, h_buf.data(), g_cached_reg_albedo.data(), g_cached_reg_normal.data(), pass};
            pthread_create(&tids[t], nullptr, reg_tex_worker_proc, &rargs[t]);
        }
        for (int t = 0; t < 4; ++t) pthread_join(tids[t], nullptr);
    }

    // 3. 4 Distinct Fractured Lunar Basalt/Breccia Rock Archetypes + 1,850 Geologic Rock Instances
    build_fractured_rock_cpu(&g_cached_rock_meshes[0], 0xA17B001u, 0.78f, 14); // Angular block breccia
    build_fractured_rock_cpu(&g_cached_rock_meshes[1], 0xB29C315u, 0.52f, 12); // Tabular ejecta slab
    build_fractured_rock_cpu(&g_cached_rock_meshes[2], 0xC44D829u, 0.86f, 16); // Sub-angular mare basalt
    build_fractured_rock_cpu(&g_cached_rock_meshes[3], 0xD91E507u, 0.66f, 11); // Sharp shattered splinter

    for (int k = 0; k < NUM_ROCK_ARCHETYPES; ++k) g_cached_rock_instances[k].clear();

    uint32_t bseed = 20261117u;
    auto rand01 = [&]() -> float {
        bseed = bseed * 1664525u + 1013904223u;
        return (float)((bseed >> 8) & 0xFFFFu) * (1.0f / 65535.0f);
    };

    auto push_rock = [&](float rx, float rz, float sz_r, int arch) {
        // Strict 15.5m 100% Rock-Free Sanctuary around the stargazer so ground is open, calm & soft!
        if (rx * rx + rz * rz < 15.5f * 15.5f) return;
        float gy = lunar_height_local(rx, rz);
        float sx = sz_r * (0.85f + rand01() * 0.45f);
        float sy = sz_r * (0.52f + rand01() * 0.30f);
        float sz_s = sz_r * (0.82f + rand01() * 0.45f);
        float yaw = rand01() * 6.2831853f;
        float tilt_x = (rand01() - 0.5f) * 0.25f;
        float tilt_z = (rand01() - 0.5f) * 0.25f;

        float mt[16], my[16], mx[16], mz[16], ms[16], t0[16], t1[16], t2[16];
        // Deeply half-buried in soft banked lunar dust (only calm dust-draped tops peek out far away!)
        mat4_translate(mt, rx, gy + sy * (0.04f + rand01() * 0.10f), rz);
        mat4_rotate_y(my, yaw);
        mat4_rotate_x(mx, tilt_x);
        mat4_rotate_z(mz, tilt_z);
        mat4_scale(ms, sx, sy, sz_s);
        mat4_mul(t0, mt, my);
        mat4_mul(t1, t0, mx);
        mat4_mul(t2, t1, mz);

        LunarRockInstGPU inst;
        mat4_mul(inst.m, t2, ms);
        inst.params[0] = 0.85f + rand01() * 0.30f;
        inst.params[1] = rand01() * 2.0f - 1.0f;
        inst.params[2] = gy;
        inst.params[3] = sz_r;
        g_cached_rock_instances[arch & 3].push_back(inst);
    };

    // Only 18 sparse, quiet, half-buried distant rocks (16m - 48m away) for natural horizon scale!
    const int num_hero_craters = (int)(sizeof(kLunarCraters) / sizeof(kLunarCraters[0]));
    for (int i = 0; i < 18; ++i) {
        const LunarCraterSpec& c = kLunarCraters[i % num_hero_craters];
        float a = rand01() * 6.2831853f;
        float d = c.radius * (0.98f + rand01() * 0.55f);
        float rx = c.cx + cosf(a) * d;
        float rz = c.cz + sinf(a) * d;
        float sz_r = 0.18f + powf(rand01(), 1.6f) * 0.48f;
        push_rock(rx, rz, sz_r, i % NUM_ROCK_ARCHETYPES);
    }

    uint64_t dt_ms = (now_monotonic_ns() - t0) / 1000000ULL;
    size_t total_rocks = 0;
    for (int k = 0; k < NUM_ROCK_ARCHETYPES; ++k) total_rocks += g_cached_rock_instances[k].size();
    LOGI("Built Tranquil Soft Lunar CPU Cache in %llu ms: tris=%zu, regTex=%dx%d, distantRocks=%zu",
         (unsigned long long)dt_ms, icount / 3, sz, sz, total_rocks);
    g_lunar_cpu_cache_ready = true;
}

static bool g_highres_lunar_gpu_ready = false;
static int  g_lunar_smap_sz = 4096;

[[maybe_unused]] static void ensure_highres_lunar_gpu_built() {
    if (g_highres_lunar_gpu_ready && g_lunar_terrain_mesh.vao != 0) return;
    ensure_lunar_cpu_cache_built();

    // 1. Upload 672,000-Triangle High-Density Lunar Terrain VAO/VBO/IBO (on-demand ONLY when mode 0 selected!)
    glGenVertexArrays(1, &g_lunar_terrain_mesh.vao);
    glGenBuffers(1, &g_lunar_terrain_mesh.vbo);
    glGenBuffers(1, &g_lunar_terrain_mesh.ibo);
    glBindVertexArray(g_lunar_terrain_mesh.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_lunar_terrain_mesh.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(g_cached_lunar_verts.size() * sizeof(float)),
                 g_cached_lunar_verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g_lunar_terrain_mesh.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(g_cached_lunar_idx.size() * sizeof(uint32_t)),
                 g_cached_lunar_idx.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);
    g_lunar_terrain_mesh.index_count = (GLsizei)g_cached_lunar_idx.size();

    // 2. Upload 2x 2048x2048 Seamless Sub-Millimeter Regolith PBR Textures
    g_lunar_regolith_albedo_tex = upload_rgba_mip_aniso_tex(g_cached_reg_albedo.data(), LUNAR_REG_TEX_SZ, LUNAR_REG_TEX_SZ);
    g_lunar_regolith_normal_tex = upload_rgba_mip_aniso_tex(g_cached_reg_normal.data(), LUNAR_REG_TEX_SZ, LUNAR_REG_TEX_SZ);

    // 3. Upload 4 Cleaved-Basalt Rock Archetypes + Per-Archetype Instanced VBOs
    for (int k = 0; k < NUM_ROCK_ARCHETYPES; ++k) {
        const RockMeshCPU& rm = g_cached_rock_meshes[k];
        glGenVertexArrays(1, &g_lunar_rock_meshes[k].vao);
        glGenBuffers(1, &g_lunar_rock_meshes[k].vbo);
        glGenBuffers(1, &g_lunar_rock_meshes[k].ibo);
        glGenBuffers(1, &g_lunar_rock_inst_vbos[k]);

        glBindVertexArray(g_lunar_rock_meshes[k].vao);
        glBindBuffer(GL_ARRAY_BUFFER, g_lunar_rock_meshes[k].vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(rm.verts.size() * sizeof(float)), rm.verts.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g_lunar_rock_meshes[k].ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(rm.idx.size() * sizeof(uint16_t)), rm.idx.data(), GL_STATIC_DRAW);

        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));

        glBindBuffer(GL_ARRAY_BUFFER, g_lunar_rock_inst_vbos[k]);
        const auto& insts = g_cached_rock_instances[k];
        g_lunar_rock_inst_counts[k] = (GLsizei)insts.size();
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(insts.size() * sizeof(LunarRockInstGPU)),
                     insts.empty() ? nullptr : insts.data(), GL_STATIC_DRAW);
        for (int col = 0; col < 4; ++col) {
            glEnableVertexAttribArray(3 + col);
            glVertexAttribPointer(3 + col, 4, GL_FLOAT, GL_FALSE, sizeof(LunarRockInstGPU),
                                  (void*)((size_t)(col * 4) * sizeof(float)));
            glVertexAttribDivisor(3 + col, 1);
        }
        glEnableVertexAttribArray(7);
        glVertexAttribPointer(7, 4, GL_FLOAT, GL_FALSE, sizeof(LunarRockInstGPU),
                              (void*)(16 * sizeof(float)));
        glVertexAttribDivisor(7, 1);

        glBindVertexArray(0);
        g_lunar_rock_meshes[k].index_count = (GLsizei)rm.idx.size();
    }

    // 4. Create Dual-Cascade Hardware Solar Depth Shadow Maps (2048x2048 on Beam Pro perf_lite, 4096x4096 on flagship)
    g_lunar_smap_sz = g_state.perf_lite_mode ? 2048 : 4096;
    glGenFramebuffers(1, &g_lunar_shadow_fbo);
    g_lunar_smap_near_tex = create_shadow_depth_tex(g_lunar_smap_sz);
    g_lunar_smap_far_tex  = create_shadow_depth_tex(g_lunar_smap_sz);
    Vec3 sun_dir = get_lunar_sun_local_dir();
    mat4_ortho_solar_shadow(g_lunar_light_vp_near, {0.0f, 0.0f, -4.0f}, sun_dir, 20.0f,  180.0f, 10.0f, 350.0f);
    mat4_ortho_solar_shadow(g_lunar_light_vp_far,  {0.0f, 0.0f,  0.0f}, sun_dir, 145.0f, 220.0f, 10.0f, 430.0f);
    g_lunar_shadows_dirty = true;
    g_highres_lunar_gpu_ready = true;
}

static void build_lunar_terrain_and_stars() {
    Vec3 sun_dir = get_lunar_sun_local_dir();

    // 1B. Build Lightweight Initial/Classic 40k-Triangle Lunar Mesh (128x160, ultra-low GPU power!)
    {
        const int crings = 128;
        const int cslices = 160;
        const int cvcount = (crings + 1) * (cslices + 1);
        const int cicount = crings * cslices * 6;
        std::vector<float> cverts((size_t)cvcount * 9);
        std::vector<uint32_t> cidx((size_t)cicount);
        Vec3 c_sun_dir = sun_dir;

        size_t cvi = 0;
        for (int i = 0; i <= crings; ++i) {
            float ur = (float)i / (float)crings;
            float r  = 138.0f * powf(ur, 1.75f);
            float eps = 0.10f + 0.008f * r;
            for (int j = 0; j <= cslices; ++j) {
                float ua = (float)j / (float)cslices;
                float a  = ua * 2.0f * 3.14159265f;
                float x  = sinf(a) * r;
                float z  = -cosf(a) * r;
                float y  = lunar_height_local(x, z);

                Vec3 nrm = v3_norm({lunar_height_local(x - eps, z) - lunar_height_local(x + eps, z),
                                    2.0f * eps,
                                    lunar_height_local(x, z - eps) - lunar_height_local(x, z + eps)});
                float shadow = 1.0f;
                for (int s = 1; s <= 14; ++s) {
                    float st = 0.35f + 38.0f * powf((float)s / 14.0f, 1.85f);
                    float sh = lunar_height_local(x + c_sun_dir.x * st, z + c_sun_dir.z * st);
                    float sy = y + 0.04f + c_sun_dir.y * st;
                    if (sh > sy) {
                        float occ = (sh - sy) / (0.06f + 0.045f * st);
                        shadow = fminf(shadow, clampf(1.0f - occ, 0.0f, 1.0f));
                        if (shadow <= 0.01f) { shadow = 0.0f; break; }
                    }
                }
                cverts[cvi++] = x;     cverts[cvi++] = y;     cverts[cvi++] = z;
                cverts[cvi++] = nrm.x; cverts[cvi++] = nrm.y; cverts[cvi++] = nrm.z;
                cverts[cvi++] = x;     cverts[cvi++] = z;     cverts[cvi++] = shadow;
            }
        }
        size_t cii = 0;
        for (int i = 0; i < crings; ++i) {
            for (int j = 0; j < cslices; ++j) {
                uint32_t p0 = (uint32_t)(i * (cslices + 1) + j);
                uint32_t p1 = p0 + (uint32_t)(cslices + 1);
                cidx[cii++] = p0;     cidx[cii++] = p0 + 1; cidx[cii++] = p1;
                cidx[cii++] = p0 + 1; cidx[cii++] = p1 + 1; cidx[cii++] = p1;
            }
        }
        glGenVertexArrays(1, &g_lunar_classic_mesh.vao);
        glGenBuffers(1, &g_lunar_classic_mesh.vbo);
        glGenBuffers(1, &g_lunar_classic_mesh.ibo);
        glBindVertexArray(g_lunar_classic_mesh.vao);
        glBindBuffer(GL_ARRAY_BUFFER, g_lunar_classic_mesh.vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(cverts.size() * sizeof(float)), cverts.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g_lunar_classic_mesh.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(cidx.size() * sizeof(uint32_t)), cidx.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(6 * sizeof(float)));
        glBindVertexArray(0);
        g_lunar_classic_mesh.index_count = cicount;
    }

    // 5. Build 3DGS Base Quad VAO + Dynamic Instance Order VBO
    const float splat_corners[8] = {-1.0f, -1.0f,  1.0f, -1.0f,  1.0f, 1.0f,  -1.0f, 1.0f};
    const uint16_t splat_idx[6] = {0, 1, 2,  0, 2, 3};
    glGenVertexArrays(1, &g_splat_quad_vao);
    glGenBuffers(1, &g_splat_quad_vbo);
    glGenBuffers(1, &g_splat_quad_ibo);
    glGenBuffers(1, &g_splat_order_vbo);
    glBindVertexArray(g_splat_quad_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_splat_quad_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(splat_corners), splat_corners, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glVertexAttribDivisor(0, 0);

    glBindBuffer(GL_ARRAY_BUFFER, g_splat_order_vbo);
    glBufferData(GL_ARRAY_BUFFER, 4 * sizeof(uint32_t), nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(1);
    glVertexAttribIPointer(1, 1, GL_UNSIGNED_INT, sizeof(uint32_t), (void*)0);
    glVertexAttribDivisor(1, 1);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g_splat_quad_ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(splat_idx), splat_idx, GL_STATIC_DRAW);
    glBindVertexArray(0);

    // 6. Build 1,150 Crisp Deep-Space Lunar Sky Stars
    float* stars = (float*)malloc(LUNAR_STAR_COUNT * 7 * sizeof(float));
    unsigned int sseed = 19690720u;
    auto srand01 = [&]() -> float {
        sseed = sseed * 1664525u + 1013904223u;
        return (float)(sseed & 0xFFFFu) / 65535.0f;
    };
    for (int si = 0; si < LUNAR_STAR_COUNT; ++si) {
        float u = srand01();
        float v = srand01();
        float theta = u * 2.0f * 3.14159265f;
        float y = -0.04f + 1.04f * powf(v, 0.88f);
        float rh = sqrtf(fmaxf(0.0f, 1.0f - y * y));
        Vec3 dir = v3_norm({rh * cosf(theta), y, rh * sinf(theta)});

        float sun_angle = acosf(clampf(v3_dot(dir, sun_dir), -1.0f, 1.0f));
        float glare_dim = smoothstepf(0.14f, 0.78f, sun_angle);

        float mag = powf(srand01(), 2.4f);
        float bright = (0.28f + 0.72f * mag) * glare_dim;
        float temp = srand01();
        float cr = 1.0f, cg = 1.0f, cb = 1.0f;
        if (temp < 0.25f)      { cr = 0.78f; cg = 0.88f; cb = 1.00f; }
        else if (temp > 0.78f) { cr = 1.00f; cg = 0.86f; cb = 0.66f; }
        else                   { cr = 0.98f; cg = 0.97f; cb = 0.95f; }

        float dist = 178.0f;
        stars[si * 7 + 0] = dir.x * dist;
        stars[si * 7 + 1] = dir.y * dist;
        stars[si * 7 + 2] = dir.z * dist;
        stars[si * 7 + 3] = cr * bright;
        stars[si * 7 + 4] = cg * bright;
        stars[si * 7 + 5] = cb * bright;
        stars[si * 7 + 6] = 1.6f + 2.8f * mag;
    }

    glGenVertexArrays(1, &g_lunar_stars_vao);
    glGenBuffers(1, &g_lunar_stars_vbo);
    glBindVertexArray(g_lunar_stars_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_lunar_stars_vbo);
    glBufferData(GL_ARRAY_BUFFER, LUNAR_STAR_COUNT * 7 * sizeof(float), stars, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 7 * sizeof(float), (void*)(3 * sizeof(float)));
    glBindVertexArray(0);
    free(stars);
}

[[maybe_unused]] static void ensure_lunar_shadow_maps_baked() {
    if (!g_lunar_shadows_dirty || g_prog_lunar_shadow == 0 || g_lunar_shadow_fbo == 0 ||
        g_lunar_smap_near_tex == 0 || g_lunar_smap_far_tex == 0 || g_lunar_terrain_mesh.vao == 0) {
        return;
    }
    uint64_t t0 = now_monotonic_ns();

    glBindFramebuffer(GL_FRAMEBUFFER, g_lunar_shadow_fbo);
    const GLenum none_buf = GL_NONE;
    glDrawBuffers(1, &none_buf);
    glReadBuffer(GL_NONE);

    glViewport(0, 0, g_lunar_smap_sz, g_lunar_smap_sz);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.6f, 3.0f);

    glUseProgram(g_prog_lunar_shadow);
    GLint uLightVP   = glGetUniformLocation(g_prog_lunar_shadow, "uLightVP");
    GLint uInstanced = glGetUniformLocation(g_prog_lunar_shadow, "uInstanced");

    GLuint cascades[2] = {g_lunar_smap_near_tex, g_lunar_smap_far_tex};
    const float* vps[2] = {g_lunar_light_vp_near, g_lunar_light_vp_far};

    for (int c = 0; c < 2; ++c) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, cascades[c], 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            LOGW("Lunar shadow FBO cascade %d incomplete!", c);
            continue;
        }
        glClear(GL_DEPTH_BUFFER_BIT);
        glUniformMatrix4fv(uLightVP, 1, GL_FALSE, vps[c]);

        // Terrain shadow casters
        glUniform1i(uInstanced, 0);
        glBindVertexArray(g_lunar_terrain_mesh.vao);
        glDrawElements(GL_TRIANGLES, g_lunar_terrain_mesh.index_count, GL_UNSIGNED_INT, nullptr);

        // 1,850 Fractured Basalt Rock & Pebble shadow casters
        glUniform1i(uInstanced, 1);
        for (int k = 0; k < NUM_ROCK_ARCHETYPES; ++k) {
            if (g_lunar_rock_meshes[k].vao != 0 && g_lunar_rock_inst_counts[k] > 0) {
                glBindVertexArray(g_lunar_rock_meshes[k].vao);
                glDrawElementsInstanced(GL_TRIANGLES, g_lunar_rock_meshes[k].index_count,
                                        GL_UNSIGNED_SHORT, nullptr, g_lunar_rock_inst_counts[k]);
            }
        }
    }

    glBindVertexArray(0);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    g_lunar_shadows_dirty = false;

    uint64_t dt_ms = (now_monotonic_ns() - t0) / 1000000ULL;
    LOGI("Baked Dual-Cascade 4096x4096 Lunar Solar Shadow Maps in %llu ms", (unsigned long long)dt_ms);
}

// ============================================================================
// 4D. Universal 3D Gaussian Splatting (.ply / Compressed .ply / .splat) Loader
//     & Lock-Free 16-Bit Log-Depth Background Oryon Sorter (Up to 2,000,000 Splats!)
// ============================================================================
static const int MAX_GAUSSIAN_SPLATS = 2000000;
static const int SPLAT_TEX_SPLATS_PER_ROW = 1024;
static const int SPLAT_TEX_WIDTH = SPLAT_TEX_SPLATS_PER_ROW * 3; // 3072 RGBA32F texels wide

struct SplatSceneCPU {
    uint64_t scene_id = 0;
    int count = 0;
    int tex_h = 0;
    bool is_demo = false;
    bool centered_at_camera = true;
    char label[96] = "未加载";
    std::vector<float> pos_xyz;     // 3 * count floats
    std::vector<float> tex_rgba32f; // SPLAT_TEX_WIDTH * tex_h * 4 floats
};

static pthread_mutex_t g_splat_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_splat_cond  = PTHREAD_COND_INITIALIZER;
static std::shared_ptr<SplatSceneCPU> g_splat_scene;
static uint64_t g_splat_next_scene_id = 1;
static uint64_t g_splat_gpu_uploaded_id = 0;

// Sort request & output state
static bool g_splat_sort_thread_running = false;
static pthread_t g_splat_sort_tid;
static bool g_splat_sort_wanted = false;
static float g_splat_req_model[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
static Vec3  g_splat_req_head_pos  = {0, 0, 0};
static Vec3  g_splat_req_head_fwd  = {0, 0, -1};

static std::vector<uint32_t> g_splat_ready_indices;
static uint64_t g_splat_ready_scene_id = 0;
static uint64_t g_splat_ready_sort_seq = 0;
static uint64_t g_splat_vbo_sort_seq   = 0;
static GLsizei  g_splat_drawn_count    = 0;

static inline void pack_splat_to_tex(float* tex_data, int idx,
                                     float px, float py, float pz,
                                     float sx, float sy, float sz,
                                     float qw, float qx, float qy, float qz,
                                     uint8_t r8, uint8_t g8, uint8_t b8, uint8_t a8) {
    float qlen = sqrtf(qw * qw + qx * qx + qy * qy + qz * qz);
    if (qlen > 1e-6f) {
        float inv = 1.0f / qlen;
        qw *= inv; qx *= inv; qy *= inv; qz *= inv;
    } else {
        qw = 1.0f; qx = qy = qz = 0.0f;
    }

    // Columns of R * diag(sx, sy, sz)
    Vec3 r0 = {(1.0f - 2.0f * (qy * qy + qz * qz)) * sx, (2.0f * (qx * qy + qw * qz)) * sx, (2.0f * (qx * qz - qw * qy)) * sx};
    Vec3 r1 = {(2.0f * (qx * qy - qw * qz)) * sy, (1.0f - 2.0f * (qx * qx + qz * qz)) * sy, (2.0f * (qy * qz + qw * qx)) * sy};
    Vec3 r2 = {(2.0f * (qx * qz + qw * qy)) * sz, (2.0f * (qy * qz - qw * qx)) * sz, (1.0f - 2.0f * (qx * qx + qy * qy)) * sz};

    float c00 = r0.x * r0.x + r1.x * r1.x + r2.x * r2.x;
    float c01 = r0.x * r0.y + r1.x * r1.y + r2.x * r2.y;
    float c02 = r0.x * r0.z + r1.x * r1.z + r2.x * r2.z;
    float c11 = r0.y * r0.y + r1.y * r1.y + r2.y * r2.y;
    float c12 = r0.y * r0.z + r1.y * r1.z + r2.y * r2.z;
    float c22 = r0.z * r0.z + r1.z * r1.z + r2.z * r2.z;

    float rg = (float)((uint32_t)r8 + (uint32_t)g8 * 256u);
    float ba = (float)((uint32_t)b8 + (uint32_t)a8 * 256u);

    int row = idx >> 10;
    int col = (idx & 1023) * 3;
    size_t base = ((size_t)row * (size_t)SPLAT_TEX_WIDTH + (size_t)col) * 4;

    tex_data[base + 0] = px;  tex_data[base + 1] = py;  tex_data[base + 2] = pz;  tex_data[base + 3] = rg;
    tex_data[base + 4] = c00; tex_data[base + 5] = c01; tex_data[base + 6] = c02; tex_data[base + 7] = c11;
    tex_data[base + 8] = c12; tex_data[base + 9] = c22; tex_data[base + 10] = ba; tex_data[base + 11] = 0.0f;
}

static void* splat_sort_worker_main(void* /*arg*/) {
    std::vector<uint32_t> counts(65536);
    std::vector<uint32_t> offsets(65536);
    std::vector<uint16_t> keys;
    std::vector<uint32_t> valid_ids;
    std::vector<uint32_t> sorted_out;

    while (true) {
        std::shared_ptr<SplatSceneCPU> scene;
        float m[16];
        Vec3 head_p, head_f;

        pthread_mutex_lock(&g_splat_mutex);
        while (!g_splat_sort_wanted || !g_splat_scene || g_splat_scene->count <= 0) {
            pthread_cond_wait(&g_splat_cond, &g_splat_mutex);
        }
        g_splat_sort_wanted = false;
        scene = g_splat_scene;
        memcpy(m, g_splat_req_model, sizeof(m));
        head_p = g_splat_req_head_pos;
        head_f = g_splat_req_head_fwd;
        pthread_mutex_unlock(&g_splat_mutex);

        const int N = scene->count;
        const float* pos = scene->pos_xyz.data();
        std::fill(counts.begin(), counts.end(), 0u);
        keys.resize((size_t)N);
        valid_ids.clear();
        if ((int)valid_ids.capacity() < N) valid_ids.reserve((size_t)N);

        const float z_min = 0.06f;
        const float log_min = logf(z_min);
        const float inv_log_span = 65535.0f / (logf(600.0f) - log_min);

        // Pass 1: Transform centers, wide stereo FOV cone cull & 16-bit log-depth quantize (back-to-front!)
        for (int i = 0; i < N; ++i) {
            float lx = pos[i * 3 + 0];
            float ly = pos[i * 3 + 1];
            float lz = pos[i * 3 + 2];
            float wx = m[0] * lx + m[4] * ly + m[8]  * lz + m[12] - head_p.x;
            float wy = m[1] * lx + m[5] * ly + m[9]  * lz + m[13] - head_p.y;
            float wz = m[2] * lx + m[6] * ly + m[10] * lz + m[14] - head_p.z;

            float z = wx * head_f.x + wy * head_f.y + wz * head_f.z;
            if (z <= z_min) continue;

            float d2 = wx * wx + wy * wy + wz * wz;
            // Generous ~135-deg stereo cone check (z / sqrt(d2) > 0.30 -> z^2 > 0.09 * d2)
            if (d2 > 0.35f && (z * z) < 0.085f * d2) continue;

            int bucket = 65535 - (int)clampf((logf(z) - log_min) * inv_log_span, 0.0f, 65535.0f);
            uint16_t bk = (uint16_t)bucket;
            size_t vid = valid_ids.size();
            valid_ids.push_back((uint32_t)i);
            keys[vid] = bk;
            counts[bk]++;
        }

        const size_t vis_n = valid_ids.size();
        sorted_out.resize(vis_n);
        uint32_t sum = 0;
        for (int b = 0; b < 65536; ++b) {
            offsets[b] = sum;
            sum += counts[b];
        }
        for (size_t vi = 0; vi < vis_n; ++vi) {
            uint16_t bk = keys[vi];
            sorted_out[offsets[bk]++] = valid_ids[vi];
        }

        pthread_mutex_lock(&g_splat_mutex);
        if (g_splat_scene && g_splat_scene->scene_id == scene->scene_id) {
            g_splat_ready_indices.swap(sorted_out);
            g_splat_ready_scene_id = scene->scene_id;
            g_splat_ready_sort_seq++;
        }
        pthread_mutex_unlock(&g_splat_mutex);
    }
    return nullptr;
}

static void ensure_splat_sort_thread_started_locked() {
    if (!g_splat_sort_thread_running) {
        g_splat_sort_thread_running = true;
        pthread_create(&g_splat_sort_tid, nullptr, splat_sort_worker_main, nullptr);
    }
}

// Built-in 320,000-Gaussian Lunar Crater Outcrop Demo Scene (when user toggles 3DGS before importing .ply/.splat)
static void ensure_builtin_demo_3dgs_if_empty() {
    pthread_mutex_lock(&g_splat_mutex);
    bool has_scene = (g_splat_scene && g_splat_scene->count > 0);
    pthread_mutex_unlock(&g_splat_mutex);
    if (has_scene) return;

    ensure_lunar_cpu_cache_built();
    const int N = 320000;
    auto scene = std::make_shared<SplatSceneCPU>();
    scene->count = N;
    scene->tex_h = (N + SPLAT_TEX_SPLATS_PER_ROW - 1) / SPLAT_TEX_SPLATS_PER_ROW;
    scene->is_demo = true;
    scene->centered_at_camera = false;
    snprintf(scene->label, sizeof(scene->label), "内置演示32万高斯(可导入.ply/.splat)");
    scene->pos_xyz.resize((size_t)N * 3);
    scene->tex_rgba32f.assign((size_t)SPLAT_TEX_WIDTH * (size_t)scene->tex_h * 4, 0.0f);

    Vec3 sun_dir = get_lunar_sun_local_dir();
    uint32_t sd = 0x3D652026u;
    auto rnd = [&]() -> float {
        sd = sd * 1664525u + 1013904223u;
        return (float)((sd >> 8) & 0xFFFFu) * (1.0f / 65535.0f);
    };

    for (int i = 0; i < N; ++i) {
        float ur = rnd();
        float r = 0.85f + powf(ur, 1.55f) * 48.0f;
        float a = (rnd() - 0.5f) * 6.2831853f;
        float x = sinf(a) * r;
        float z = -cosf(a) * r;
        float ej = 0.0f;
        float y = raw_lunar_height_and_meta(x, z, &ej) - g_lunar_origin_h_offset;

        float eps = 0.06f + 0.004f * r;
        Vec3 nrm = v3_norm({lunar_height_local(x - eps, z) - lunar_height_local(x + eps, z),
                            2.0f * eps,
                            lunar_height_local(x, z - eps) - lunar_height_local(x, z + eps)});
        float ndl = fmaxf(0.0f, v3_dot(nrm, sun_dir));
        // Heightfield ray check for sharp demo splat shadows
        float sh = (ndl > 0.02f) ? 1.0f : 0.0f;
        if (sh > 0.0f) {
            for (int k = 1; k <= 6; ++k) {
                float st = 0.35f + 16.0f * powf((float)k / 6.0f, 1.8f);
                if (lunar_height_local(x + sun_dir.x * st, z + sun_dir.z * st) > y + 0.03f + sun_dir.y * st) {
                    sh = 0.0f;
                    break;
                }
            }
        }
        float lit = 0.012f + (0.48f + 0.38f * rnd() + 0.16f * ej) * powf(ndl, 0.65f) * sh;
        uint8_t cr = (uint8_t)clampf(lit * 252.0f, 2.0f, 255.0f);
        uint8_t cg = (uint8_t)clampf(lit * 248.0f, 2.0f, 255.0f);
        uint8_t cb = (uint8_t)clampf(lit * 240.0f + (1.0f - sh) * 4.0f, 3.0f, 255.0f);

        float s_tan = (0.018f + 0.0095f * r) * (0.75f + 0.55f * rnd());
        float s_nrm = s_tan * 0.22f;
        // Align disc normal to terrain slope (quat rotating +Y to nrm)
        Vec3 axis = v3_cross({0.0f, 1.0f, 0.0f}, nrm);
        float qw = 1.0f + nrm.y;
        scene->pos_xyz[(size_t)i * 3 + 0] = x;
        scene->pos_xyz[(size_t)i * 3 + 1] = y;
        scene->pos_xyz[(size_t)i * 3 + 2] = z;
        pack_splat_to_tex(scene->tex_rgba32f.data(), i, x, y, z, s_tan, s_nrm, s_tan,
                          qw, axis.x, axis.y, axis.z, cr, cg, cb, 232);
    }

    pthread_mutex_lock(&g_splat_mutex);
    ensure_splat_sort_thread_started_locked();
    if (!g_splat_scene) {
        scene->scene_id = g_splat_next_scene_id++;
        g_splat_scene = scene;
        g_splat_sort_wanted = true;
        pthread_cond_signal(&g_splat_cond);
    }
    pthread_mutex_unlock(&g_splat_mutex);
}

enum PlyPropType {
    PLY_FLOAT32 = 0, PLY_FLOAT64, PLY_UINT8, PLY_INT8, PLY_UINT16, PLY_INT16, PLY_UINT32, PLY_INT32
};

static int ply_type_bytes(PlyPropType t) {
    switch (t) {
        case PLY_FLOAT32: case PLY_UINT32: case PLY_INT32: return 4;
        case PLY_FLOAT64: return 8;
        case PLY_UINT16:  case PLY_INT16:  return 2;
        case PLY_UINT8:   case PLY_INT8:   return 1;
    }
    return 4;
}

static PlyPropType parse_ply_type(const std::string& ts) {
    if (ts == "float"  || ts == "float32") return PLY_FLOAT32;
    if (ts == "double" || ts == "float64") return PLY_FLOAT64;
    if (ts == "uchar"  || ts == "uint8")   return PLY_UINT8;
    if (ts == "char"   || ts == "int8")    return PLY_INT8;
    if (ts == "ushort" || ts == "uint16")  return PLY_UINT16;
    if (ts == "short"  || ts == "int16")   return PLY_INT16;
    if (ts == "uint"   || ts == "uint32")  return PLY_UINT32;
    if (ts == "int"    || ts == "int32")   return PLY_INT32;
    return PLY_FLOAT32;
}

static inline float read_ply_prop_f(const uint8_t* row, int off, PlyPropType t) {
    if (off < 0) return 0.0f;
    const uint8_t* p = row + off;
    switch (t) {
        case PLY_FLOAT32: { float v; memcpy(&v, p, 4); return v; }
        case PLY_FLOAT64: { double v; memcpy(&v, p, 8); return (float)v; }
        case PLY_UINT8:   return (float)(*p);
        case PLY_INT8:    return (float)(*(const int8_t*)p);
        case PLY_UINT16:  { uint16_t v; memcpy(&v, p, 2); return (float)v; }
        case PLY_INT16:   { int16_t v;  memcpy(&v, p, 2); return (float)v; }
        case PLY_UINT32:  { uint32_t v; memcpy(&v, p, 4); return (float)v; }
        case PLY_INT32:   { int32_t v;  memcpy(&v, p, 4); return (float)v; }
    }
    return 0.0f;
}

static inline uint32_t read_ply_prop_u32(const uint8_t* row, int off) {
    if (off < 0) return 0u;
    uint32_t v = 0;
    memcpy(&v, row + off, 4);
    return v;
}

struct RawLoadedSplat {
    float x, y, z;
    float sx, sy, sz;
    float qw, qx, qy, qz;
    uint8_t r, g, b, a;
};

static int load_gaussian_splat_file_native(const char* filepath) {
    if (!filepath || filepath[0] == '\0') return -1;
    int fd = open(filepath, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        LOGE("3DGS open failed: %s", filepath);
        return -2;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size < 32) {
        close(fd);
        return -3;
    }
    const size_t file_sz = (size_t)st.st_size;
    const uint8_t* map_ptr = (const uint8_t*)mmap(nullptr, file_sz, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map_ptr == MAP_FAILED || !map_ptr) {
        LOGE("3DGS mmap failed for %zu bytes", file_sz);
        return -4;
    }

    uint64_t t0 = now_monotonic_ns();
    std::vector<RawLoadedSplat> raw;
    bool has_explicit_scales = true;

    bool is_ply = (file_sz >= 4 && memcmp(map_ptr, "ply", 3) == 0 &&
                   (map_ptr[3] == '\n' || map_ptr[3] == '\r' || map_ptr[3] == ' '));

    if (!is_ply) {
        // Standard 32-byte .splat binary format (pos float3 + scale float3 + rgba uint8x4 + rot uint8x4)
        size_t total_n = file_sz / 32;
        if (total_n == 0) {
            munmap((void*)map_ptr, file_sz);
            return -5;
        }
        size_t step = (total_n > (size_t)MAX_GAUSSIAN_SPLATS)
                    ? ((total_n + MAX_GAUSSIAN_SPLATS - 1) / MAX_GAUSSIAN_SPLATS) : 1;
        raw.reserve(std::min(total_n, (size_t)MAX_GAUSSIAN_SPLATS));
        for (size_t i = 0; i < total_n && (int)raw.size() < MAX_GAUSSIAN_SPLATS; i += step) {
            const uint8_t* p = map_ptr + i * 32;
            float pos[3], scl[3];
            memcpy(pos, p, 12);
            memcpy(scl, p + 12, 12);
            uint8_t rgba[4], rot[4];
            memcpy(rgba, p + 24, 4);
            memcpy(rot,  p + 28, 4);
            if (rgba[3] < 2 || !std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2])) continue;
            float qw = ((float)rot[0] - 128.0f) * (1.0f / 128.0f);
            float qx = ((float)rot[1] - 128.0f) * (1.0f / 128.0f);
            float qy = ((float)rot[2] - 128.0f) * (1.0f / 128.0f);
            float qz = ((float)rot[3] - 128.0f) * (1.0f / 128.0f);
            raw.push_back({pos[0], pos[1], pos[2],
                           fmaxf(1e-5f, fabsf(scl[0])), fmaxf(1e-5f, fabsf(scl[1])), fmaxf(1e-5f, fabsf(scl[2])),
                           qw, qx, qy, qz, rgba[0], rgba[1], rgba[2], rgba[3]});
        }
    } else {
        // Parse PLY header (supports Uncompressed 3DGS PLY, SuperSplat Compressed Chunk PLY, & ASCII/PointCloud PLY)
        size_t hdr_limit = std::min(file_sz, (size_t)65536);
        size_t data_start = 0;
        std::string hdr((const char*)map_ptr, hdr_limit);
        size_t end_pos = hdr.find("end_header");
        if (end_pos == std::string::npos) {
            munmap((void*)map_ptr, file_sz);
            return -6;
        }
        data_start = end_pos + 10;
        if (data_start < file_sz && map_ptr[data_start] == '\r') data_start++;
        if (data_start < file_sz && map_ptr[data_start] == '\n') data_start++;

        bool is_ascii = (hdr.find("format ascii") != std::string::npos);

        struct ElemDef {
            std::string name;
            size_t count = 0;
            int stride = 0;
            struct Prop { std::string name; PlyPropType type; int offset; };
            std::vector<Prop> props;
        };
        std::vector<ElemDef> elems;

        size_t line_p = 0;
        while (line_p < end_pos) {
            size_t nl = hdr.find('\n', line_p);
            if (nl == std::string::npos || nl > end_pos) nl = end_pos;
            std::string line = hdr.substr(line_p, nl - line_p);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            line_p = nl + 1;

            char tok0[64] = {0}, tok1[64] = {0}, tok2[64] = {0};
            if (sscanf(line.c_str(), "%63s %63s %63s", tok0, tok1, tok2) >= 2) {
                if (strcmp(tok0, "element") == 0) {
                    ElemDef ed;
                    ed.name = tok1;
                    ed.count = (size_t)strtoull(tok2, nullptr, 10);
                    elems.push_back(ed);
                } else if (strcmp(tok0, "property") == 0 && !elems.empty() && strcmp(tok1, "list") != 0) {
                    PlyPropType pt = parse_ply_type(tok1);
                    elems.back().props.push_back({tok2, pt, elems.back().stride});
                    elems.back().stride += ply_type_bytes(pt);
                }
            }
        }

        const ElemDef* chunk_elem = nullptr;
        const ElemDef* vert_elem  = nullptr;
        size_t chunk_byte_off = data_start;
        size_t vert_byte_off  = data_start;
        size_t cur_off = data_start;
        for (const auto& e : elems) {
            if (e.name == "chunk")  { chunk_elem = &e; chunk_byte_off = cur_off; }
            if (e.name == "vertex") { vert_elem  = &e; vert_byte_off  = cur_off; }
            cur_off += e.count * (size_t)e.stride;
        }
        if (!vert_elem || vert_elem->count == 0) {
            munmap((void*)map_ptr, file_sz);
            return -7;
        }

        auto find_prop = [](const ElemDef* el, const char* nm, PlyPropType* out_t = nullptr) -> int {
            if (!el) return -1;
            for (const auto& pr : el->props) {
                if (pr.name == nm) {
                    if (out_t) *out_t = pr.type;
                    return pr.offset;
                }
            }
            return -1;
        };

        int o_ppos = find_prop(vert_elem, "packed_position");
        int o_prot = find_prop(vert_elem, "packed_rotation");
        int o_pscl = find_prop(vert_elem, "packed_scale");
        int o_pcol = find_prop(vert_elem, "packed_color");

        if (!is_ascii && chunk_elem && o_ppos >= 0 && o_prot >= 0 && o_pscl >= 0 && o_pcol >= 0) {
            // PlayCanvas / SuperSplat / World Labs Compressed Chunked 3DGS PLY!
            int c_minx = find_prop(chunk_elem, "min_x"), c_miny = find_prop(chunk_elem, "min_y"), c_minz = find_prop(chunk_elem, "min_z");
            int c_maxx = find_prop(chunk_elem, "max_x"), c_maxy = find_prop(chunk_elem, "max_y"), c_maxz = find_prop(chunk_elem, "max_z");
            int c_minsx = find_prop(chunk_elem, "min_scale_x"), c_minsy = find_prop(chunk_elem, "min_scale_y"), c_minsz = find_prop(chunk_elem, "min_scale_z");
            int c_maxsx = find_prop(chunk_elem, "max_scale_x"), c_maxsy = find_prop(chunk_elem, "max_scale_y"), c_maxsz = find_prop(chunk_elem, "max_scale_z");
            int c_minr = find_prop(chunk_elem, "min_r"), c_ming = find_prop(chunk_elem, "min_g"), c_minb = find_prop(chunk_elem, "min_b");
            int c_maxr = find_prop(chunk_elem, "max_r"), c_maxg = find_prop(chunk_elem, "max_g"), c_maxb = find_prop(chunk_elem, "max_b");

            size_t total_n = vert_elem->count;
            size_t step = (total_n > (size_t)MAX_GAUSSIAN_SPLATS)
                        ? ((total_n + MAX_GAUSSIAN_SPLATS - 1) / MAX_GAUSSIAN_SPLATS) : 1;
            raw.reserve(std::min(total_n, (size_t)MAX_GAUSSIAN_SPLATS));

            for (size_t i = 0; i < total_n && (int)raw.size() < MAX_GAUSSIAN_SPLATS; i += step) {
                size_t v_off = vert_byte_off + i * (size_t)vert_elem->stride;
                size_t c_idx = i >> 8; // 256 splats per chunk
                if (c_idx >= chunk_elem->count || v_off + (size_t)vert_elem->stride > file_sz) break;
                const uint8_t* cr = map_ptr + chunk_byte_off + c_idx * (size_t)chunk_elem->stride;
                const uint8_t* vr = map_ptr + v_off;

                uint32_t pp = read_ply_prop_u32(vr, o_ppos);
                uint32_t pr = read_ply_prop_u32(vr, o_prot);
                uint32_t ps = read_ply_prop_u32(vr, o_pscl);
                uint32_t pc = read_ply_prop_u32(vr, o_pcol);

                float fx = (float)((pp >> 21) & 0x7FFu) * (1.0f / 2047.0f);
                float fy = (float)((pp >> 11) & 0x3FFu) * (1.0f / 1023.0f);
                float fz = (float)(pp & 0x7FFu) * (1.0f / 2047.0f);
                float px = read_ply_prop_f(cr, c_minx, PLY_FLOAT32) + fx * (read_ply_prop_f(cr, c_maxx, PLY_FLOAT32) - read_ply_prop_f(cr, c_minx, PLY_FLOAT32));
                float py = read_ply_prop_f(cr, c_miny, PLY_FLOAT32) + fy * (read_ply_prop_f(cr, c_maxy, PLY_FLOAT32) - read_ply_prop_f(cr, c_miny, PLY_FLOAT32));
                float pz = read_ply_prop_f(cr, c_minz, PLY_FLOAT32) + fz * (read_ply_prop_f(cr, c_maxz, PLY_FLOAT32) - read_ply_prop_f(cr, c_minz, PLY_FLOAT32));

                float fsx = (float)((ps >> 21) & 0x7FFu) * (1.0f / 2047.0f);
                float fsy = (float)((ps >> 11) & 0x3FFu) * (1.0f / 1023.0f);
                float fsz = (float)(ps & 0x7FFu) * (1.0f / 2047.0f);
                float sx = expf(clampf(read_ply_prop_f(cr, c_minsx, PLY_FLOAT32) + fsx * (read_ply_prop_f(cr, c_maxsx, PLY_FLOAT32) - read_ply_prop_f(cr, c_minsx, PLY_FLOAT32)), -14.0f, 5.0f));
                float sy = expf(clampf(read_ply_prop_f(cr, c_minsy, PLY_FLOAT32) + fsy * (read_ply_prop_f(cr, c_maxsy, PLY_FLOAT32) - read_ply_prop_f(cr, c_minsy, PLY_FLOAT32)), -14.0f, 5.0f));
                float sz = expf(clampf(read_ply_prop_f(cr, c_minsz, PLY_FLOAT32) + fsz * (read_ply_prop_f(cr, c_maxsz, PLY_FLOAT32) - read_ply_prop_f(cr, c_minsz, PLY_FLOAT32)), -14.0f, 5.0f));

                uint32_t which = (pr >> 30) & 3u;
                float qa = ((float)((pr >> 20) & 0x3FFu) * (1.0f / 1023.0f) - 0.5f) * 1.41421356f;
                float qb = ((float)((pr >> 10) & 0x3FFu) * (1.0f / 1023.0f) - 0.5f) * 1.41421356f;
                float qc = ((float)(pr & 0x3FFu) * (1.0f / 1023.0f) - 0.5f) * 1.41421356f;
                float qd = sqrtf(fmaxf(0.0f, 1.0f - qa * qa - qb * qb - qc * qc));
                float q[4] = {0, 0, 0, 0};
                q[which] = qd;
                int qi = 0;
                const float qrem[3] = {qa, qb, qc};
                for (uint32_t k = 0; k < 4; ++k) {
                    if (k != which) q[k] = qrem[qi++];
                }

                float cr_f = (float)((pc >> 24) & 0xFFu) * (1.0f / 255.0f);
                float cg_f = (float)((pc >> 16) & 0xFFu) * (1.0f / 255.0f);
                float cb_f = (float)((pc >> 8)  & 0xFFu) * (1.0f / 255.0f);
                uint8_t a8 = (uint8_t)(pc & 0xFFu);
                if (a8 < 2) continue;
                if (c_minr >= 0 && c_maxr >= 0) {
                    cr_f = read_ply_prop_f(cr, c_minr, PLY_FLOAT32) + cr_f * (read_ply_prop_f(cr, c_maxr, PLY_FLOAT32) - read_ply_prop_f(cr, c_minr, PLY_FLOAT32));
                    cg_f = read_ply_prop_f(cr, c_ming, PLY_FLOAT32) + cg_f * (read_ply_prop_f(cr, c_maxg, PLY_FLOAT32) - read_ply_prop_f(cr, c_ming, PLY_FLOAT32));
                    cb_f = read_ply_prop_f(cr, c_minb, PLY_FLOAT32) + cb_f * (read_ply_prop_f(cr, c_maxb, PLY_FLOAT32) - read_ply_prop_f(cr, c_minb, PLY_FLOAT32));
                }
                uint8_t r8 = (uint8_t)clampf(cr_f * 255.0f, 0.0f, 255.0f);
                uint8_t g8 = (uint8_t)clampf(cg_f * 255.0f, 0.0f, 255.0f);
                uint8_t b8 = (uint8_t)clampf(cb_f * 255.0f, 0.0f, 255.0f);
                raw.push_back({px, py, pz, sx, sy, sz, q[0], q[1], q[2], q[3], r8, g8, b8, a8});
            }
        } else if (!is_ascii) {
            // Standard Binary Little-Endian 3DGS PLY (or Binary Point-Cloud PLY)
            PlyPropType tx = PLY_FLOAT32, ty = PLY_FLOAT32, tz = PLY_FLOAT32;
            PlyPropType tdc0 = PLY_FLOAT32, tdc1 = PLY_FLOAT32, tdc2 = PLY_FLOAT32;
            PlyPropType tr = PLY_UINT8, tg = PLY_UINT8, tb = PLY_UINT8, topa = PLY_FLOAT32;
            PlyPropType ts0 = PLY_FLOAT32, ts1 = PLY_FLOAT32, ts2 = PLY_FLOAT32;
            PlyPropType trot0 = PLY_FLOAT32, trot1 = PLY_FLOAT32, trot2 = PLY_FLOAT32, trot3 = PLY_FLOAT32;

            int ox = find_prop(vert_elem, "x", &tx);
            int oy = find_prop(vert_elem, "y", &ty);
            int oz = find_prop(vert_elem, "z", &tz);
            int odc0 = find_prop(vert_elem, "f_dc_0", &tdc0);
            int odc1 = find_prop(vert_elem, "f_dc_1", &tdc1);
            int odc2 = find_prop(vert_elem, "f_dc_2", &tdc2);
            int or8  = find_prop(vert_elem, "red", &tr);
            int og8  = find_prop(vert_elem, "green", &tg);
            int ob8  = find_prop(vert_elem, "blue", &tb);
            int oopa = find_prop(vert_elem, "opacity", &topa);
            int os0  = find_prop(vert_elem, "scale_0", &ts0);
            int os1  = find_prop(vert_elem, "scale_1", &ts1);
            int os2  = find_prop(vert_elem, "scale_2", &ts2);
            int orot0 = find_prop(vert_elem, "rot_0", &trot0);
            int orot1 = find_prop(vert_elem, "rot_1", &trot1);
            int orot2 = find_prop(vert_elem, "rot_2", &trot2);
            int orot3 = find_prop(vert_elem, "rot_3", &trot3);

            if (ox < 0 || oy < 0 || oz < 0 || vert_elem->stride <= 0) {
                munmap((void*)map_ptr, file_sz);
                return -8;
            }
            has_explicit_scales = (os0 >= 0 && os1 >= 0 && os2 >= 0);

            size_t total_n = vert_elem->count;
            size_t max_avail = (file_sz > vert_byte_off) ? ((file_sz - vert_byte_off) / (size_t)vert_elem->stride) : 0;
            if (total_n > max_avail) total_n = max_avail;
            size_t step = (total_n > (size_t)MAX_GAUSSIAN_SPLATS)
                        ? ((total_n + MAX_GAUSSIAN_SPLATS - 1) / MAX_GAUSSIAN_SPLATS) : 1;
            raw.reserve(std::min(total_n, (size_t)MAX_GAUSSIAN_SPLATS));

            const float SH_C0 = 0.28209479177387814f;
            for (size_t i = 0; i < total_n && (int)raw.size() < MAX_GAUSSIAN_SPLATS; i += step) {
                const uint8_t* row = map_ptr + vert_byte_off + i * (size_t)vert_elem->stride;
                float px = read_ply_prop_f(row, ox, tx);
                float py = read_ply_prop_f(row, oy, ty);
                float pz = read_ply_prop_f(row, oz, tz);
                if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz)) continue;

                float alpha = 1.0f;
                if (oopa >= 0) {
                    float raw_opa = read_ply_prop_f(row, oopa, topa);
                    alpha = 1.0f / (1.0f + expf(-clampf(raw_opa, -16.0f, 16.0f)));
                }
                uint8_t a8 = (uint8_t)clampf(alpha * 255.0f, 0.0f, 255.0f);
                if (a8 < 2) continue;

                float rf = 0.75f, gf = 0.75f, bf = 0.75f;
                if (odc0 >= 0 && odc1 >= 0 && odc2 >= 0) {
                    rf = 0.5f + SH_C0 * read_ply_prop_f(row, odc0, tdc0);
                    gf = 0.5f + SH_C0 * read_ply_prop_f(row, odc1, tdc1);
                    bf = 0.5f + SH_C0 * read_ply_prop_f(row, odc2, tdc2);
                } else if (or8 >= 0 && og8 >= 0 && ob8 >= 0) {
                    float scale_c = (tr == PLY_UINT8) ? (1.0f / 255.0f) : 1.0f;
                    rf = read_ply_prop_f(row, or8, tr) * scale_c;
                    gf = read_ply_prop_f(row, og8, tg) * scale_c;
                    bf = read_ply_prop_f(row, ob8, tb) * scale_c;
                }
                uint8_t r8 = (uint8_t)clampf(rf * 255.0f, 0.0f, 255.0f);
                uint8_t g8 = (uint8_t)clampf(gf * 255.0f, 0.0f, 255.0f);
                uint8_t b8 = (uint8_t)clampf(bf * 255.0f, 0.0f, 255.0f);

                float sx = 0.015f, sy = 0.015f, sz = 0.015f;
                if (has_explicit_scales) {
                    sx = expf(clampf(read_ply_prop_f(row, os0, ts0), -14.0f, 5.0f));
                    sy = expf(clampf(read_ply_prop_f(row, os1, ts1), -14.0f, 5.0f));
                    sz = expf(clampf(read_ply_prop_f(row, os2, ts2), -14.0f, 5.0f));
                }

                float qw = 1.0f, qx = 0.0f, qy = 0.0f, qz = 0.0f;
                if (orot0 >= 0 && orot1 >= 0 && orot2 >= 0 && orot3 >= 0) {
                    qw = read_ply_prop_f(row, orot0, trot0);
                    qx = read_ply_prop_f(row, orot1, trot1);
                    qy = read_ply_prop_f(row, orot2, trot2);
                    qz = read_ply_prop_f(row, orot3, trot3);
                }
                raw.push_back({px, py, pz, sx, sy, sz, qw, qx, qy, qz, r8, g8, b8, a8});
            }
        } else {
            // ASCII PLY fallback
            has_explicit_scales = false;
            const char* cur = (const char*)(map_ptr + data_start);
            const char* end = (const char*)(map_ptr + file_sz);
            raw.reserve(std::min(vert_elem->count, (size_t)MAX_GAUSSIAN_SPLATS));
            while (cur < end && (int)raw.size() < MAX_GAUSSIAN_SPLATS) {
                float px = 0, py = 0, pz = 0, rf = 200, gf = 200, bf = 200;
                int nscan = sscanf(cur, "%f %f %f %f %f %f", &px, &py, &pz, &rf, &gf, &bf);
                if (nscan >= 3 && std::isfinite(px) && std::isfinite(py) && std::isfinite(pz)) {
                    if (rf <= 1.01f && gf <= 1.01f && bf <= 1.01f) { rf *= 255.0f; gf *= 255.0f; bf *= 255.0f; }
                    raw.push_back({px, py, pz, 0.015f, 0.015f, 0.015f, 1, 0, 0, 0,
                                   (uint8_t)clampf(rf, 0, 255), (uint8_t)clampf(gf, 0, 255), (uint8_t)clampf(bf, 0, 255), 235});
                }
                while (cur < end && *cur != '\n') ++cur;
                if (cur < end) ++cur;
            }
        }
    }

    munmap((void*)map_ptr, file_sz);
    if (raw.empty()) return -9;

    // Smart Robust Percentile Bounding & Scale Calibration
    const size_t N = raw.size();
    std::vector<float> xs, ys, zs;
    size_t sample_step = std::max((size_t)1, N / 8192);
    for (size_t i = 0; i < N; i += sample_step) {
        xs.push_back(raw[i].x);
        ys.push_back(raw[i].y);
        zs.push_back(raw[i].z);
    }
    std::sort(xs.begin(), xs.end());
    std::sort(ys.begin(), ys.end());
    std::sort(zs.begin(), zs.end());

    auto pct = [](const std::vector<float>& v, float p) -> float {
        if (v.empty()) return 0.0f;
        size_t idx = (size_t)clampf(p * (float)(v.size() - 1), 0.0f, (float)(v.size() - 1));
        return v[idx];
    };

    float x10 = pct(xs, 0.10f), x50 = pct(xs, 0.50f), x90 = pct(xs, 0.90f);
    float y10 = pct(ys, 0.10f), y50 = pct(ys, 0.50f), y90 = pct(ys, 0.90f);
    float z10 = pct(zs, 0.10f), z50 = pct(zs, 0.50f), z90 = pct(zs, 0.90f);
    float span = fmaxf(0.1f, fmaxf(x90 - x10, fmaxf(y90 - y10, z90 - z10)));

    // Check if origin (0,0,0) is already near the camera viewpoint (World Labs Marble / COLMAP standard!)
    bool origin_near_core = (fabsf(x50) < span * 1.4f && fabsf(y50) < span * 1.4f && fabsf(z50) < span * 1.8f);
    float off_x = origin_near_core ? 0.0f : x50;
    float off_y = origin_near_core ? 0.0f : y50;
    float off_z = origin_near_core ? 0.0f : z50;
    float norm_scale = (span > 65.0f || span < 0.8f) ? (8.5f / span) : 1.0f;
    float max_splat_s = fmaxf(0.25f, span * norm_scale * 0.16f);
    float default_pt_s = clampf(span * norm_scale * 0.0045f, 0.004f, 0.06f);

    auto scene = std::make_shared<SplatSceneCPU>();
    scene->count = (int)N;
    scene->tex_h = ((int)N + SPLAT_TEX_SPLATS_PER_ROW - 1) / SPLAT_TEX_SPLATS_PER_ROW;
    scene->is_demo = false;
    scene->centered_at_camera = true;
    snprintf(scene->label, sizeof(scene->label), "实景3DGS (%.1f万高斯)", (float)N / 10000.0f);
    scene->pos_xyz.resize(N * 3);
    scene->tex_rgba32f.assign((size_t)SPLAT_TEX_WIDTH * (size_t)scene->tex_h * 4, 0.0f);

    for (size_t i = 0; i < N; ++i) {
        const RawLoadedSplat& s = raw[i];
        float px = (s.x - off_x) * norm_scale;
        float py = (s.y - off_y) * norm_scale;
        float pz = (s.z - off_z) * norm_scale;
        float sx = has_explicit_scales ? fminf(s.sx * norm_scale, max_splat_s) : default_pt_s;
        float sy = has_explicit_scales ? fminf(s.sy * norm_scale, max_splat_s) : default_pt_s;
        float sz = has_explicit_scales ? fminf(s.sz * norm_scale, max_splat_s) : default_pt_s;
        scene->pos_xyz[i * 3 + 0] = px;
        scene->pos_xyz[i * 3 + 1] = py;
        scene->pos_xyz[i * 3 + 2] = pz;
        pack_splat_to_tex(scene->tex_rgba32f.data(), (int)i, px, py, pz, sx, sy, sz,
                          s.qw, s.qx, s.qy, s.qz, s.r, s.g, s.b, s.a);
    }

    pthread_mutex_lock(&g_splat_mutex);
    ensure_splat_sort_thread_started_locked();
    scene->scene_id = g_splat_next_scene_id++;
    g_splat_scene = scene;
    g_splat_sort_wanted = true;
    pthread_cond_signal(&g_splat_cond);
    pthread_mutex_unlock(&g_splat_mutex);

    uint64_t dt_ms = (now_monotonic_ns() - t0) / 1000000ULL;
    LOGI("Loaded 3DGS file '%s': %zu Gaussians in %llu ms (normScale=%.3f, camOrigin=%d)",
         filepath, N, (unsigned long long)dt_ms, norm_scale, origin_near_core ? 1 : 0);
    return (int)N;
}

[[maybe_unused]] static void ensure_msaa_fbo(int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (g_msaa_ready && g_msaa_w == w && g_msaa_h == h) return;

    if (g_msaa_fbo) {
        glDeleteFramebuffers(1, &g_msaa_fbo);
        glDeleteRenderbuffers(1, &g_msaa_color_rbo);
        glDeleteRenderbuffers(1, &g_msaa_depth_rbo);
        g_msaa_fbo = g_msaa_color_rbo = g_msaa_depth_rbo = 0;
    }

    glGenFramebuffers(1, &g_msaa_fbo);
    glGenRenderbuffers(1, &g_msaa_color_rbo);
    glGenRenderbuffers(1, &g_msaa_depth_rbo);

    glBindRenderbuffer(GL_RENDERBUFFER, g_msaa_color_rbo);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, w, h);

    glBindRenderbuffer(GL_RENDERBUFFER, g_msaa_depth_rbo);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_DEPTH24_STENCIL8, w, h);

    glBindFramebuffer(GL_FRAMEBUFFER, g_msaa_fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, g_msaa_color_rbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, g_msaa_depth_rbo);

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status == GL_FRAMEBUFFER_COMPLETE) {
        g_msaa_w = w;
        g_msaa_h = h;
        g_msaa_ready = true;
        LOGI("Created 4x MSAA Stereo FBO: %dx%d", w, h);
    } else {
        g_msaa_ready = false;
    }
}

[[maybe_unused]] static void ensure_lite_scale_fbo(int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (g_scale_ready && g_scale_w == w && g_scale_h == h) return;

    if (g_scale_fbo) {
        glDeleteFramebuffers(1, &g_scale_fbo);
        glDeleteTextures(1, &g_scale_color_tex);
        glDeleteRenderbuffers(1, &g_scale_depth_rbo);
        g_scale_fbo = g_scale_color_tex = g_scale_depth_rbo = 0;
    }

    glGenFramebuffers(1, &g_scale_fbo);
    glGenTextures(1, &g_scale_color_tex);
    glGenRenderbuffers(1, &g_scale_depth_rbo);

    glBindTexture(GL_TEXTURE_2D, g_scale_color_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glBindRenderbuffer(GL_RENDERBUFFER, g_scale_depth_rbo);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);

    glBindFramebuffer(GL_FRAMEBUFFER, g_scale_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_scale_color_tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, g_scale_depth_rbo);

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status == GL_FRAMEBUFFER_COMPLETE) {
        g_scale_w = w;
        g_scale_h = h;
        g_scale_ready = true;
        LOGI("[BeamProSmooth] Created 1x Dynamic Scale FBO: %dx%d", w, h);
    } else {
        g_scale_ready = false;
    }
}

// ============================================================================
// 4E. Shared Anisotropic Texture Filter & Left-Eye SBS Screenshot Helpers
// ============================================================================
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT     0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif

static GLfloat g_hw_max_anisotropy = 0.0f;
static bool g_hw_aniso_queried = false;

static void apply_trilinear_aniso_2d(GLuint tex, GLenum wrap_s, GLenum wrap_t, const char* debug_tag) {
    if (tex == 0) return;
    glBindTexture(GL_TEXTURE_2D, tex);
    while (glGetError() != GL_NO_ERROR) {}

    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (GLint)wrap_s);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (GLint)wrap_t);

    if (!g_hw_aniso_queried) {
        g_hw_aniso_queried = true;
        const char* exts = (const char*)glGetString(GL_EXTENSIONS);
        if (exts && strstr(exts, "GL_EXT_texture_filter_anisotropic") != nullptr) {
            GLfloat max_a = 1.0f;
            glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &max_a);
            if (glGetError() == GL_NO_ERROR && max_a >= 1.0f) {
                g_hw_max_anisotropy = max_a;
            }
        }
        if (g_hw_max_anisotropy < 1.0f) {
            GLfloat max_a = 1.0f;
            glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &max_a);
            if (glGetError() == GL_NO_ERROR && max_a > 1.0f) {
                g_hw_max_anisotropy = max_a;
            }
        }
        LOGI("[Tex] GL_EXT_texture_filter_anisotropic hardware max = %.1fx", g_hw_max_anisotropy);
    }

    if (g_hw_max_anisotropy > 1.0f) {
        GLfloat cap_aniso = g_state.perf_lite_mode ? 4.0f : 8.0f;
        GLfloat eff_aniso = fminf(g_hw_max_anisotropy, cap_aniso);
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, eff_aniso);
        (void)glGetError();
    }
    if (debug_tag && debug_tag[0] != '\0') {
        LOGI("[Tex] Configured Mipmap + Trilinear + %.1fx Anisotropic Filtering -> %s",
             g_hw_max_anisotropy, debug_tag);
    }
}

static std::atomic<bool> g_screenshot_requested{false};
static pthread_mutex_t g_screenshot_mutex = PTHREAD_MUTEX_INITIALIZER;
static std::vector<uint8_t> g_screenshot_rgba;
static int g_screenshot_w = 0;
static int g_screenshot_h = 0;

static void capture_left_eye_screenshot_if_requested(int width, int height, GLuint read_fbo = 0) {
    if (!g_screenshot_requested.exchange(false)) return;
    int disp_mode = 0;
    pthread_mutex_lock(&g_state.lock);
    disp_mode = g_state.stereo_display_mode;
    pthread_mutex_unlock(&g_state.lock);
    int lw = (disp_mode == 2) ? width : (width / 2);
    int lh = height;
    if (lw <= 0 || lh <= 0) return;

    size_t row_bytes = (size_t)lw * 4u;
    std::vector<uint8_t> raw(row_bytes * (size_t)lh);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, lw, lh, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);

    std::vector<uint8_t> flipped(raw.size());
    for (int y = 0; y < lh; ++y) {
        uint8_t* dst_row = flipped.data() + (size_t)y * row_bytes;
        memcpy(dst_row,
               raw.data() + (size_t)(lh - 1 - y) * row_bytes,
               row_bytes);
        for (int x = 0; x < lw; ++x) {
            dst_row[(size_t)x * 4u + 3u] = 255u;
        }
    }

    pthread_mutex_lock(&g_screenshot_mutex);
    g_screenshot_rgba.swap(flipped);
    g_screenshot_w = lw;
    g_screenshot_h = lh;
    pthread_mutex_unlock(&g_screenshot_mutex);
    LOGI("[Screenshot] Captured left-eye glReadPixels buffer (%dx%d, readFbo=%u)", lw, lh, read_fbo);
}

static pthread_mutex_t g_session_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile bool g_stop_requested = false;
static std::atomic<bool> g_need_6dof_perc_upgrade{false};
static int g_perc_fail_streak = 0;
static int g_api_cycle_count = 0;
static bool g_api_used_service_params = false;
static uint64_t g_session_first_try_ns = 0;
static int g_last_6dof_candidates = 0;
static int g_last_perc_total = 0;
static int g_active_perc_pid = -1;
static char g_active_perc_desc[96] = {0};
static char g_perc_group_diag[640] = {0};
static int g_zero_trans_pids[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
static int g_zero_trans_pid_count = 0;
static int g_untried_6dof_candidates = 0;
static uint32_t g_zero_trans_pose_streak = 0;
static jobject g_nr_ctx_global = nullptr;

static bool is_pid_marked_zero_trans(int pid) {
    for (int i = 0; i < g_zero_trans_pid_count; ++i) {
        if (g_zero_trans_pids[i] == pid) return true;
    }
    return false;
}

static void mark_pid_zero_trans(int pid) {
    if (pid < 0 || is_pid_marked_zero_trans(pid)) return;
    if (g_zero_trans_pid_count < 8) {
        g_zero_trans_pids[g_zero_trans_pid_count++] = pid;
    }
}

static void reset_zero_trans_marks() {
    g_zero_trans_pid_count = 0;
    for (int i = 0; i < 8; ++i) g_zero_trans_pids[i] = -1;
    g_zero_trans_pose_streak = 0;
    g_need_6dof_perc_upgrade.store(false);
}

static bool str_contains_ci(const char* hay, const char* needle) {
    if (!hay || !needle || needle[0] == '\0') return false;
    size_t nlen = strlen(needle);
    for (const char* p = hay; *p != '\0'; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0') {
            char a = p[i];
            char b = needle[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b) break;
            ++i;
        }
        if (i == nlen) return true;
    }
    return false;
}

static void ensure_defaults_locked() {
    if (g_state.defaults_ready) return;
    mat4_identity(g_state.head_pose.m);
    for (int e = 0; e < 2; ++e) {
        mat4_identity(g_state.eye_from_head[e].m);
        g_state.eye_from_head[e].m[12] = (e == 0) ? -0.0315f : 0.0315f;
        g_state.eye_fov[e].left_tan   = -0.435f;
        g_state.eye_fov[e].right_tan  =  0.435f;
        g_state.eye_fov[e].top_tan    =  0.245f;
        g_state.eye_fov[e].bottom_tan = -0.245f;
    }
    for (int i = 0; i < NUM_BODIES; ++i) {
        g_state.orbit_angles[i] = (float)i * 0.68f;
    }
    g_state.spin_angles[3] = -0.42f; // Start Earth with China / Asia-Pacific facing directly forward
    g_state.spatial_ui_expanded = false;
    g_state.ui_open_blend = 0.0f;
    g_state.defaults_ready = true;
}

static void teardown_handles_unlocked(
        uint64_t api_h, bool session_started,
        uint64_t hmd_h, uint64_t perc_group_h,
        uint64_t perc_h, bool perc_started,
        uint64_t cfg_h, bool ht_enabled,
        uint64_t head_h) {
    if (!g_nr.loaded) return;
    if (perc_h != 0) {
        if (ht_enabled && cfg_h != 0 && g_nr.NRConfigSetHandTrackingEnabled) {
            g_nr.NRConfigSetHandTrackingEnabled(perc_h, cfg_h, false);
        }
        if (g_nr.NRHandTrackingStop) {
            g_nr.NRHandTrackingStop(perc_h);
        }
        if (cfg_h != 0 && g_nr.NRConfigDestroy) {
            g_nr.NRConfigDestroy(perc_h, cfg_h);
        }
        if (head_h != 0 && g_nr.NRHeadTrackingDestroy) {
            g_nr.NRHeadTrackingDestroy(perc_h, head_h);
        }
        if (perc_started && g_nr.NRPerceptionStop) {
            g_nr.NRPerceptionStop(perc_h);
        }
        if (g_nr.NRPerceptionDestroy) {
            g_nr.NRPerceptionDestroy(perc_h);
        }
    }
    if (perc_group_h != 0 && g_nr.NRPerceptionGroupDestroy) {
        g_nr.NRPerceptionGroupDestroy(perc_group_h);
    }
    if (hmd_h != 0) {
        if (g_nr.NRHMDStop) g_nr.NRHMDStop(hmd_h);
        if (g_nr.NRHMDDestroy) g_nr.NRHMDDestroy(hmd_h);
    }
    if (api_h != 0) {
        if (g_nr.NRGlassDisconnect) {
            g_nr.NRGlassDisconnect(api_h);
        }
        if (session_started && g_nr.NRAPIStop) g_nr.NRAPIStop(api_h);
        if (g_nr.NRAPIDestroy) g_nr.NRAPIDestroy(api_h);
    }
}

static bool query_hmd_optics_unlocked(JNIEnv* env, uint64_t hmd_h,
                                      NRFov4f local_fov[2], bool have_fov[2],
                                      NRMat4f local_eye[2], bool have_eye[2]) {
    if (hmd_h == 0) return false;
    bool ok = false;
    for (int e = 0; e < 2; ++e) {
        NRFov4f fov = local_fov[e];
        if (g_nr.NRHMDGetComponentFov && g_nr.NRHMDGetComponentFov(hmd_h, e, &fov) == 0) {
            if (fabsf(fov.left_tan) > 0.05f && fabsf(fov.right_tan) > 0.05f) {
                local_fov[e] = fov;
                have_fov[e] = true;
                ok = true;
            }
        }
        clear_jni_exc(env);
        NRMat4f eye_mat;
        mat4_identity(eye_mat.m);
        if (g_nr.NRHMDGetComponentPoseFromHead && g_nr.NRHMDGetComponentPoseFromHead(hmd_h, e, &eye_mat) == 0) {
            if (fabsf(eye_mat.m[12]) > 0.005f) {
                local_eye[e] = eye_mat;
                have_eye[e] = true;
            }
        }
        clear_jni_exc(env);
    }
    return ok;
}

static bool try_start_nrsdk_session_sync(JNIEnv* env, jobject activity_or_ctx) {
    pthread_mutex_lock(&g_session_lock);
    if (g_stop_requested) {
        pthread_mutex_unlock(&g_session_lock);
        return false;
    }
    if (g_nr.session_active && g_nr.perception_active && !g_need_6dof_perc_upgrade.load()) {
        pthread_mutex_unlock(&g_session_lock);
        return true;
    }

    // If live runtime 6DoF verifier detected a 3DoF/0DoF-only perception group (exact (0,0,0) HeadPos
    // after warm-up while untried 6DoF candidates exist), cleanly tear down ONLY the perception handles
    // and upgrade to the next 6DoF candidate on the existing NRAPI + HMD session!
    if (g_need_6dof_perc_upgrade.exchange(false) && g_nr.perception_active) {
        pthread_mutex_lock(&g_state.lock);
        uint64_t old_perc = g_nr.perc_h;
        uint64_t old_cfg  = g_nr.cfg_h;
        uint64_t old_head = g_nr.head_h;
        bool old_ht       = g_nr.hand_tracking_enabled;
        g_nr.perc_h = 0;
        g_nr.cfg_h = 0;
        g_nr.head_h = 0;
        g_nr.perception_active = false;
        g_nr.hand_tracking_enabled = false;
        g_state.has_6dof_pose = false;
        g_state.has_6dof_translation = false;
        pthread_mutex_unlock(&g_state.lock);

        if (g_active_perc_pid >= 0) {
            mark_pid_zero_trans(g_active_perc_pid);
            LOGW("[NRSDK-6DoF] Upgrading from zero-translation PID=%d (%s) to next 6DoF PerceptionGroup!",
                 g_active_perc_pid, g_active_perc_desc);
        }
        teardown_handles_unlocked(0, false, 0, 0, old_perc, true, old_cfg, old_ht, old_head);
        clear_jni_exc(env);
        g_zero_trans_pose_streak = 0;
    }

    if (!load_nrsdk_loader()) {
        pthread_mutex_lock(&g_state.lock);
        snprintf(g_state.status_line, sizeof(g_state.status_line),
                 "3DoF 传感器 + 触控板立体模式 (未检测到 NRSDK 空间服务)");
        pthread_mutex_unlock(&g_state.lock);
        pthread_mutex_unlock(&g_session_lock);
        return false;
    }

    char service_params[512] = {0};
    NRFov4f local_fov[2];
    NRMat4f local_eye_mat[2];
    bool have_fov[2] = {false, false};
    bool have_eye_mat[2] = {false, false};

    pthread_mutex_lock(&g_state.lock);
    ensure_defaults_locked();
    snprintf(service_params, sizeof(service_params), "%s", g_state.service_params);
    local_fov[0] = g_state.eye_fov[0];
    local_fov[1] = g_state.eye_fov[1];
    local_eye_mat[0] = g_state.eye_from_head[0];
    local_eye_mat[1] = g_state.eye_from_head[1];
    pthread_mutex_unlock(&g_state.lock);

    uint64_t api_h = g_nr.api_h;
    uint64_t hmd_h = g_nr.hmd_h;
    uint64_t perc_group_h = g_nr.perc_group_h;
    bool hmd_cal = g_nr.hmd_calibrated;

    if (!g_nr.session_active || api_h == 0) {
        if (g_nr_ctx_global) {
            env->DeleteGlobalRef(g_nr_ctx_global);
            g_nr_ctx_global = nullptr;
        }
        g_nr_ctx_global = env->NewGlobalRef(activity_or_ctx);
        jobject ctx_arg = g_nr_ctx_global ? g_nr_ctx_global : activity_or_ctx;

        int rc = g_nr.NRAPICreate(ctx_arg, &api_h);
        clear_jni_exc(env);
        install_nebula_dlopen_hooks();
        if (!g_nr.NRHandTrackingStop) {
            g_nr.NRHandTrackingStop = reinterpret_cast<PFN_NRHandTrackingStop>(dlsym(RTLD_DEFAULT, "NRHandTrackingStop"));
        }
        if (!g_nr.NRGlassDisconnect) {
            g_nr.NRGlassDisconnect = reinterpret_cast<PFN_NRGlassDisconnect>(dlsym(RTLD_DEFAULT, "NRGlassDisconnect"));
        }
        (void)::dlerror();

        if (rc != 0 || api_h == 0 || g_stop_requested) {
            if (api_h != 0 && g_nr.NRAPIDestroy) g_nr.NRAPIDestroy(api_h);
            clear_jni_exc(env);
            if (g_nr_ctx_global) {
                env->DeleteGlobalRef(g_nr_ctx_global);
                g_nr_ctx_global = nullptr;
            }
            pthread_mutex_lock(&g_state.lock);
            snprintf(g_state.status_line, sizeof(g_state.status_line),
                     "正在连接 XREAL 空间服务 (NRAPICreate rc=%d)...", rc);
            pthread_mutex_unlock(&g_state.lock);
            pthread_mutex_unlock(&g_session_lock);
            return false;
        }

        if (service_params[0] != '\0' && g_nr.NRAPIInitSetChannelIdentifier) {
            g_nr.NRAPIInitSetChannelIdentifier(api_h, service_params);
            clear_jni_exc(env);
            g_api_used_service_params = true;
        } else {
            g_api_used_service_params = false;
        }

        rc = g_nr.NRAPIStart(api_h);
        clear_jni_exc(env);
        if (rc != 0 || g_stop_requested) {
            teardown_handles_unlocked(api_h, rc == 0, 0, 0, 0, false, 0, false, 0);
            clear_jni_exc(env);
            g_api_used_service_params = false;
            if (g_nr_ctx_global) {
                env->DeleteGlobalRef(g_nr_ctx_global);
                g_nr_ctx_global = nullptr;
            }
            pthread_mutex_lock(&g_state.lock);
            snprintf(g_state.status_line, sizeof(g_state.status_line),
                     "正在启动 XREAL 空间会话 (NRAPIStart rc=%d)...", rc);
            pthread_mutex_unlock(&g_state.lock);
            pthread_mutex_unlock(&g_session_lock);
            return false;
        }

        if (g_nr.NRHMDCreate && g_nr.NRHMDStart) {
            if (g_nr.NRHMDCreate(&hmd_h) == 0 && hmd_h != 0) {
                g_nr.NRHMDStart(hmd_h);
                clear_jni_exc(env);
                if (query_hmd_optics_unlocked(env, hmd_h, local_fov, have_fov, local_eye_mat, have_eye_mat)) {
                    hmd_cal = true;
                }
            }
        }
    }

    if (g_session_first_try_ns == 0) {
        g_session_first_try_ns = now_monotonic_ns();
    }
    uint64_t session_elapsed_ms = (now_monotonic_ns() - g_session_first_try_ns) / 1000000ULL;

    struct PercCandidate {
        int pid;
        int orig_idx;
        int score;
        bool is_6dof_tier;
        char desc_snip[80];
    };
    PercCandidate cands[32];
    int cand_total = 0;
    int sixdof_count = 0;
    int threedof_count = 0;
    char diag_accum[640] = {0};
    size_t diag_len = 0;

    if (g_nr.NRPerceptionGroupCreate) {
        if (perc_group_h == 0) {
            g_nr.NRPerceptionGroupCreate(&perc_group_h);
            clear_jni_exc(env);
        }
        if (perc_group_h != 0) {
            int pcount = 0;
            g_nr.NRPerceptionGroupGetCount(perc_group_h, &pcount);
            g_last_perc_total = pcount;

            bool any_chk_t0 = false;
            bool any_explicit_6dof = false;
            for (int i = 0; i < pcount && cand_total < 32; ++i) {
                const char* desc = nullptr;
                uint32_t dlen = 0;
                uint64_t features = 0;
                int pid = 0;
                bool chk_t0 = g_nr.NRPerceptionGroupCheckPerceptionType
                                  ? g_nr.NRPerceptionGroupCheckPerceptionType(perc_group_h, i, 0)
                                  : false;
                bool chk_t1 = g_nr.NRPerceptionGroupCheckPerceptionType
                                  ? g_nr.NRPerceptionGroupCheckPerceptionType(perc_group_h, i, 1)
                                  : false;
                if (g_nr.NRPerceptionGroupGetDescription) {
                    g_nr.NRPerceptionGroupGetDescription(perc_group_h, i, &desc, &dlen);
                }
                if (g_nr.NRPerceptionGroupGetSupportedFeatures) {
                    g_nr.NRPerceptionGroupGetSupportedFeatures(perc_group_h, i, &features);
                }
                g_nr.NRPerceptionGroupGetPerceptionId(perc_group_h, i, &pid);

                // IMPORTANT: NEVER filter on "controller" or "motion" in NRPerceptionGroup!
                // NRSDK 2.2 on XREAL Beam Pro (NebulaOS 2.0) includes "controller"/"motion" inside
                // the primary HMD 6DoF SLAM perception group description! Only skip standalone HID
                // gamepad/joystick entries that have zero HMD/6DoF/3DoF/SLAM/hand tokens.
                if (desc && (str_contains_ci(desc, "gamepad") || str_contains_ci(desc, "joystick")) &&
                    !str_contains_ci(desc, "6dof") && !str_contains_ci(desc, "3dof") &&
                    !str_contains_ci(desc, "slam") && !str_contains_ci(desc, "hmd") &&
                    !str_contains_ci(desc, "head") && !str_contains_ci(desc, "hand")) {
                    LOGI("Filtered out standalone gamepad PerceptionGroup[%d]: %s", i, desc);
                    continue;
                }

                bool explicit_6dof = desc && (str_contains_ci(desc, "6dof") ||
                                              str_contains_ci(desc, "slam") ||
                                              str_contains_ci(desc, "vio"));
                bool explicit_3dof = desc && !explicit_6dof && str_contains_ci(desc, "3dof");
                bool explicit_0dof = desc && !explicit_6dof &&
                                     (str_contains_ci(desc, "0dof") || str_contains_ci(desc, "nodof"));
                bool has_hand      = desc && str_contains_ci(desc, "hand");
                int feat_pop       = (int)__builtin_popcountll(features);

                if (chk_t0 && !explicit_3dof && !explicit_0dof) any_chk_t0 = true;
                if (explicit_6dof) any_explicit_6dof = true;

                bool is_6dof_tier = explicit_6dof || (!explicit_3dof && !explicit_0dof && chk_t0);
                int score = 0;
                if (explicit_6dof) {
                    score += 12000;
                } else if (!explicit_3dof && !explicit_0dof && chk_t0) {
                    score += 8000;
                } else if (!explicit_3dof && !explicit_0dof) {
                    score += 2000;
                } else if (explicit_3dof) {
                    score -= 6000;
                } else {
                    score -= 12000;
                }

                if (!explicit_3dof && !explicit_0dof) {
                    if (has_hand) score += 800;
                    if (features != 0) score += 300 + feat_pop * 15;
                } else {
                    if (has_hand) score += 200;
                    if (features != 0) score += 50 + feat_pop * 10;
                }
                // Preserve NRSDK native ordering (index 0 first) on ties
                score -= i;
                // Demote any PID already proven at runtime to output exact (0,0,0) zero translation
                if (is_pid_marked_zero_trans(pid)) {
                    score -= 25000;
                }

                PercCandidate& pc = cands[cand_total++];
                pc.pid = pid;
                pc.orig_idx = i;
                pc.score = score;
                pc.is_6dof_tier = is_6dof_tier;
                snprintf(pc.desc_snip, sizeof(pc.desc_snip), "%s", (desc && desc[0]) ? desc : "-");

                LOGI("[NRSDK-PercGroup] [%d/%d] pid=%d t0=%d t1=%d feat=0x%llx score=%d desc=\"%s\"",
                     i, pcount, pid, chk_t0 ? 1 : 0, chk_t1 ? 1 : 0,
                     (unsigned long long)features, score, pc.desc_snip);

                if (diag_len + 64 < sizeof(diag_accum)) {
                    int n = snprintf(diag_accum + diag_len, sizeof(diag_accum) - diag_len,
                                     "%s#%d(id=%d,t=%d/%d,f=0x%llx,s=%d,%s)",
                                     (diag_len > 0) ? " " : "",
                                     i, pid, chk_t0 ? 1 : 0, chk_t1 ? 1 : 0,
                                     (unsigned long long)features, score, pc.desc_snip);
                    if (n > 0) diag_len += (size_t)n;
                }
            }

            // Fallback: if NRSDK exposed neither "6dof" in desc nor chk_t0=1, treat non-3DoF/0DoF
            // entries with non-zero features as 6DoF-tier candidates in native SDK order.
            if (!any_explicit_6dof && !any_chk_t0) {
                for (int k = 0; k < cand_total; ++k) {
                    if (cands[k].score > 0) cands[k].is_6dof_tier = true;
                }
            }

            // Sort candidates strictly descending by score (stable on ties via orig_idx)
            for (int a = 0; a < cand_total; ++a) {
                for (int b = a + 1; b < cand_total; ++b) {
                    if (cands[b].score > cands[a].score) {
                        PercCandidate tmp = cands[a];
                        cands[a] = cands[b];
                        cands[b] = tmp;
                    }
                }
            }
        }
    }

    int candidate_pids[32] = {0};
    int candidate_orig_scores[32] = {0};
    char candidate_descs[32][80];
    int candidate_count = 0;
    int untried_6dof = 0;

    for (int k = 0; k < cand_total; ++k) {
        if (cands[k].is_6dof_tier) {
            sixdof_count++;
            if (!is_pid_marked_zero_trans(cands[k].pid)) {
                untried_6dof++;
            }
            if (candidate_count < 32) {
                candidate_pids[candidate_count] = cands[k].pid;
                candidate_orig_scores[candidate_count] = cands[k].score;
                snprintf(candidate_descs[candidate_count], 80, "%s", cands[k].desc_snip);
                candidate_count++;
            }
        } else {
            threedof_count++;
        }
    }
    g_last_6dof_candidates = sixdof_count;

    // Critical 6DoF guard: when true 6DoF candidate sources exist, DO NOT prematurely fall back
    // and lock into 3DoF during the first 6.0s SLAM warm-up window!
    if (sixdof_count == 0 || session_elapsed_ms >= 6000ULL) {
        for (int k = 0; k < cand_total && candidate_count < 32; ++k) {
            if (!cands[k].is_6dof_tier) {
                candidate_pids[candidate_count] = cands[k].pid;
                candidate_orig_scores[candidate_count] = cands[k].score;
                snprintf(candidate_descs[candidate_count], 80, "%s", cands[k].desc_snip);
                candidate_count++;
            }
        }
    } else if (threedof_count > 0) {
        LOGI("Holding 3DoF fallback (%d src) while 6DoF SLAM warms up (elapsed=%llums < 6000ms, 6dofSrc=%d)",
             threedof_count, (unsigned long long)session_elapsed_ms, sixdof_count);
    }
    if (candidate_count == 0 && sixdof_count == 0) {
        candidate_pids[0] = 1; snprintf(candidate_descs[0], 80, "fallback_1");
        candidate_pids[1] = 2; snprintf(candidate_descs[1], 80, "fallback_2");
        candidate_count = 2;
    }

    uint64_t perc_h = 0;
    bool perc_active = false;
    int active_pid = -1;
    char active_desc[80] = "-";
    for (int ci = 0; ci < candidate_count && !g_stop_requested; ++ci) {
        int pid = candidate_pids[ci];
        uint64_t ph = 0;
        int rc_create = g_nr.NRPerceptionCreate(pid, &ph);
        clear_jni_exc(env);
        if (rc_create == 0 && ph != 0) {
            int rc_pstart = g_nr.NRPerceptionStart(ph);
            clear_jni_exc(env);
            if (rc_pstart == 0) {
                perc_h = ph;
                perc_active = true;
                active_pid = pid;
                snprintf(active_desc, sizeof(active_desc), "%s", candidate_descs[ci]);
                LOGI("[NRSDK-PercStart] Started Perception PID=%d (score=%d, desc=\"%s\")",
                     pid, candidate_orig_scores[ci], active_desc);
                break;
            } else if (g_nr.NRPerceptionDestroy) {
                g_nr.NRPerceptionDestroy(ph);
                clear_jni_exc(env);
            }
        }
    }

    uint64_t head_h = 0;
    uint64_t cfg_h = 0;
    bool ht_enabled = false;
    if (perc_active && perc_h != 0 && !g_stop_requested) {
        if (!hmd_cal && hmd_h != 0) {
            if (query_hmd_optics_unlocked(env, hmd_h, local_fov, have_fov, local_eye_mat, have_eye_mat)) {
                hmd_cal = true;
            }
        }
        if (g_nr.NRHeadTrackingCreate) {
            g_nr.NRHeadTrackingCreate(perc_h, &head_h);
            clear_jni_exc(env);
        }
        if (g_nr.NRConfigCreate) {
            if (g_nr.NRConfigCreate(perc_h, &cfg_h) == 0 && cfg_h != 0 && g_nr.NRConfigSetHandTrackingEnabled) {
                int rc_ht = g_nr.NRConfigSetHandTrackingEnabled(perc_h, cfg_h, true);
                clear_jni_exc(env);
                ht_enabled = (rc_ht == 0);
                LOGI("NRConfigSetHandTrackingEnabled(true) rc=%d", rc_ht);
            }
        }
    }

    if (g_stop_requested) {
        teardown_handles_unlocked(api_h, true, hmd_h, perc_group_h, perc_h, perc_active, cfg_h, ht_enabled, head_h);
        clear_jni_exc(env);
        pthread_mutex_unlock(&g_session_lock);
        return false;
    }

    if (!perc_active) {
        if (perc_group_h != 0 && g_nr.NRPerceptionGroupDestroy) {
            g_nr.NRPerceptionGroupDestroy(perc_group_h);
            clear_jni_exc(env);
            perc_group_h = 0;
        }
        g_perc_fail_streak++;
        // Only cycle NRAPI once if stale channel_id was present AND after the 6s 6DoF warm-up window!
        if (g_perc_fail_streak >= 5 && session_elapsed_ms >= 6000ULL && g_api_cycle_count < 1 && g_api_used_service_params) {
            g_perc_fail_streak = 0;
            g_api_cycle_count++;
            g_api_used_service_params = false;
            teardown_handles_unlocked(api_h, true, hmd_h, 0, 0, false, 0, false, 0);
            clear_jni_exc(env);
            if (g_nr_ctx_global) {
                env->DeleteGlobalRef(g_nr_ctx_global);
                g_nr_ctx_global = nullptr;
            }
            pthread_mutex_lock(&g_state.lock);
            g_state.service_params[0] = '\0';
            g_nr.api_h = 0;
            g_nr.hmd_h = 0;
            g_nr.perc_group_h = 0;
            g_nr.perc_h = 0;
            g_nr.cfg_h = 0;
            g_nr.head_h = 0;
            g_nr.hmd_calibrated = false;
            g_nr.hand_tracking_enabled = false;
            g_nr.perception_active = false;
            g_nr.session_active = false;
            pthread_mutex_unlock(&g_state.lock);
            pthread_mutex_unlock(&g_session_lock);
            return false;
        }
    } else {
        g_perc_fail_streak = 0;
    }

    pthread_mutex_lock(&g_state.lock);
    for (int e = 0; e < 2; ++e) {
        if (have_fov[e]) g_state.eye_fov[e] = local_fov[e];
        if (have_eye_mat[e]) g_state.eye_from_head[e] = local_eye_mat[e];
    }
    g_nr.api_h = api_h;
    g_nr.hmd_h = hmd_h;
    g_nr.perc_group_h = perc_group_h;
    g_nr.perc_h = perc_h;
    g_nr.cfg_h = cfg_h;
    g_nr.head_h = head_h;
    g_nr.hmd_calibrated = hmd_cal;
    g_nr.hand_tracking_enabled = ht_enabled;
    g_nr.perception_active = perc_active;
    g_nr.session_active = (api_h != 0);
    g_active_perc_pid = active_pid;
    snprintf(g_active_perc_desc, sizeof(g_active_perc_desc), "%s", active_desc);
    if (diag_accum[0] != '\0') {
        snprintf(g_perc_group_diag, sizeof(g_perc_group_diag), "%s", diag_accum);
    }
    g_untried_6dof_candidates = (perc_active && untried_6dof > 0) ? (untried_6dof - 1) : 0;
    g_zero_trans_pose_streak = 0;
    if (perc_active) {
        snprintf(g_state.status_line, sizeof(g_state.status_line),
                 "NRSDK 6DoF 空间定位激活 (ID=%d) | 10项裸手手势在线", active_pid);
    } else {
        snprintf(g_state.status_line, sizeof(g_state.status_line),
                 "双目 3D SBS 已激活 | 正在唤醒眼镜双目手势相机...");
    }
    pthread_mutex_unlock(&g_state.lock);

    pthread_mutex_unlock(&g_session_lock);
    return perc_active;
}

static void stop_nrsdk_session(JNIEnv* env) {
    g_stop_requested = true;
    pthread_mutex_lock(&g_session_lock);

    pthread_mutex_lock(&g_state.lock);
    uint64_t api_h = g_nr.api_h;
    bool session_started = g_nr.session_active;
    uint64_t hmd_h = g_nr.hmd_h;
    uint64_t perc_group_h = g_nr.perc_group_h;
    uint64_t perc_h = g_nr.perc_h;
    bool perc_started = g_nr.perception_active;
    uint64_t cfg_h = g_nr.cfg_h;
    bool ht_enabled = g_nr.hand_tracking_enabled;
    uint64_t head_h = g_nr.head_h;

    g_nr.api_h = 0;
    g_nr.hmd_h = 0;
    g_nr.perc_group_h = 0;
    g_nr.perc_h = 0;
    g_nr.cfg_h = 0;
    g_nr.head_h = 0;
    g_nr.hmd_calibrated = false;
    g_nr.session_active = false;
    g_nr.perception_active = false;
    g_nr.hand_tracking_enabled = false;
    g_active_perc_pid = -1;
    g_active_perc_desc[0] = '\0';
    reset_zero_trans_marks();
    g_state.has_6dof_pose = false;
    g_state.has_6dof_translation = false;
    g_state.anchored_6dof = false;
    g_state.anchored_6dof_trans = false;
    g_state.scene_mode = SCENE_SOLAR_SYSTEM;
    g_state.target_scene_mode = SCENE_SOLAR_SYSTEM;
    g_state.scene_switching = false;
    g_state.scene_blackout = 0.0f;
    g_state.spatial_ui_expanded = false;
    g_state.ui_open_blend = 0.0f;
    g_state.focus_planet_mode = false;
    g_state.focus_blend = 0.0f;
    g_state.pending_moon_audio_cmd = 2;
    pthread_mutex_unlock(&g_state.lock);

    if (g_nr.loaded && (api_h != 0 || perc_h != 0 || hmd_h != 0 || perc_group_h != 0)) {
        teardown_handles_unlocked(api_h, session_started, hmd_h, perc_group_h, perc_h, perc_started, cfg_h, ht_enabled, head_h);
    }
    g_api_used_service_params = false;
    if (env) {
        clear_jni_exc(env);
        if (g_nr_ctx_global) {
            env->DeleteGlobalRef(g_nr_ctx_global);
            g_nr_ctx_global = nullptr;
        }
    }

    pthread_mutex_unlock(&g_session_lock);
}

// Releases legacy NRSDK handles seamlessly when XREAL One / One Pro / 1S (built-in X1 chip)
// is detected on a non-Beam Pro host (or triggers "Set Property 37 error"), WITHOUT resetting
// current active scene, BGM, or orbital progress!
static void abort_nrsdk_for_x1_chip(JNIEnv* env) {
    g_stop_requested = true;
    pthread_mutex_lock(&g_session_lock);

    pthread_mutex_lock(&g_state.lock);
    uint64_t api_h = g_nr.api_h;
    bool session_started = g_nr.session_active;
    uint64_t hmd_h = g_nr.hmd_h;
    uint64_t perc_group_h = g_nr.perc_group_h;
    uint64_t perc_h = g_nr.perc_h;
    bool perc_started = g_nr.perception_active;
    uint64_t cfg_h = g_nr.cfg_h;
    bool ht_enabled = g_nr.hand_tracking_enabled;
    uint64_t head_h = g_nr.head_h;

    g_nr.api_h = 0;
    g_nr.hmd_h = 0;
    g_nr.perc_group_h = 0;
    g_nr.perc_h = 0;
    g_nr.cfg_h = 0;
    g_nr.head_h = 0;
    g_nr.hmd_calibrated = false;
    g_nr.session_active = false;
    g_nr.perception_active = false;
    g_nr.hand_tracking_enabled = false;
    g_state.has_6dof_pose = false;
    g_state.x1_native_chip_mode = true;
    snprintf(g_state.status_line, sizeof(g_state.status_line),
             "XREAL One (X1空间芯片) 原生空间防抖接管 | 触控板/手柄就绪");
    pthread_mutex_unlock(&g_state.lock);

    if (g_nr.loaded && (api_h != 0 || perc_h != 0 || hmd_h != 0 || perc_group_h != 0)) {
        teardown_handles_unlocked(api_h, session_started, hmd_h, perc_group_h, perc_h, perc_started, cfg_h, ht_enabled, head_h);
    }
    g_api_used_service_params = false;
    if (env) {
        clear_jni_exc(env);
        if (g_nr_ctx_global) {
            env->DeleteGlobalRef(g_nr_ctx_global);
            g_nr_ctx_global = nullptr;
        }
    }
    pthread_mutex_unlock(&g_session_lock);
}

static uint64_t g_last_frame_ns = 0;

static uint64_t now_monotonic_ns() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static void set_banner_locked(int banner_idx, const char* short_label, float hold_sec) {
    if (banner_idx >= 0 && banner_idx < NUM_BANNERS) {
        g_state.active_banner_idx = banner_idx;
        g_state.banner_hold_timer = hold_sec;
    }
    if (short_label) {
        g_state.last_gesture_label = short_label;
    }
}

static float next_rand01_locked() {
    g_state.rng_seed = g_state.rng_seed * 1664525u + 1013904223u;
    return (float)(g_state.rng_seed & 0xFFFFu) / 65535.0f;
}

// Spawn a 3D Shockwave Flash Ring (Sungrazer Solar Impact or Planetary Atmosphere Graze!)
static void spawn_cosmic_flash_locked(Vec3 local_p, float max_r, float max_life,
                                      float r, float g, float b, float px, float rz) {
    int slot = 0;
    float oldest = 999.0f;
    for (int i = 0; i < MAX_COSMIC_FLASHES; ++i) {
        if (!g_state.cosmic_flashes[i].active) { slot = i; break; }
        float rem = g_state.cosmic_flashes[i].max_life - g_state.cosmic_flashes[i].life;
        if (rem < oldest) { oldest = rem; slot = i; }
    }
    CosmicFlash& fl = g_state.cosmic_flashes[slot];
    fl.active = true;
    fl.local_pos = local_p;
    fl.pitch_x = px;
    fl.roll_z = rz;
    fl.life = 0.0f;
    fl.max_life = max_life;
    fl.max_rad = max_r;
    fl.color[0] = r; fl.color[1] = g; fl.color[2] = b;
}

// Spawn a 3D Newtonian Gravity Comet / Bolide Fireball in orb-local space
static void spawn_comet_ex_locked(Vec3 local_p, Vec3 local_v,
                                  float r, float g, float b,
                                  float ir, float ig, float ib,
                                  float delay_sec, float size_mult, float max_life) {
    int slot = 0;
    float oldest = 999.0f;
    for (int i = 0; i < MAX_COMETS; ++i) {
        if (!g_state.comets[i].active) {
            slot = i;
            break;
        }
        float rem = (g_state.comets[i].max_life + g_state.comets[i].delay) - g_state.comets[i].life;
        if (rem < oldest) {
            oldest = rem;
            slot = i;
        }
    }
    GravityComet& c = g_state.comets[slot];
    c.active = true;
    c.delay = delay_sec;
    c.size_mult = size_mult;
    c.local_pos = local_p;
    c.local_vel = local_v;
    c.life = 0.0f;
    c.max_life = max_life;
    c.color[0] = r;     c.color[1] = g;     c.color[2] = b;
    c.ion_color[0] = ir; c.ion_color[1] = ig; c.ion_color[2] = ib;
    c.grazed_mask = 0;
    c.tail_len = 0;
}

static void spawn_comet_local_locked(Vec3 local_p, Vec3 local_v, float r, float g, float b) {
    spawn_comet_ex_locked(local_p, local_v, r, g, b, 0.22f, 0.72f, 1.00f, 0.0f, 1.15f, 6.5f);
}

// Solar Flare effect cancelled per user design — kept as safe no-op stub
static void trigger_solar_super_flare_locked() {
    g_state.flare_progress = -1.0f;
    g_state.flare_hit_mask = 0;
}

// Multi-Wave 3D Interstellar Meteor & Bolide Storm (`流星风暴` — 44 Fireballs across 3 Choreography Groups!)
static void spawn_meteor_shower_locked() {
    // Authentic astronomical bolide emission spectra (Mg Emerald-Cyan, Ion Sapphire, Fe Solar-Gold, Na Crimson-Violet)
    static const float kSpecHead[4][3] = {
        {0.58f, 1.00f, 0.88f},
        {0.62f, 0.88f, 1.00f},
        {1.00f, 0.88f, 0.52f},
        {1.00f, 0.65f, 0.92f}
    };
    static const float kSpecIon[4][3] = {
        {0.08f, 0.96f, 0.68f},
        {0.16f, 0.56f, 1.00f},
        {1.00f, 0.44f, 0.08f},
        {0.96f, 0.20f, 0.72f}
    };

    // Group A (32 bolides): High-density 3D Radiant Cosmic Meteor Volley slicing diagonally across the Solar System!
    float rad_az = 0.62f + next_rand01_locked() * 0.55f;
    Vec3 stream_dir = v3_norm({-cosf(rad_az) * 0.86f, -0.42f, -sinf(rad_az) * 0.45f});
    Vec3 u_perp = v3_norm(v3_cross(stream_dir, {0.0f, 1.0f, 0.0f}));
    Vec3 v_perp = v3_cross(u_perp, stream_dir);

    for (int i = 0; i < 32; ++i) {
        float sx = (next_rand01_locked() - 0.5f) * 0.64f;
        float sy = (next_rand01_locked() - 0.5f) * 0.38f;
        float back = 0.30f + next_rand01_locked() * 0.28f;
        Vec3 lp = v3_add(v3_scale(stream_dir, -back),
                  v3_add(v3_scale(u_perp, sx), v3_scale(v_perp, sy)));
        float spd = 0.52f + next_rand01_locked() * 0.30f;
        Vec3 jitter = {(next_rand01_locked() - 0.5f) * 0.045f,
                       (next_rand01_locked() - 0.5f) * 0.040f,
                       (next_rand01_locked() - 0.5f) * 0.045f};
        Vec3 lv = v3_add(v3_scale(stream_dir, spd), jitter);
        int sp = i % 4;
        float dly = (float)i * 0.036f; // Tight multi-wave volley -> 20+ simultaneous blazing streaks across sky!
        float sz  = (i % 5 == 0) ? (1.48f + next_rand01_locked() * 0.35f) : (0.86f + next_rand01_locked() * 0.38f);
        spawn_comet_ex_locked(lp, lv,
                              kSpecHead[sp][0], kSpecHead[sp][1], kSpecHead[sp][2],
                              kSpecIon[sp][0],  kSpecIon[sp][1],  kSpecIon[sp][2],
                              dly, sz, 3.2f);
    }

    // Group B (10 bolides): Planet-Skimming Hyperbolic Fireballs (whipping past Earth, Mars, Jupiter & Saturn!)
    const int target_planets[4] = {3, 4, 5, 6};
    float r_scale = 1.0f - 0.72f * g_state.gather_blend;
    for (int i = 0; i < 10; ++i) {
        int b = target_planets[i % 4];
        float ang = g_state.orbit_angles[b] * (1.0f - g_state.align_blend) + 0.35f * g_state.align_blend;
        float pr  = kPlanets[b].orbit_r * r_scale;
        Vec3 p_pos = {cosf(ang) * pr, 0.0f, sinf(ang) * pr};
        float inc = ((i & 1) ? 1.0f : -1.0f) * (0.35f + next_rand01_locked() * 0.35f);
        Vec3 approach = v3_norm({-sinf(ang + 0.6f), inc, cosf(ang + 0.6f)});
        Vec3 aim_pt = v3_add(p_pos, {0.0f, (next_rand01_locked() - 0.5f) * 0.02f, 0.0f});
        Vec3 lp = v3_sub(aim_pt, v3_scale(approach, 0.26f + next_rand01_locked() * 0.10f));
        Vec3 lv = v3_scale(approach, 0.38f + next_rand01_locked() * 0.14f);
        int sp = (i + 1) % 4;
        spawn_comet_ex_locked(lp, lv,
                              kSpecHead[sp][0], kSpecHead[sp][1], kSpecHead[sp][2],
                              kSpecIon[sp][0],  kSpecIon[sp][1],  kSpecIon[sp][2],
                              0.10f + (float)i * 0.12f, 1.18f, 3.8f);
    }

    // Group C (8 Giant Kreutz Sungrazer Comets): Diving into the Sun & detonating solar crown splashes!
    for (int i = 0; i < 8; ++i) {
        float ang = (float)i * (6.2831853f / 8.0f) + next_rand01_locked() * 0.45f;
        float rad = 0.28f + next_rand01_locked() * 0.10f;
        float y   = ((i & 1) ? 1.0f : -1.0f) * (0.06f + next_rand01_locked() * 0.11f);
        Vec3 lp   = {cosf(ang) * rad, y, sinf(ang) * rad};
        Vec3 inw  = v3_scale(v3_norm(lp), -0.30f - next_rand01_locked() * 0.08f);
        Vec3 tang = {-sinf(ang) * 0.09f, 0.0f, cosf(ang) * 0.09f};
        Vec3 lv   = v3_add(inw, tang);
        spawn_comet_ex_locked(lp, lv,
                              1.00f, 0.90f, 0.62f,
                              0.18f, 0.72f, 1.00f,
                              0.08f + (float)i * 0.16f, 1.48f, 4.5f);
    }
}

static Quat get_globe_showcase_rot(int body_id) {
    float spin_y = 0.0f;
    float pitch_x = 0.18f;
    float roll_z = 0.08f;
    switch (body_id) {
        case 3:  // Earth: East Asia / China / SE Asia / Australia / Western Pacific (matches Cosmic XR!)
            spin_y = -0.46f; pitch_x = 0.24f; roll_z = 0.14f; break;
        case 4:  // Mars: Valles Marineris & Tharsis volcanoes
            spin_y = 0.52f;  pitch_x = 0.20f; roll_z = 0.12f; break;
        case 5:  // Jupiter: Equatorial belts & Great Red Spot latitude
            spin_y = -0.35f; pitch_x = 0.16f; roll_z = 0.05f; break;
        case 6:  // Saturn: Dramatic 3D Cassini ring tilt & ring shadow on cloud tops!
            spin_y = 0.25f;  pitch_x = 0.42f; roll_z = -0.30f; break;
        case 7:  // Uranus: Iconic sideways axial tilt + icy vertical rings
            spin_y = 0.15f;  pitch_x = 0.28f; roll_z = 1.32f; break;
        case 8:  // Neptune: Deep cobalt supersonic storm bands
            spin_y = -0.30f; pitch_x = 0.22f; roll_z = 0.18f; break;
        case 9:  // Pluto: Heart-shaped Tombaugh Regio / Sputnik Planitia
            spin_y = 0.08f;  pitch_x = 0.22f; roll_z = 0.16f; break;
        case 10: // Moon: True LRO Near Side (Mare Tranquillitatis & Tycho)
            spin_y = -1.57f; pitch_x = 0.16f; roll_z = 0.06f; break;
        default:
            spin_y = -0.25f; pitch_x = 0.18f; roll_z = 0.08f; break;
    }
    Quat qy = quat_from_axis_angle({0.0f, 1.0f, 0.0f}, spin_y);
    Quat qz = quat_from_axis_angle({0.0f, 0.0f, 1.0f}, roll_z);
    Quat qx = quat_from_axis_angle({1.0f, 0.0f, 0.0f}, pitch_x);
    return quat_norm(quat_mul(qx, quat_mul(qz, qy)));
}

static void reset_globe_for_slot_locked(int slot, bool reset_dwell) {
    slot = (slot < 0) ? 0 : ((slot >= NUM_BODIES) ? (NUM_BODIES - 1) : slot);
    g_state.globe.active_slot = slot;
    int body = kCarouselOrder[slot];
    g_state.selected_body = body;
    g_state.globe.globe_rot = get_globe_showcase_rot(body);
    g_state.globe.globe_ang_vel = {0.0f, (body == 2 || body == 7) ? -0.055f : 0.065f, 0.0f};
    g_state.globe.globe_scale = 1.0f;
    g_state.globe.touch_glow = 0.0f;
    if (reset_dwell) {
        g_state.globe.dwell_sec = 0.0f;
        g_state.globe.enlarged = false;
    }
}

static void enter_globe_detail_locked(bool immediate_enlarge = false) {
    if (g_state.scene_mode == SCENE_MOON_SURFACE || g_state.target_scene_mode == SCENE_MOON_SURFACE) {
        g_state.pending_moon_audio_cmd = 2; // Smoothly fade out Moon music when entering Globe Detail
    }
    if (g_state.scene_mode == SCENE_EARTH_LAUNCH || g_state.target_scene_mode == SCENE_EARTH_LAUNCH) {
        g_state.launch.pending_video_cmd = 2; // Stop launch video when entering Globe Detail
    }
    int init_body = (g_state.selected_body >= 0 && g_state.selected_body < NUM_BODIES) ? g_state.selected_body : 3;
    int slot = body_to_carousel_slot(init_body);

    g_state.spatial_ui_expanded = false; // Auto-collapse top menu so carousel & sci-fi HUD are 100% clean!
    g_state.focus_planet_mode = false;
    g_state.globe.carousel_pos = (float)slot;
    g_state.globe.carousel_vel = 0.0f;
    g_state.globe.swiping_carousel = false;
    g_state.globe.pinch_spinning = false;
    g_state.globe.two_hand_zoom = false;
    reset_globe_for_slot_locked(slot, true);
    if (immediate_enlarge) {
        g_state.globe.dwell_sec = 1.0f;
        g_state.globe.enlarged = true;
        g_state.globe.enlarge_blend = 1.0f;
    } else {
        g_state.globe.dwell_sec = 0.0f;
        g_state.globe.enlarged = false;
        g_state.globe.enlarge_blend = 0.0f;
    }

    uint64_t now_ns = now_monotonic_ns();
    bool gl_live = (g_last_frame_ns > 0) && ((now_ns - g_last_frame_ns) < 250000000ULL);
    g_state.target_scene_mode = SCENE_GLOBE_DETAIL;
    if (gl_live && g_state.scene_mode == SCENE_MOON_SURFACE) {
        g_state.scene_switching = true;
    } else {
        g_state.scene_mode = SCENE_GLOBE_DETAIL;
        g_state.scene_switching = false;
        g_state.scene_blackout = 0.0f;
    }

    g_state.active_button_flash = 9;
    g_state.button_flash_timer = 0.55f;
    g_state.pending_event_type = 2;
    g_state.pending_event_arg = 11;
    set_banner_locked(17, "🪐滑动选星(停1秒变大)·伸手拨转星球", 2.8f);
    LOGI("Entered SCENE_GLOBE_DETAIL (slot=%d body=%d immediate=%d)", slot, init_body, immediate_enlarge ? 1 : 0);
}

static void exit_globe_detail_locked() {
    g_state.spatial_ui_expanded = false;
    g_state.target_scene_mode = SCENE_SOLAR_SYSTEM;
    g_state.globe.swiping_carousel = false;
    g_state.globe.pinch_spinning = false;
    g_state.globe.two_hand_zoom = false;

    g_state.scene_mode = SCENE_SOLAR_SYSTEM;
    g_state.scene_switching = false;
    g_state.scene_blackout = 0.0f;
    g_state.needs_reanchor = true;

    g_state.active_button_flash = 9;
    g_state.button_flash_timer = 0.55f;
    g_state.pending_event_type = 2;
    g_state.pending_event_arg = 11;
    set_banner_locked(0, "🌌已返回太阳系全景", 2.0f);
    LOGI("Exited SCENE_GLOBE_DETAIL -> SCENE_SOLAR_SYSTEM");
}

static void select_body_delta_locked(int delta) {
    if (g_state.scene_mode == SCENE_GLOBE_DETAIL || g_state.target_scene_mode == SCENE_GLOBE_DETAIL) {
        int next_slot = clampf((float)(g_state.globe.active_slot + delta), 0.0f, (float)(NUM_BODIES - 1));
        if (next_slot == g_state.globe.active_slot && delta != 0) {
            next_slot = (g_state.globe.active_slot + delta + NUM_BODIES) % NUM_BODIES;
        }
        g_state.globe.carousel_vel = (float)(next_slot - g_state.globe.active_slot) * 3.8f;
        reset_globe_for_slot_locked(next_slot, true);
        g_state.globe.carousel_pos = (float)next_slot - clampf((float)delta * 0.35f, -0.6f, 0.6f);
        g_state.pending_event_type = 1;
        g_state.pending_event_arg = g_state.selected_body;
        return;
    }
    int next = (g_state.selected_body + delta) % NUM_BODIES;
    if (next < 0) next += NUM_BODIES;
    g_state.selected_body = next;
    g_state.body_boost[next] = 1.0f;
    g_state.pending_event_type = 1;
    g_state.pending_event_arg = next;
}

static int button_idx_to_action_id(int btn_idx) {
    if (g_state.scene_mode == SCENE_MOON_SURFACE && btn_idx == 6) {
        return 16; // ⚡ 初始省电 <-> 🌕 松软高精
    }
    if (btn_idx == 9)  return 11; // 🪐 详细 <-> 🌌 返回星系
    if (btn_idx == 10) return 12; // 🌕 月球 <-> 🌌 返回星系
    if (btn_idx == 11) return 13; // 🌍 地球 <-> 🌌 返回星系
    if (btn_idx == 12) return 36; // 🗼 东京 <-> 🌌 返回星系
    return btn_idx;
}

static void enter_tokyo_night_locked() {
    if (g_state.scene_mode == SCENE_MOON_SURFACE || g_state.target_scene_mode == SCENE_MOON_SURFACE) {
        g_state.pending_moon_audio_cmd = 2; // Smoothly fade out Moon music
    }
    if (g_state.scene_mode == SCENE_EARTH_LAUNCH || g_state.target_scene_mode == SCENE_EARTH_LAUNCH) {
        g_state.launch.pending_video_cmd = 2; // Stop launch video cleanly
        g_state.launch.video_playing = false;
        g_state.launch.launch_authorized = false;
    }
    g_state.spatial_ui_expanded = false;
    g_state.focus_planet_mode = false;

    TokyoNightState& tk = g_state.tokyo;
    tk.basis_ready = false;
    tk.scale = 1.12f;
    tk.yaw = 0.0f;
    tk.pitch = 0.08f;
    tk.vel_yaw = 0.0f;
    tk.two_hand_manip = false;

    uint64_t now_ns = now_monotonic_ns();
    bool gl_live = (g_last_frame_ns > 0) && ((now_ns - g_last_frame_ns) < 250000000ULL);
    g_state.target_scene_mode = SCENE_TOKYO_NIGHT;
    if (gl_live && g_state.scene_mode != SCENE_TOKYO_NIGHT) {
        g_state.scene_switching = true;
    } else {
        g_state.scene_mode = SCENE_TOKYO_NIGHT;
        g_state.scene_switching = false;
        g_state.scene_blackout = 0.0f;
        g_state.needs_reanchor = true;
    }

    g_state.active_button_flash = 12;
    g_state.button_flash_timer = 0.55f;
    g_state.pending_event_type = 6;
    g_state.pending_event_arg = 2;
    set_banner_locked(19, "🗼东京夜景 6DoF立体沙盘 · 伸手可直接穿过摩天大楼!", 3.2f);
    LOGI("Entered SCENE_TOKYO_NIGHT (6DoF hovering stereo-3D cityscape ready)");
}

static void exit_tokyo_night_locked() {
    g_state.spatial_ui_expanded = false;
    g_state.tokyo.two_hand_manip = false;
    g_state.target_scene_mode = SCENE_SOLAR_SYSTEM;

    uint64_t now_ns = now_monotonic_ns();
    bool gl_live = (g_last_frame_ns > 0) && ((now_ns - g_last_frame_ns) < 250000000ULL);
    if (gl_live && g_state.scene_mode != SCENE_SOLAR_SYSTEM) {
        g_state.scene_switching = true;
    } else {
        g_state.scene_mode = SCENE_SOLAR_SYSTEM;
        g_state.scene_switching = false;
        g_state.scene_blackout = 0.0f;
        g_state.needs_reanchor = true;
    }

    g_state.active_button_flash = 12;
    g_state.button_flash_timer = 0.55f;
    g_state.pending_event_type = 2;
    g_state.pending_event_arg = 36;
    set_banner_locked(0, "🌌已返回太阳系全景", 2.0f);
    LOGI("Exited SCENE_TOKYO_NIGHT -> SCENE_SOLAR_SYSTEM");
}

static void build_tokyo_city_matrix(float* out_model, Vec3* out_city_up) {
    const TokyoNightState& tk = g_state.tokyo;
    float m_basis[16], m_yaw[16], m_pitch[16], m_sc[16], t0[16], t1[16];
    mat4_identity(m_basis);
    Vec3 z_front = v3_scale(tk.fwd, -1.0f); // +Z of baked Tokyo mesh faces toward viewer (Tokyo Tower in front-left!)
    m_basis[0] = tk.right.x; m_basis[4] = tk.up.x; m_basis[8]  = z_front.x; m_basis[12] = tk.pos.x;
    m_basis[1] = tk.right.y; m_basis[5] = tk.up.y; m_basis[9]  = z_front.y; m_basis[13] = tk.pos.y;
    m_basis[2] = tk.right.z; m_basis[6] = tk.up.z; m_basis[10] = z_front.z; m_basis[14] = tk.pos.z;

    mat4_rotate_x(m_pitch, tk.pitch);
    mat4_rotate_y(m_yaw, tk.yaw);
    mat4_scale(m_sc, tk.scale, tk.scale, tk.scale);

    mat4_mul(t0, m_basis, m_pitch);
    mat4_mul(t1, t0, m_yaw);
    mat4_mul(out_model, t1, m_sc);
    if (out_city_up) {
        *out_city_up = v3_norm({t1[4], t1[5], t1[6]});
    }
}

static void enter_earth_launch_locked() {
    if (g_state.scene_mode == SCENE_MOON_SURFACE || g_state.target_scene_mode == SCENE_MOON_SURFACE) {
        g_state.pending_moon_audio_cmd = 2; // Fade out Moon music cleanly
    }
    g_state.selected_body = 3;
    g_state.spatial_ui_expanded = false;
    g_state.focus_planet_mode = false;

    EarthLaunchState& ls = g_state.launch;
    ls.basis_ready = false;
    ls.yaw_offset = 0.0f;
    ls.target_yaw_offset = 0.0f;
    ls.pitch_offset = 0.0f;
    ls.checklist_mask = 0;
    ls.check_press_anim[0] = ls.check_press_anim[1] = ls.check_press_anim[2] = 0.0f;
    ls.hover_check_btn = -1;
    ls.launch_authorized = false;
    ls.header_fade = 1.0f;
    ls.pending_video_cmd = 2; // Ensure video is reset & paused until all 3 buttons are confirmed!
    ls.video_playing = false;
    ls.video_completed = false;
    ls.video_closing = false;
    ls.video_close_anim = 0.0f;
    ls.raw_video_sec = 0.0f;
    ls.sync_sec = 0.0f;
    ls.red_burst = 0.0f;
    ls.flame_glow = 0.0f;
    ls.day_exposure = 1.00f;
    ls.steam_density = 0.44f; // Pre-flight cryo-venting ground smoke & mist right upon clicking Earth!
    ls.cloud_pass = 0.0f;
    ls.space_blend = 0.0f;
    ls.earth_arc_vis = 0.0f;
    ls.gravity_turn_deg = 14.0f;
    ls.oms_blue_pulse = 0.0f;
    ls.ship_alt_m = 0.0f;
    ls.shake_amp = 0.0f;
    ls.shake_local = {0.0f, 0.0f, 0.0f};
    ls.haptic_cooldown = 0.0f;
    ls.smoke_phase = 0.0f;
    ls.debug_milestone_idx = 0;
    ls.debug_couch_view_idx = 0;
    ls.debug_pan_test = false;
    ls.debug_cam_shift = {0.0f, 0.0f, 0.0f};

    uint64_t now_ns = now_monotonic_ns();
    bool gl_live = (g_last_frame_ns > 0) && ((now_ns - g_last_frame_ns) < 250000000ULL);
    g_state.target_scene_mode = SCENE_EARTH_LAUNCH;
    if (gl_live && g_state.scene_mode != SCENE_EARTH_LAUNCH) {
        g_state.scene_switching = true;
    } else {
        g_state.scene_mode = SCENE_EARTH_LAUNCH;
        g_state.scene_switching = false;
        g_state.scene_blackout = 0.0f;
        g_state.needs_reanchor = true;
    }

    g_state.active_button_flash = 11;
    g_state.button_flash_timer = 0.55f;
    g_state.pending_event_type = 6;
    g_state.pending_event_arg = 2;
    set_banner_locked(18, "🚀地球发射座舱就绪·请按下前方3枚检查确认键!", 3.2f);
    LOGI("Entered SCENE_EARTH_LAUNCH (pre-flight checklist [0/3] armed)");
}

static void exit_earth_launch_locked() {
    g_state.spatial_ui_expanded = false;
    g_state.launch.pending_video_cmd = 2; // Stop & reset launch video
    g_state.launch.video_playing = false;
    g_state.launch.launch_authorized = false;
    g_state.launch.shake_amp = 0.0f;
    g_state.launch.shake_local = {0.0f, 0.0f, 0.0f};
    g_state.target_scene_mode = SCENE_SOLAR_SYSTEM;

    uint64_t now_ns = now_monotonic_ns();
    bool gl_live = (g_last_frame_ns > 0) && ((now_ns - g_last_frame_ns) < 250000000ULL);
    if (gl_live && g_state.scene_mode != SCENE_SOLAR_SYSTEM) {
        g_state.scene_switching = true;
    } else {
        g_state.scene_mode = SCENE_SOLAR_SYSTEM;
        g_state.scene_switching = false;
        g_state.scene_blackout = 0.0f;
        g_state.needs_reanchor = true;
    }
    g_state.active_button_flash = 11;
    g_state.button_flash_timer = 0.55f;
    g_state.pending_event_type = 2;
    g_state.pending_event_arg = 13;
    set_banner_locked(0, "🌌已返回太阳系全景", 2.0f);
    LOGI("Exited SCENE_EARTH_LAUNCH -> SCENE_SOLAR_SYSTEM");
}

static void confirm_launch_check_item_locked(int idx) {
    if (idx < 0 || idx > 2) return;
    EarthLaunchState& ls = g_state.launch;
    int bit = (1 << idx);
    ls.check_press_anim[idx] = 1.0f;
    if ((ls.checklist_mask & bit) != 0) {
        // Already confirmed: play subtle tactile tap
        g_state.pending_event_type = 3;
        g_state.pending_event_arg = idx;
        return;
    }
    ls.checklist_mask |= bit;
    int done_cnt = ((ls.checklist_mask & 1) ? 1 : 0) +
                   ((ls.checklist_mask & 2) ? 1 : 0) +
                   ((ls.checklist_mask & 4) ? 1 : 0);
    if (done_cnt >= 3 && !ls.launch_authorized) {
        ls.launch_authorized = true;
        ls.pending_video_cmd = 1; // ALL 3 CHECKS CONFIRMED -> START REAL-TIME RIGHT-GLASS VIDEO!
        ls.sync_sec = 0.0f;
        ls.raw_video_sec = 0.0f;
        g_state.pending_event_type = 6;
        g_state.pending_event_arg = 4;
        set_banner_locked(18, "✔ 3项检查全部确认！右侧玻璃实时发射视频启动·同步点火!", 3.2f);
        LOGI("[EarthLaunch] Checklist [3/3] ALL GO -> Triggered real-time launch video & synchronized sequence!");
    } else {
        g_state.pending_event_type = 6;
        g_state.pending_event_arg = done_cnt;
        LOGI("[EarthLaunch] Confirmed pre-flight check item %d (%d/3)", idx + 1, done_cnt);
    }
}

// Evaluates 10Hz-accurate video telemetry + authored 0..103.03s launch phases locked to launch_video.mp4!
static void evaluate_earth_launch_choreography_locked(float dt) {
    EarthLaunchState& ls = g_state.launch;
    if (ls.debug_pan_test) {
        // Smooth continuous ±75 deg yaw + ±16 deg pitch head-pan benchmark (`测试移动视角流畅度`)
        ls.yaw_offset   = 1.31f * sinf(g_state.real_time * 1.85f);
        ls.pitch_offset = 0.28f * sinf(g_state.real_time * 1.15f);
        ls.target_yaw_offset = ls.yaw_offset;
    } else {
        ls.yaw_offset += (ls.target_yaw_offset - ls.yaw_offset) * fminf(1.0f, dt * 8.0f);
    }
    for (int k = 0; k < 3; ++k) {
        ls.check_press_anim[k] = fmaxf(0.0f, ls.check_press_anim[k] - dt * 4.5f);
    }
    if (ls.haptic_cooldown > 0.0f) ls.haptic_cooldown -= dt;

    if (!ls.launch_authorized) {
        ls.header_fade = 1.0f;
        ls.sync_sec = 0.0f;
        ls.video_closing = false;
        ls.video_close_anim = 0.0f;
        ls.red_burst = 0.0f;
        ls.flame_glow = 0.0f;
        ls.day_exposure = 1.00f;
        ls.steam_density = 0.44f; // Persistent pre-flight launch-base cryo smoke masking modeling seams!
        ls.smoke_phase += dt * 1.0f;
        ls.cloud_pass = 0.0f;
        ls.space_blend = 0.0f;
        ls.earth_arc_vis = 0.0f;
        ls.gravity_turn_deg = 14.0f;
        ls.oms_blue_pulse = 0.0f;
        ls.ship_alt_m = 0.0f;
        ls.shake_amp = 0.0f;
        ls.shake_local = {0.0f, 0.0f, 0.0f};
        return;
    }

    // Smoothly track MediaPlayer's real-time playback clock at 72Hz (zero 30fps judder!)
    if (ls.video_completed) {
        ls.sync_sec = kLaunchVideoDurationSec;
    } else if (ls.video_playing) {
        float diff = ls.raw_video_sec - ls.sync_sec;
        if (fabsf(diff) > 0.22f) {
            ls.sync_sec = ls.raw_video_sec;
        } else {
            ls.sync_sec = clampf(ls.sync_sec + dt + diff * fminf(1.0f, dt * 8.0f), 0.0f, kLaunchVideoDurationSec);
        }
    } else if (ls.raw_video_sec > 0.01f) {
        ls.sync_sec = ls.raw_video_sec;
    }

    float t = clampf(ls.sync_sec, 0.0f, kLaunchVideoDurationSec);
    if (t > 2.4f) {
        ls.header_fade = fmaxf(0.0f, ls.header_fade - dt * 1.4f);
    } else {
        ls.header_fade = 1.0f;
    }

    // Automatic Sci-Fi Cross-Flash Video Shutdown (`视频结束后自动关闭·全息十字星芒闪烁消失`)!
    if (ls.video_completed || t >= kLaunchVideoDurationSec - 0.08f) {
        if (!ls.video_closing) {
            ls.video_closing = true;
            if (g_state.pending_event_type == 0) {
                g_state.pending_event_type = 3; // Subtle crisp sci-fi HUD power-down tick
                g_state.pending_event_arg = 2;
            }
            LOGI("[EarthLaunchVideo] Video finished -> auto-closing HUD with sci-fi cross-flash!");
        }
    } else if (t < kLaunchVideoDurationSec - 0.65f && !ls.video_completed) {
        ls.video_closing = false;
        ls.video_close_anim = 0.0f;
    }
    if (ls.video_closing && ls.video_close_anim < 1.0f) {
        ls.video_close_anim = fminf(1.0f, ls.video_close_anim + dt * (1.0f / 1.35f));
    }

    // 1. Sample 10Hz measured telemetry from earth_launch_telemetry.h
    float fidx = clampf(t * 10.0f, 0.0f, (float)(kLaunchTelemetryCount - 1));
    int i0 = (int)floorf(fidx);
    int i1 = (i0 + 1 < kLaunchTelemetryCount) ? (i0 + 1) : i0;
    float frac = fidx - (float)i0;
    auto lerp_tele = [&](int col) -> float {
        float a = (float)kLaunchTelemetry10Hz[i0][col] * (1.0f / 255.0f);
        float b = (float)kLaunchTelemetry10Hz[i1][col] * (1.0f / 255.0f);
        return a + (b - a) * frac;
    };
    float tele_lum  = lerp_tele(0);
    float tele_red  = lerp_tele(1);
    float tele_mot  = lerp_tele(2);
    float tele_bass = lerp_tele(3);
    (void)tele_lum; (void)tele_mot;

    // 2. 5-Stage Launch Scenery, Clear Daylight, Jet-Exhaust Mist & Cloud-Layer Sync:
    //   - Stage 1 (0.0..13.1s): Crystal-clear sunlit spaceport, 0% pad mist, vibrant azure sky + Earth & greenery!
    //   - Stage 2 (13.2..53.5s): Rocket thrusters jet (`飞船喷气`) -> billowing exhaust mist (`把周围变得云雾缭绕`)!
    //   - Stage 3 (55.8..64.5s): Climbing above exhaust plume -> clear vibrant azure sky (`飞高点了再出现蔚蓝的天空`)!
    //   - Stage 4 (65.0..71.8s): Plunging through high-altitude dense cloud-fog layer [2.20..4.90 km] (`然后再穿越云层`)!
    ls.day_exposure = 1.00f;

    float pre_cryo = 0.44f;
    float jet_ign  = smoothstepf(13.0f, 15.8f, t) * (1.0f - 0.08f * smoothstepf(24.0f, 35.0f, t));
    float jet_lift = smoothstepf(39.2f, 42.6f, t);
    float jet_env  = clampf(fmaxf(pre_cryo, jet_ign * 0.92f + jet_lift * 1.00f), 0.0f, 1.00f);
    // Thick billowing rocket smoke masks ground/base all through initial liftoff, clearing above ~220m (55.2..59.2s) into azure sky!
    ls.steam_density = jet_env * (1.0f - smoothstepf(55.2f, 59.2f, t));
    ls.smoke_phase  += dt * (1.0f + 2.4f * smoothstepf(0.50f, 0.94f, ls.steam_density));

    // Synchronized Crimson-Red Acceleration Burst Envelope (smooth low-frequency rocket plume breath — ZERO 13Hz strobe flicker!):
    float strobe_fast = 0.90f + 0.10f * sinf(t * 7.5f) * cosf(t * 4.3f);
    float red_p1 = smoothstepf(13.3f, 14.2f, t) * (1.0f - smoothstepf(16.2f, 17.1f, t)) * 0.58f;
    float red_p2 = smoothstepf(35.5f, 36.0f, t) * (1.0f - smoothstepf(36.3f, 37.0f, t)) * 0.42f;
    float red_p3 = smoothstepf(41.4f, 43.2f, t) * (1.0f - smoothstepf(50.8f, 52.0f, t)) * 0.88f;
    float red_p4 = smoothstepf(54.8f, 55.8f, t) * (1.0f - smoothstepf(58.4f, 59.4f, t)) * 1.00f;
    float red_p5 = smoothstepf(88.5f, 89.0f, t) * (1.0f - smoothstepf(89.9f, 90.6f, t)) * 0.45f;
    float authored_red = fmaxf(fmaxf(red_p1, red_p2), fmaxf(fmaxf(red_p3, red_p4), red_p5));
    ls.red_burst = clampf((authored_red * 0.62f + tele_red * 0.68f) * strobe_fast, 0.0f, 1.0f);

    // Warm Golden-Orange Tail-Plume Glow (strong during lower-atmosphere liftoff 41.2..59.5s & vernier 13.5..17s;
    // attenuates cleanly above 60.5s so daytime 3D cumulus clouds shine snow-white against vibrant sapphire sky!)
    float burn_lift = smoothstepf(41.2f, 44.5f, t) * (1.0f - 0.86f * smoothstepf(58.8f, 62.2f, t))
                    * (1.0f - smoothstepf(81.5f, 85.0f, t));
    ls.flame_glow = clampf(fmaxf(red_p1 * 0.9f, burn_lift * (0.58f + 0.35f * tele_red)), 0.0f, 1.0f);

    // Continuous C1 Spacecraft Vertical Ascent Curve from t = 0.0s to 103.03s (NEVER frozen!):
    //   - t in [0.0, 13.5]s:  Hydraulic launch platform lift (0m -> 6.05m) + drifting 3D clouds & cryo-steam
    //   - t in [13.5, 41.5]s: Primary ignition & heavy slow climb past Control Tower decks (6.05m -> 29.3m)
    //   - t in [41.5, 58.0]s: Main booster eruption, clearing 65m tower spires at ~51.5s -> 255.7m
    //   - t in [58.0, 72.0]s: Climb into & breakthrough of 3D Cumulus Cloud Sea [1.75..4.65 km] -> 5,355m
    //   - t in [72.0, 103.0]s: Continuous Upper Troposphere -> Stratosphere -> Mesosphere -> 165 km LEO!
    if (t <= 13.5f) {
        ls.ship_alt_m = 0.34f * t + 0.0080f * t * t;
    } else if (t <= 41.5f) {
        float u1 = t - 13.5f;
        ls.ship_alt_m = 6.048f + 0.556f * u1 + 0.0098f * u1 * u1;
    } else if (t <= 58.0f) {
        float u2 = t - 41.5f;
        ls.ship_alt_m = 29.299f + 1.105f * u2 + 0.00052f * powf(u2, 4.6f);
    } else if (t <= 72.0f) {
        float u3 = t - 58.0f;
        ls.ship_alt_m = 255.9f + 59.1f * u3 + 21.8f * u3 * u3;
    } else {
        float u4 = t - 72.0f;
        ls.ship_alt_m = 5356.0f + 669.5f * u4 + 144.0f * u4 * u4;
    }

    // Two-stage Horizon-Locked Orbital Gravity Turn:
    //   - 0.0..50.0s:  +14.0 deg reclined pad orientation (upper halves of 5 white-grey towers + surrounding Earth/greenery + azure sky!)
    //   - 50.0..72.5s: Pitches smoothly from +14.0 deg to -3.2 deg so upon breaking above the 4.90 km cloud-fog layer,
    //                  the vast sunlit cloud-fog sea spans the lower 35% of the windshield above the dashboard!
    //   - 72.5..94.0s: Settles gently from -3.2 deg to -4.8 deg along the EXACT same horizon arc where the 4K Earth emerges!
    ls.gravity_turn_deg = 14.0f - 17.2f * smoothstepf(50.0f, 72.5f, t) - 1.6f * smoothstepf(72.5f, 94.0f, t);

    // High-altitude Cloud-Fog Immersion Envelope (peaks inside 2.20..4.90 km slab)
    ls.cloud_pass = smoothstepf(64.8f, 67.2f, t) * (1.0f - smoothstepf(69.8f, 72.4f, t));

    // Gradual 25-second Atmosphere-to-Space Transition (70.5s Royal Sapphire -> 83s Twilight Indigo -> 95.5s #000000 Space!)
    ls.space_blend = smoothstepf(70.5f, 95.5f, t);

    // Seamless 8.5-second Curved 4K Asian Earth Emergence right as clouds part above 5 km (ZERO whiteout blanket!)
    ls.earth_arc_vis = smoothstepf(68.0f, 76.5f, t);

    // OMS Attitude Thruster White-Cyan Pulse right before MECO (t = 97.6..98.5s)
    ls.oms_blue_pulse = smoothstepf(97.5f, 98.0f, t) * (1.0f - smoothstepf(98.2f, 98.8f, t));

    // Synchronized Comfortable Airframe Micro-Shake Envelope (< 3.5mm amplitude, 0.0 in orbital coast >98.5s!):
    float shk = 0.0f;
    if (t < 4.8f) {
        shk = 0.06f * tele_bass; // Deep pre-ignition chamber hum
    } else if (t < 13.3f) {
        // Silo door mechanical release jolts at 5.2s & 11.2s
        shk = 0.05f + 0.22f * expf(-powf((t - 5.2f) * 3.5f, 2.0f))
                    + 0.20f * expf(-powf((t - 11.2f) * 3.5f, 2.0f));
    } else if (t < 21.2f) {
        // First booster ignition & steam trench roar (13.5..21s)
        shk = 0.24f + 0.22f * tele_bass;
    } else if (t < 30.0f) {
        shk = 0.10f + 0.08f * tele_bass; // Steady pre-liftoff idle vent
    } else if (t < 41.4f) {
        // Umbilical clamp release transient at 34.2s + engine spool-up (37..41.4s)
        float clamp_jolt = 0.42f * expf(-powf((t - 34.2f) * 4.5f, 2.0f));
        float spool = 0.12f + 0.24f * smoothstepf(37.0f, 41.4f, t);
        shk = fmaxf(clamp_jolt, spool);
    } else if (t < 59.0f) {
        // Peak Main Engine Liftoff & Max-G Acceleration Roar (41.5..59.0s)
        shk = 0.52f + 0.36f * tele_bass + 0.12f * ls.red_burst;
    } else if (t < 73.0f) {
        // Supersonic Max-Q & Cloud-Deck Ascent (59..73s)
        shk = 0.28f + 0.16f * tele_bass + 0.10f * ls.cloud_pass;
    } else if (t < 83.8f) {
        // Upper-atmosphere vacuum burn (73..83.8s)
        shk = 0.16f + 0.10f * tele_bass;
    } else if (t < 88.4f) {
        shk = 0.05f; // Mission control calm tracking cut
    } else if (t < 91.0f) {
        // Booster / Armor Separation Pyrotechnic Jolt (88.5..90.8s)!
        shk = 0.14f + 0.52f * expf(-powf((t - 89.2f) * 3.2f, 2.0f));
    } else if (t < 98.5f) {
        // Post-separation coast + tiny OMS pulse at 98.0s
        shk = 0.04f * (1.0f - smoothstepf(91.0f, 96.0f, t)) + 0.16f * ls.oms_blue_pulse;
    } else {
        // Weightless Orbital Insertion (98.5..103.03s+) -> 100% serene zero-G stillness!
        shk = 0.0f;
    }
    ls.shake_amp = clampf(shk, 0.0f, 1.0f);

    // Multi-harmonic high-frequency airframe micro-vibration (max 3.4mm -> crisp tactile feel, zero nausea!)
    float a_mm = ls.shake_amp * 0.0034f;
    ls.shake_local = {
        a_mm * (0.62f * sinf(t * 113.0f) + 0.38f * cosf(t * 179.0f)),
        a_mm * (0.68f * cosf(t * 137.0f) + 0.32f * sinf(t * 211.0f)),
        a_mm * 0.45f * sinf(t * 97.0f)
    };

    // Synchronized Phone Haptic Pulses during strong thrust / clamp / separation events
    if (ls.video_playing && !ls.video_completed && ls.shake_amp > 0.26f && ls.haptic_cooldown <= 0.0f &&
        g_state.pending_event_type == 0) {
        ls.haptic_cooldown = (ls.shake_amp > 0.55f) ? 0.14f : 0.24f;
        g_state.pending_event_type = 8; // Tactile rumble only (zero synthetic beep over video audio!)
        g_state.pending_event_arg = 100 + (int)clampf(ls.shake_amp * 115.0f, 10.0f, 118.0f);
    }
}

// Builds Cockpit-Local -> World transform (places pilot eyes at (0, +0.07, +0.16) reclined looking upward!)
static void build_earth_launch_cockpit_matrix(float* out_m, float* out_rot_no_shake) {
    const EarthLaunchState& ls = g_state.launch;
    float m_basis[16], m_yaw[16], m_pitch_usr[16], m_pitch_cockpit[16], m_shift[16];
    float t0[16], t1[16], t2[16];
    mat4_identity(m_basis);
    Vec3 z_back = v3_scale(ls.fwd, -1.0f);
    m_basis[0] = ls.right.x; m_basis[4] = ls.up.x; m_basis[8]  = z_back.x; m_basis[12] = ls.eye_origin.x;
    m_basis[1] = ls.right.y; m_basis[5] = ls.up.y; m_basis[9]  = z_back.y; m_basis[13] = ls.eye_origin.y;
    m_basis[2] = ls.right.z; m_basis[6] = ls.up.z; m_basis[10] = z_back.z; m_basis[14] = ls.eye_origin.z;

    mat4_rotate_y(m_yaw, ls.yaw_offset);
    mat4_rotate_x(m_pitch_usr, ls.pitch_offset);
    mat4_rotate_x(m_pitch_cockpit, 7.5f * 3.14159265f / 180.0f);

    mat4_mul(t0, m_basis, m_yaw);
    mat4_mul(t1, t0, m_pitch_usr);
    mat4_mul(t2, t1, m_pitch_cockpit);
    if (out_rot_no_shake) {
        memcpy(out_rot_no_shake, t2, 16 * sizeof(float));
        out_rot_no_shake[12] = out_rot_no_shake[13] = out_rot_no_shake[14] = 0.0f;
        out_rot_no_shake[15] = 1.0f;
    }

    mat4_translate(m_shift,
                   -0.00f - ls.debug_cam_shift.x + ls.shake_local.x,
                   -0.07f - ls.debug_cam_shift.y + ls.shake_local.y,
                   -0.16f - ls.debug_cam_shift.z + ls.shake_local.z);
    mat4_mul(out_m, t2, m_shift);
}

static Vec3 get_launch_check_btn_world_pos(int idx, const float* m_cockpit) {
    static const float kBtnLocal[3][3] = {
        {-0.156f, -0.050f, -0.352f}, // 0: 通信状态清晰
        { 0.000f, -0.046f, -0.364f}, // 1: 航天服气密正常
        { 0.156f, -0.050f, -0.352f}  // 2: 发射准备到位
    };
    float push_z = -0.012f * g_state.launch.check_press_anim[idx];
    Vec3 lp = {kBtnLocal[idx][0], kBtnLocal[idx][1], kBtnLocal[idx][2] + push_z};
    return mat4_transform_point(m_cockpit, lp);
}

static void enter_lunar_surface_locked() {
    bool entering_fresh = (g_state.target_scene_mode != SCENE_MOON_SURFACE ||
                           g_state.scene_mode != SCENE_MOON_SURFACE);
    g_state.selected_body = 10;
    g_state.spatial_ui_expanded = false; // Auto-hide UI for 100% pure Lunar Surface immersion
    g_state.post_switch_body = -1;
    g_state.lunar_basis_ready = false;
    g_state.lunar_yaw_offset = 0.0f;
    g_state.lunar_earth_spin = 0.30f;    // Sunlit East Asia/Pacific + glowing night-crescent cities

    if (entering_fresh) {
        g_state.moon_visit_seq++;        // Strictly monotonic token -> guaranteed single-play fade-in music!
        g_state.pending_moon_audio_cmd = 1;
    }

    uint64_t now_ns = now_monotonic_ns();
    bool gl_live = (g_last_frame_ns > 0) && ((now_ns - g_last_frame_ns) < 250000000ULL);
    g_state.target_scene_mode = SCENE_MOON_SURFACE;
    if (gl_live && g_state.scene_mode != SCENE_MOON_SURFACE) {
        g_state.scene_switching = true;
    } else {
        g_state.scene_mode = SCENE_MOON_SURFACE;
        g_state.scene_switching = false;
        g_state.scene_blackout = 0.0f;
        g_state.needs_reanchor = true;
    }

    g_state.active_button_flash = 10;
    g_state.button_flash_timer = 0.55f;
    g_state.pending_event_type = 8;      // Gentle haptic only — zero synthetic beep over music intro!
    g_state.pending_event_arg = 12;
    set_banner_locked(14, "🌕亲临真实月球表面", 3.0f);
    LOGI("Entered SCENE_MOON_SURFACE (visit_seq=%d, fresh=%d, gl_live=%d)",
         g_state.moon_visit_seq, entering_fresh ? 1 : 0, gl_live ? 1 : 0);
}

static void exit_lunar_surface_locked(int post_body) {
    g_state.spatial_ui_expanded = false;
    g_state.target_scene_mode = SCENE_SOLAR_SYSTEM;
    g_state.post_switch_body = post_body;
    g_state.pending_moon_audio_cmd = 2;  // Smoothly fade out Moon music

    uint64_t now_ns = now_monotonic_ns();
    bool gl_live = (g_last_frame_ns > 0) && ((now_ns - g_last_frame_ns) < 250000000ULL);
    if (gl_live && g_state.scene_mode != SCENE_SOLAR_SYSTEM) {
        g_state.scene_switching = true;
    } else {
        g_state.scene_mode = SCENE_SOLAR_SYSTEM;
        g_state.scene_switching = false;
        g_state.scene_blackout = 0.0f;
        g_state.needs_reanchor = true;
        if (post_body >= 0) {
            g_state.selected_body = post_body;
            g_state.post_switch_body = -1;
        }
    }

    g_state.active_button_flash = 10;
    g_state.button_flash_timer = 0.55f;
    g_state.pending_event_type = 2;
    g_state.pending_event_arg = 12;
    if (post_body < 0) {
        set_banner_locked(0, "🌌已返回太阳系", 2.0f);
    }
    LOGI("Exited SCENE_MOON_SURFACE -> SCENE_SOLAR_SYSTEM (post_body=%d, gl_live=%d)",
         post_body, gl_live ? 1 : 0);
}

static void trigger_action_locked(int action_id) {
    if (action_id >= 0 && action_id <= 8) {
        g_state.active_button_flash = action_id;
        g_state.button_flash_timer = 0.45f;
    } else if (action_id == 11 || action_id == 20 || action_id == 21) {
        g_state.active_button_flash = 9;
        g_state.button_flash_timer = 0.55f;
    } else if (action_id == 12 || action_id == 14 || action_id == 15) {
        g_state.active_button_flash = 10;
        g_state.button_flash_timer = 0.55f;
    } else if (action_id == 13 || action_id == 25 || action_id == 30) {
        g_state.active_button_flash = 11;
        g_state.button_flash_timer = 0.55f;
    } else if (action_id == 36 || action_id == 37 || action_id == 38) {
        g_state.active_button_flash = 12;
        g_state.button_flash_timer = 0.55f;
    }
    g_state.pending_event_type = 2;
    g_state.pending_event_arg = action_id;

    // If user taps a Solar System action button (0..4, excluding removed action 1) while in another scene, return first
    if (action_id >= 0 && action_id <= 4 && action_id != 1) {
        if (g_state.scene_mode == SCENE_MOON_SURFACE || g_state.target_scene_mode == SCENE_MOON_SURFACE) {
            exit_lunar_surface_locked(-1);
        } else if (g_state.scene_mode == SCENE_GLOBE_DETAIL || g_state.target_scene_mode == SCENE_GLOBE_DETAIL) {
            exit_globe_detail_locked();
        } else if (g_state.scene_mode == SCENE_EARTH_LAUNCH || g_state.target_scene_mode == SCENE_EARTH_LAUNCH) {
            exit_earth_launch_locked();
        } else if (g_state.scene_mode == SCENE_TOKYO_NIGHT || g_state.target_scene_mode == SCENE_TOKYO_NIGHT) {
            exit_tokyo_night_locked();
        }
    }

    switch (action_id) {
        case 0: // 收拢/展开
            g_state.gathered = !g_state.gathered;
            g_state.gather_lock_timer = 2.0f;
            for (int h = 0; h < 2; ++h) {
                g_state.hands[h].fist_hold = 0.0f;
                g_state.hands[h].open_palm_hold = 0.0f;
                g_state.hands[h].fist_recent_timer = 0.0f;
                g_state.hands[h].fist_rearm_needed = true;
            }
            set_banner_locked(g_state.gathered ? 5 : 6,
                              g_state.gathered ? "引力坍缩收拢" : "展开完整星系", 1.8f);
            break;
        case 1: // 已取消太阳耀斑特效
            g_state.flare_progress = -1.0f;
            g_state.flare_hit_mask = 0;
            g_state.pending_event_type = 0;
            break;
        case 2: // 九星连珠
            g_state.aligned = !g_state.aligned;
            set_banner_locked(7, g_state.aligned ? "九星连珠开启" : "九星连珠解除", 2.0f);
            break;
        case 3: // 行星特写
            g_state.focus_planet_mode = !g_state.focus_planet_mode;
            set_banner_locked(10, g_state.focus_planet_mode ? "行星环绕特写" : "返回全景视野", 2.0f);
            break;
        case 4: // 流星风暴
            spawn_meteor_shower_locked();
            g_state.pending_event_type = 5;
            g_state.pending_event_arg = 1;
            set_banner_locked(9, "召唤引力流星风暴!", 2.0f);
            break;
        case 5: // 暂停/继续
            g_state.paused = !g_state.paused;
            set_banner_locked(11, g_state.paused ? "宇宙时间暂停" : "宇宙时间继续", 1.6f);
            break;
        case 6: // 变速巡航
            g_state.paused = false;
            if (g_state.speed_mult < 0.9f) g_state.speed_mult = 1.0f;
            else if (g_state.speed_mult < 1.8f) g_state.speed_mult = 2.5f;
            else if (g_state.speed_mult < 4.0f) g_state.speed_mult = 5.5f;
            else g_state.speed_mult = 0.35f;
            set_banner_locked(11, "切换公转速率", 1.6f);
            break;
        case 7: // 重置眼前 (支持坐姿/躺姿任意朝向归中，同时将顶部固定三角重置到当前视野正上方!)
            g_state.needs_reanchor = true;
            g_state.hud_needs_reanchor = true;
            g_state.focus_planet_mode = false;
            if (g_state.scene_mode == SCENE_GLOBE_DETAIL) {
                reset_globe_for_slot_locked(g_state.globe.active_slot, false);
            } else if (g_state.scene_mode == SCENE_EARTH_LAUNCH) {
                g_state.launch.basis_ready = false;
                g_state.launch.yaw_offset = 0.0f;
                g_state.launch.target_yaw_offset = 0.0f;
                g_state.launch.pitch_offset = 0.0f;
                g_state.launch.debug_couch_view_idx = 0;
                g_state.launch.debug_pan_test = false;
                g_state.launch.debug_cam_shift = {0.0f, 0.0f, 0.0f};
            } else if (g_state.scene_mode == SCENE_TOKYO_NIGHT) {
                g_state.tokyo.basis_ready = false;
                g_state.tokyo.scale = 1.12f;
                g_state.tokyo.yaw = 0.0f;
                g_state.tokyo.pitch = 0.08f;
                g_state.tokyo.vel_yaw = 0.0f;
            }
            set_banner_locked(12,
                g_state.scene_mode == SCENE_MOON_SURFACE ? "月表视野已归中"
                    : (g_state.scene_mode == SCENE_GLOBE_DETAIL ? "星球仪已归中眼前"
                    : (g_state.scene_mode == SCENE_EARTH_LAUNCH ? "驾驶舱姿态已归中"
                    : (g_state.scene_mode == SCENE_TOKYO_NIGHT ? "东京立体沙盘已归中眼前" : "太阳系归中眼前"))),
                1.8f);
            break;
        case 8: // 返回 AR 空间
            g_state.scene_mode = SCENE_SOLAR_SYSTEM;
            g_state.target_scene_mode = SCENE_SOLAR_SYSTEM;
            g_state.scene_switching = false;
            g_state.scene_blackout = 0.0f;
            g_state.spatial_ui_expanded = false;
            g_state.ui_open_blend = 0.0f;
            g_state.focus_planet_mode = false;
            g_state.focus_blend = 0.0f;
            g_state.pending_moon_audio_cmd = 2;
            g_state.launch.pending_video_cmd = 2;
            g_state.pending_event_type = 4;
            g_state.pending_event_arg = 1;
            break;
        case 9: // 视角Z翻转
            g_state.z_sign = -g_state.z_sign;
            g_state.needs_reanchor = true;
            g_state.hud_needs_reanchor = true;
            break;
        case 10: // 小三角展开 / 隐藏沉浸式 3D UI
            g_state.spatial_ui_expanded = !g_state.spatial_ui_expanded;
            g_state.toggle_flash_timer = 0.42f;
            g_state.last_gesture_label = g_state.spatial_ui_expanded ? "展开操作UI" : "隐藏UI纯享沉浸";
            break;
        case 11: // 🪐 详细 <-> 🌌 返回星系
            if (g_state.target_scene_mode == SCENE_GLOBE_DETAIL) {
                exit_globe_detail_locked();
            } else {
                enter_globe_detail_locked(false);
            }
            break;
        case 12: // 🌕 月球 <-> 🌌 返回太阳系
            if (g_state.target_scene_mode == SCENE_MOON_SURFACE) {
                exit_lunar_surface_locked(-1);
            } else {
                if (g_state.scene_mode == SCENE_EARTH_LAUNCH) g_state.launch.pending_video_cmd = 2;
                enter_lunar_surface_locked();
            }
            break;
        case 13: // 🚀 地球发射 <-> 🌌 返回太阳系
            if (g_state.target_scene_mode == SCENE_EARTH_LAUNCH) {
                exit_earth_launch_locked();
            } else {
                enter_earth_launch_locked();
            }
            break;
        case 14: // 明确进入月球表面
            enter_lunar_surface_locked();
            break;
        case 15: // 明确从月球返回太阳系
            exit_lunar_surface_locked(-1);
            break;
        case 16: // 切换月表画质版本：🌕 松软高精月表(0) <-> ⚡ 初始省电月表(1)
            g_state.lunar_render_mode = (g_state.lunar_render_mode == 1) ? 0 : 1;
            g_state.active_button_flash = 6;
            g_state.button_flash_timer = 0.55f;
            if (g_state.target_scene_mode != SCENE_MOON_SURFACE) {
                enter_lunar_surface_locked();
            }
            set_banner_locked((g_state.lunar_render_mode == 1) ? 16 : 15,
                              (g_state.lunar_render_mode == 1) ? "⚡已切换初始省电月表" : "🌕已切换松软高精月表",
                              2.4f);
            break;
        case 17: // 明确开启外部导入的 3DGS 场景
            g_state.lunar_render_mode = 2;
            if (g_state.target_scene_mode != SCENE_MOON_SURFACE) {
                enter_lunar_surface_locked();
            } else {
                set_banner_locked(16, "✨已加载外部3DGS场景", 2.6f);
            }
            break;
        case 18: // 翻转 3DGS 坐标系上下朝向
            g_state.splat_flip_y = !g_state.splat_flip_y;
            set_banner_locked(16, g_state.splat_flip_y ? "🔄3DGS朝向:标准OpenCV" : "🔄3DGS朝向:OpenGL正向", 2.0f);
            break;
        case 19: { // 循环切换 3DGS 空间比例预设
            static const float kSplatScales[6] = {0.5f, 1.0f, 1.8f, 3.2f, 5.5f, 0.25f};
            g_state.splat_scale_idx = (g_state.splat_scale_idx + 1) % 6;
            g_state.splat_user_scale = kSplatScales[g_state.splat_scale_idx];
            set_banner_locked(16, "🔍已切换3DGS空间比例", 1.8f);
            break;
        }
        case 20: // 明确进入【🪐 详细】模式（开始滑动选星 -> 1秒后自动变大）
            enter_globe_detail_locked(false);
            break;
        case 21: // 明确退出【🪐 详细】模式返回太阳系
            exit_globe_detail_locked();
            break;
        case 22: // 向右切一颗星（模拟手势左滑选星，验证1秒停顿后自动变大）
            if (g_state.target_scene_mode != SCENE_GLOBE_DETAIL) enter_globe_detail_locked(false);
            select_body_delta_locked(1);
            break;
        case 23: // 向左切一颗星
            if (g_state.target_scene_mode != SCENE_GLOBE_DETAIL) enter_globe_detail_locked(false);
            select_body_delta_locked(-1);
            break;
        case 24: // 模拟拨转地球仪冲量（任意3D轴自由旋转 + 阻尼惯性）
            if (g_state.scene_mode == SCENE_GLOBE_DETAIL) {
                g_state.globe.globe_ang_vel = {-0.32f, 1.65f, 0.18f};
                g_state.globe.touch_glow = 1.0f;
            }
            break;
        case 25: // 明确进入【🚀 地球发射座舱】模式（初始起飞前检查 [0/3] 待命）
            enter_earth_launch_locked();
            break;
        case 26: // 依次按下下一枚起飞前检查确认键（0->1->2；满3项即刻播放右侧玻璃视频并同步起飞！）
            if (g_state.scene_mode != SCENE_EARTH_LAUNCH && g_state.target_scene_mode != SCENE_EARTH_LAUNCH) {
                enter_earth_launch_locked();
            } else {
                if (g_state.scene_switching && g_state.target_scene_mode == SCENE_EARTH_LAUNCH) {
                    g_state.scene_mode = SCENE_EARTH_LAUNCH;
                    g_state.scene_switching = false;
                    g_state.needs_reanchor = true;
                }
                g_state.scene_blackout = 0.0f;
                for (int k = 0; k < 3; ++k) {
                    if ((g_state.launch.checklist_mask & (1 << k)) == 0) {
                        confirm_launch_check_item_locked(k);
                        break;
                    }
                }
            }
            break;
        case 27: // 驾驶舱内切换注视朝向：正前上方控制塔(0°) <-> 右偏(54°)检视贴合右侧玻璃窗的 16:9 完整实时视频
            if (g_state.scene_mode == SCENE_EARTH_LAUNCH) {
                g_state.launch.target_yaw_offset =
                    (fabsf(g_state.launch.target_yaw_offset) < 0.12f) ? (54.0f * 3.14159265f / 180.0f) : 0.0f;
            }
            break;
        case 33: // 驾驶舱内切换左侧舷窗俯瞰朝向：正前(0°) <-> 左偏(-46°)检视中南半岛与华南沿海绿化版图
            if (g_state.scene_mode == SCENE_EARTH_LAUNCH) {
                g_state.launch.target_yaw_offset =
                    (g_state.launch.target_yaw_offset > -0.12f) ? (-46.0f * 3.14159265f / 180.0f) : 0.0f;
            }
            break;
        case 28: { // 测试/验收：跳转实时发射视频关键同步时刻 (25s慢速爬塔 / 49s红光点火 / 62.5s仰望3D积云 / 67.5s穿云峡谷 / 73.5s云海之上深蓝平流层 / 83.5s平滑过渡浮现地球 / 91.5s星辰渐现 / 102.2s即将结束触发十字闪烁!)
            if (g_state.scene_switching && g_state.target_scene_mode == SCENE_EARTH_LAUNCH) {
                g_state.scene_mode = SCENE_EARTH_LAUNCH;
                g_state.scene_switching = false;
                g_state.needs_reanchor = true;
            }
            if (g_state.scene_mode == SCENE_EARTH_LAUNCH) {
                g_state.scene_blackout = 0.0f;
                if (!g_state.launch.launch_authorized) {
                    g_state.launch.checklist_mask = 0x7;
                    g_state.launch.launch_authorized = true;
                }
                static const int kMilestoneDecisec[8] = {250, 490, 625, 675, 735, 835, 915, 1022};
                int step = g_state.launch.debug_milestone_idx % 8;
                g_state.launch.debug_milestone_idx = (step + 1) % 8;
                int ds = kMilestoneDecisec[step];
                g_state.launch.pending_video_cmd = 1000 + ds;
                g_state.launch.raw_video_sec = (float)ds * 0.1f;
                g_state.launch.sync_sec = (float)ds * 0.1f;
                g_state.launch.video_completed = false;
                g_state.launch.video_closing = false;
                g_state.launch.video_close_anim = 0.0f;
                g_state.launch.header_fade = 0.0f;
            }
            break;
        }
        case 30: // 明确退出【🚀 地球发射座舱】返回太阳系
            exit_earth_launch_locked();
            break;
        case 31: { // 测试/验收：驾驶舱内切换低头俯视角度 (0°正常仰望 -> 低头54°脚踏与大腿垫 -> 垂直低头76°座椅底部与安全带锁扣)
            if (g_state.scene_mode == SCENE_EARTH_LAUNCH) {
                float p = g_state.launch.pitch_offset;
                if (p < 0.45f) {
                    g_state.launch.pitch_offset = 54.0f * 3.14159265f / 180.0f;
                } else if (p < 1.15f) {
                    g_state.launch.pitch_offset = 76.0f * 3.14159265f / 180.0f;
                } else {
                    g_state.launch.pitch_offset = 0.0f;
                }
            }
            break;
        }
        case 32: { // 测试/验收：立即触发视频结束后的全息十字星芒闪烁关闭动画 (十字闪烁 -> 自动消失)
            if (g_state.scene_mode == SCENE_EARTH_LAUNCH) {
                g_state.launch.checklist_mask = 0x7;
                g_state.launch.launch_authorized = true;
                g_state.launch.header_fade = 0.0f;
                g_state.launch.raw_video_sec = kLaunchVideoDurationSec;
                g_state.launch.sync_sec = kLaunchVideoDurationSec;
                g_state.launch.video_completed = true;
                g_state.launch.video_closing = true;
                g_state.launch.video_close_anim = 0.18f; // Enters peak cross-starburst flash ~0.35s later!
            }
            break;
        }
        case 34: { // 测试/验收：44.3° 半躺式宇航员发射躺椅多角度无死角检视 (0:胸腹俯视5点安全带与旋钮锁扣 -> 1:右后越肩检视加厚护肩垫/钛合金穿孔环/翼型头枕/波纹供氧管 -> 2:全躺椅44.3°侧斜全景检视碳钛背壳/液压减震撑杆/后密封设备舱 -> 3:归零)
            if (g_state.scene_mode == SCENE_EARTH_LAUNCH) {
                EarthLaunchState& ls = g_state.launch;
                ls.debug_pan_test = false;
                int vstep = ls.debug_couch_view_idx % 4;
                ls.debug_couch_view_idx = (vstep + 1) % 4;
                const float kDeg = 3.14159265f / 180.0f;
                if (vstep == 0) {
                    // Step 0: Natural pilot eye looking down chest & pelvis -> unbroken shoulder straps + rotary buckle + thigh pan
                    ls.debug_cam_shift   = {0.0f, 0.0f, 0.0f};
                    ls.yaw_offset        = 0.0f;
                    ls.target_yaw_offset = 0.0f;
                    ls.pitch_offset      = 62.0f * kDeg;
                } else if (vstep == 1) {
                    // Step 1: Over-right-shoulder close-up -> winged headrest + chevron + titanium grommet + Nomex shoulder pad + O2 hose
                    ls.debug_cam_shift   = {-0.10f, 0.03f, -0.22f};
                    ls.yaw_offset        = 159.2f * kDeg;
                    ls.target_yaw_offset = 159.2f * kDeg;
                    ls.pitch_offset      = -20.0f * kDeg;
                } else if (vstep == 2) {
                    // Step 2: 3/4 side-profile studio showcase -> full 44.3° semi-reclined slope + carbon shell + hydraulic G-struts + aft bay
                    ls.debug_cam_shift   = {-0.32f, 0.01f, -0.30f};
                    ls.yaw_offset        = 134.5f * kDeg;
                    ls.target_yaw_offset = 134.5f * kDeg;
                    ls.pitch_offset      = -38.5f * kDeg;
                } else {
                    ls.debug_cam_shift   = {0.0f, 0.0f, 0.0f};
                    ls.yaw_offset        = 0.0f;
                    ls.target_yaw_offset = 0.0f;
                    ls.pitch_offset      = 0.0f;
                }
            }
            break;
        }
        case 35: { // 测试/验收：开关连续 ±75° 大范围快速移动视角流畅度压测
            if (g_state.scene_mode == SCENE_EARTH_LAUNCH) {
                g_state.launch.debug_cam_shift = {0.0f, 0.0f, 0.0f};
                g_state.launch.debug_pan_test  = !g_state.launch.debug_pan_test;
                if (!g_state.launch.debug_pan_test) {
                    g_state.launch.yaw_offset        = 0.0f;
                    g_state.launch.target_yaw_offset = 0.0f;
                    g_state.launch.pitch_offset      = 0.0f;
                }
            }
            break;
        }
        case 29: // 请求左眼截图
            g_screenshot_requested.store(true);
            break;
        case 36: // 🗼 东京 <-> 🌌 返回太阳系
            if (g_state.target_scene_mode == SCENE_TOKYO_NIGHT) {
                exit_tokyo_night_locked();
            } else {
                enter_tokyo_night_locked();
            }
            break;
        case 37: // 明确进入【🗼 东京夜景 6DoF 立体沙盘】
            enter_tokyo_night_locked();
            break;
        case 38: // 明确退出【🗼 东京夜景】返回太阳系
            exit_tokyo_night_locked();
            break;
        case 39: // 手动点击【🔄 重连眼镜】：清空 3DoF 标记并若当前无 6DoF 位移则重新协商 6DoF 感知组 + 视野归中
            reset_zero_trans_marks();
            g_state.needs_reanchor = true;
            g_state.hud_needs_reanchor = true;
            if (!g_state.has_6dof_translation && g_nr.perception_active) {
                g_need_6dof_perc_upgrade.store(true);
            }
            break;
        default:
            break;
    }
}

static void poll_nrsdk_tracking_locked(float dt) {
    if (!g_nr.perception_active || g_nr.perc_h == 0) return;

    uint64_t hmd_time = 0;
    if (g_nr.NRPerceptionGetHMDTimeNanos) {
        g_nr.NRPerceptionGetHMDTimeNanos(g_nr.perc_h, &hmd_time);
    }

    // 1. Poll 6DoF Head Pose (+14ms motion prediction for 72Hz)
    if (g_nr.head_h != 0 && g_nr.NRHeadTrackingAcquireHeadPose && g_nr.NRHeadPoseGetPose) {
        uint64_t hp = 0;
        uint64_t query_time = (hmd_time > 0) ? (hmd_time + 14000000ULL) : 0ULL;
        int rc = g_nr.NRHeadTrackingAcquireHeadPose(g_nr.perc_h, g_nr.head_h, query_time, &hp);
        if (rc != 0 || hp == 0) {
            rc = g_nr.NRHeadTrackingAcquireHeadPose(g_nr.perc_h, g_nr.head_h, hmd_time, &hp);
        }
        if (rc == 0 && hp != 0) {
            NRMat4f mat;
            mat4_identity(mat.m);
            if (g_nr.NRHeadPoseGetPose(g_nr.perc_h, hp, &mat) == 0) {
                if (g_state.z_sign < 0) {
                    mat.m[2] = -mat.m[2]; mat.m[6] = -mat.m[6];
                    mat.m[8] = -mat.m[8]; mat.m[9] = -mat.m[9];
                    mat.m[14] = -mat.m[14];
                }
                g_state.head_pose = mat;
                g_state.has_6dof_pose = true;
                g_state.head_pose_frames++;
                float abs_trans = fabsf(mat.m[12]) + fabsf(mat.m[13]) + fabsf(mat.m[14]);
                if (abs_trans > 1e-5f) {
                    if (!g_state.has_6dof_translation) {
                        g_state.has_6dof_translation = true;
                        g_zero_trans_pose_streak = 0;
                        LOGI("[NRSDK-6DoF] Verified live 6DoF positional translation! HeadPos=(%.4f, %.4f, %.4f) on PID=%d",
                             mat.m[12], mat.m[13], mat.m[14], g_active_perc_pid);
                        // Re-anchor once if initial anchor happened during (0,0,0) VIO warm-up within first 3.5s
                        if (!g_state.anchored_6dof_trans && g_state.head_pose_frames < 260) {
                            g_state.anchored_6dof_trans = true;
                            g_state.needs_reanchor = true;
                            g_state.hud_needs_reanchor = true;
                        }
                    }
                } else if (!g_state.has_6dof_translation) {
                    g_zero_trans_pose_streak++;
                    // If 240 valid frames (~3.3s) have exact (0,0,0) translation while another untried 6DoF
                    // PerceptionGroup exists, request seamless upgrade to the next 6DoF candidate!
                    if (g_zero_trans_pose_streak == 240 && g_untried_6dof_candidates > 0 &&
                        g_zero_trans_pid_count < 3 && !g_need_6dof_perc_upgrade.load()) {
                        g_need_6dof_perc_upgrade.store(true);
                        if (g_state.pending_event_type == 0) {
                            g_state.pending_event_type = 9;
                            g_state.pending_event_arg = 1;
                        }
                    }
                }
                if (!g_state.anchored_6dof) {
                    g_state.anchored_6dof = true;
                    if (abs_trans > 1e-5f) g_state.anchored_6dof_trans = true;
                    g_state.needs_reanchor = true;
                    g_state.hud_needs_reanchor = true;
                }
            }
            g_nr.NRHeadPoseDestroy(g_nr.perc_h, hp);
        }
    }

    // 2. Poll 21-Joint Bare-Hand Tracking + Velocity-Adaptive Smoothing + 10-Gesture Classifier
    if (g_nr.NRHandTrackingDataAcquire && g_nr.NRHandTrackingDataGetHandsCount) {
        uint64_t hdata = 0;
        int rc = g_nr.NRHandTrackingDataAcquire(g_nr.perc_h, hmd_time, &hdata);
        if (rc != 0 || hdata == 0) {
            rc = g_nr.NRHandTrackingDataAcquire(g_nr.perc_h, 0ULL, &hdata);
        }
        if (rc == 0 && hdata != 0) {
            uint32_t hcount = 0;
            g_nr.NRHandTrackingDataGetHandsCount(hdata, &hcount);

            bool seen[2] = {false, false};
            for (uint32_t hi = 0; hi < hcount && hi < 2; ++hi) {
                uint64_t hstate = 0;
                if (g_nr.NRHandStateCreate(hdata, hi, &hstate) != 0 || hstate == 0) continue;

                bool is_tracked = false;
                g_nr.NRHandStateIsTracked(hstate, &is_tracked);
                int htype = (int)hi;
                if (g_nr.NRHandStateGetHandType) g_nr.NRHandStateGetHandType(hstate, &htype);
                int gtype = 0;
                if (g_nr.NRHandStateGetGestureType) g_nr.NRHandStateGetGestureType(hstate, &gtype);
                uint32_t jcount = 0;
                if (g_nr.NRHandStateGetHandJointCount) g_nr.NRHandStateGetHandJointCount(hstate, &jcount);

                int slot = (htype == 1) ? 1 : 0;
                if (seen[slot]) slot = 1 - slot;

                if (is_tracked && jcount > 0) {
                    g_state.hand_frames++;
                    HandData& hd = g_state.hands[slot];
                    hd.tracked = true;
                    hd.hand_type = slot;
                    hd.sdk_gesture = gtype;
                    hd.joint_count = (jcount < MAX_JOINTS) ? jcount : MAX_JOINTS;

                    bool has_j[MAX_JOINTS] = {false};
                    int max_jid = 0;
                    for (uint32_t ji = 0; ji < hd.joint_count; ++ji) {
                        uint64_t jh = 0;
                        if (g_nr.NRHandJointCreate(hstate, ji, &jh) == 0 && jh != 0) {
                            NRMat4f jmat;
                            mat4_identity(jmat.m);
                            int jid = (int)ji;
                            if (g_nr.NRHandJointGetType) g_nr.NRHandJointGetType(jh, &jid);
                            if (g_nr.NRHandJointGetPose(jh, &jmat) == 0) {
                                Vec3 jp = {jmat.m[12], jmat.m[13], jmat.m[14] * (float)g_state.z_sign};
                                int dst_idx = (jid >= 0 && jid < MAX_JOINTS) ? jid : (int)ji;
                                has_j[dst_idx] = true;
                                if (dst_idx > max_jid) max_jid = dst_idx;
                                hd.raw_joints[dst_idx] = jp;
                                if (!hd.prev_tracked) {
                                    hd.joints[dst_idx] = jp;
                                } else {
                                    float spd = v3_dist(jp, hd.joints[dst_idx]) / fmaxf(0.004f, dt);
                                    float alpha = clampf(0.28f + spd * 1.45f, 0.25f, 0.92f);
                                    hd.joints[dst_idx] = v3_lerp(hd.joints[dst_idx], jp, alpha);
                                }
                            }
                            g_nr.NRHandJointDestroy(jh);
                        }
                    }

                    // Pose-invariant auto-detection across 21 (MediaPipe), 23 (NRSDK HandJointID),
                    // 25 (Wrist + 4 Thumb + 4x5 Fingers), and 26 (OpenXR XR_EXT_hand_tracking) layouts:
                    // Inter-finger Tip->NextBase boundary jumps (~45-60cm sum) are 3x-5x larger than intra-finger bones (~9-18cm).
                    float jump_M = v3_dist(hd.joints[4],  hd.joints[5])  + v3_dist(hd.joints[8],  hd.joints[9])  +
                                   v3_dist(hd.joints[12], hd.joints[13]) + v3_dist(hd.joints[16], hd.joints[17]);
                    float jump_N = has_j[22] ? (v3_dist(hd.joints[5],  hd.joints[6])  + v3_dist(hd.joints[9],  hd.joints[10]) +
                                                v3_dist(hd.joints[13], hd.joints[14]) + v3_dist(hd.joints[17], hd.joints[18])) : -1.0f;
                    float jump_W = has_j[24] ? (v3_dist(hd.joints[4],  hd.joints[5])  + v3_dist(hd.joints[9],  hd.joints[10]) +
                                                v3_dist(hd.joints[14], hd.joints[15]) + v3_dist(hd.joints[19], hd.joints[20])) : -1.0f;
                    float jump_X = has_j[25] ? (v3_dist(hd.joints[5],  hd.joints[6])  + v3_dist(hd.joints[10], hd.joints[11]) +
                                                v3_dist(hd.joints[15], hd.joints[16]) + v3_dist(hd.joints[20], hd.joints[21])) : -1.0f;

                    int layout = 21;
                    float best_jump = jump_M;
                    if (jump_N > best_jump) { best_jump = jump_N; layout = 23; }
                    if (jump_W > best_jump) { best_jump = jump_W; layout = 25; }
                    if (jump_X > best_jump) { best_jump = jump_X; layout = 26; }

                    if (hd.detected_layout != layout) {
                        hd.detected_layout = layout;
                        LOGI("Hand[%d] canonical skeleton locked: layout=%d (jcount=%u max_jid=%d)",
                             slot, layout, hd.joint_count, max_jid);
                    }

                    Vec3 new_palm = {0, 0, 0};
                    if (layout == 26) {
                        hd.cjoints[0] = hd.joints[1];
                        for (int k = 0; k < 4; ++k) {
                            hd.cjoints[1  + k] = hd.joints[2  + k];
                            hd.cjoints[5  + k] = hd.joints[7  + k];
                            hd.cjoints[9  + k] = hd.joints[12 + k];
                            hd.cjoints[13 + k] = hd.joints[17 + k];
                            hd.cjoints[17 + k] = hd.joints[22 + k];
                        }
                        hd.metacarpals[0] = hd.joints[6];
                        hd.metacarpals[1] = hd.joints[11];
                        hd.metacarpals[2] = hd.joints[16];
                        hd.metacarpals[3] = hd.joints[21];
                        Vec3 geom_palm = v3_lerp(hd.cjoints[0], hd.cjoints[9], 0.52f);
                        new_palm = has_j[0] ? v3_lerp(hd.joints[0], geom_palm, 0.35f) : geom_palm;
                    } else if (layout == 25) {
                        hd.cjoints[0] = hd.joints[0];
                        for (int k = 0; k < 4; ++k) {
                            hd.cjoints[1  + k] = hd.joints[1  + k];
                            hd.cjoints[5  + k] = hd.joints[6  + k];
                            hd.cjoints[9  + k] = hd.joints[11 + k];
                            hd.cjoints[13 + k] = hd.joints[16 + k];
                            hd.cjoints[17 + k] = hd.joints[21 + k];
                        }
                        hd.metacarpals[0] = hd.joints[5];
                        hd.metacarpals[1] = hd.joints[10];
                        hd.metacarpals[2] = hd.joints[15];
                        hd.metacarpals[3] = hd.joints[20];
                        new_palm = v3_lerp(hd.cjoints[0], hd.cjoints[9], 0.52f);
                    } else if (layout == 23) {
                        hd.cjoints[0] = hd.joints[0];
                        for (int k = 0; k < 4; ++k) {
                            hd.cjoints[1  + k] = hd.joints[2  + k];
                            hd.cjoints[5  + k] = hd.joints[6  + k];
                            hd.cjoints[9  + k] = hd.joints[10 + k];
                            hd.cjoints[13 + k] = hd.joints[14 + k];
                            hd.cjoints[17 + k] = hd.joints[19 + k];
                        }
                        hd.metacarpals[0] = v3_lerp(hd.cjoints[0], hd.cjoints[5],  0.32f);
                        hd.metacarpals[1] = v3_lerp(hd.cjoints[0], hd.cjoints[9],  0.30f);
                        hd.metacarpals[2] = v3_lerp(hd.cjoints[0], hd.cjoints[13], 0.34f);
                        hd.metacarpals[3] = hd.joints[18];
                        Vec3 geom_palm = v3_lerp(hd.cjoints[0], hd.cjoints[9], 0.52f);
                        new_palm = has_j[1] ? v3_lerp(hd.joints[1], geom_palm, 0.35f) : geom_palm;
                    } else {
                        for (int k = 0; k < 21; ++k) hd.cjoints[k] = hd.joints[k];
                        hd.metacarpals[0] = v3_lerp(hd.cjoints[0], hd.cjoints[5],  0.32f);
                        hd.metacarpals[1] = v3_lerp(hd.cjoints[0], hd.cjoints[9],  0.30f);
                        hd.metacarpals[2] = v3_lerp(hd.cjoints[0], hd.cjoints[13], 0.34f);
                        hd.metacarpals[3] = v3_lerp(hd.cjoints[0], hd.cjoints[17], 0.42f);
                        new_palm = v3_lerp(hd.cjoints[0], hd.cjoints[9], 0.52f);
                    }

                    // Anatomical inner-palm normal:
                    // In OpenGL RH space (+X right, +Y up, +Z toward viewer), when inner palm faces viewer:
                    // Left hand (slot 0): Index is +X, Pinky is -X => (IndexMCP - PinkyMCP) x (MiddleMCP - Wrist) points +Z!
                    // Right hand (slot 1): Pinky is +X, Index is -X => (PinkyMCP - IndexMCP) x (MiddleMCP - Wrist) points +Z!
                    Vec3 u_across = (slot == 0) ? v3_sub(hd.cjoints[5], hd.cjoints[17])
                                                : v3_sub(hd.cjoints[17], hd.cjoints[5]);
                    Vec3 v_along  = v3_sub(hd.cjoints[9], hd.cjoints[0]);
                    hd.palm_normal = v3_norm(v3_cross(u_across, v_along));

                    Vec3 new_idx = hd.cjoints[8];
                    if (hd.prev_tracked) {
                        Vec3 inst_pvel = v3_scale(v3_sub(new_palm, hd.prev_palm_center), 1.0f / fmaxf(0.004f, dt));
                        Vec3 inst_ivel = v3_scale(v3_sub(new_idx, hd.prev_index_tip), 1.0f / fmaxf(0.004f, dt));
                        hd.palm_vel  = v3_lerp(hd.palm_vel, inst_pvel, 0.42f);
                        hd.index_vel = v3_lerp(hd.index_vel, inst_ivel, 0.48f);
                    } else {
                        hd.palm_vel  = {0, 0, 0};
                        hd.index_vel = {0, 0, 0};
                        hd.trail_count = 0;
                    }
                    hd.prev_palm_center = new_palm;
                    hd.prev_index_tip   = new_idx;
                    hd.prev_tracked     = true;
                    hd.tracked_hold_sec = fminf(5.0f, hd.tracked_hold_sec + dt);

                    hd.wrist       = hd.cjoints[0];
                    hd.thumb_tip   = hd.cjoints[4];
                    hd.index_tip   = hd.cjoints[8];
                    hd.middle_tip  = hd.cjoints[12];
                    hd.ring_tip    = hd.cjoints[16];
                    hd.pinky_tip   = hd.cjoints[20];
                    hd.palm_center = new_palm;
                    hd.pinch_pos   = v3_lerp(hd.thumb_tip, hd.index_tip, 0.5f);

                    // Viewpoint-invariant 3D phalanx bend cosines + palm/wrist distance ratios
                    float hand_span = clampf(v3_dist(hd.wrist, hd.cjoints[9]), 0.055f, 0.115f);
                    hd.hand_span = hand_span;

                    float cos_idx = v3_dot(v3_norm(v3_sub(hd.cjoints[6],  hd.cjoints[5])),  v3_norm(v3_sub(hd.cjoints[8],  hd.cjoints[6])));
                    float cos_mid = v3_dot(v3_norm(v3_sub(hd.cjoints[10], hd.cjoints[9])),  v3_norm(v3_sub(hd.cjoints[12], hd.cjoints[10])));
                    float cos_rng = v3_dot(v3_norm(v3_sub(hd.cjoints[14], hd.cjoints[13])), v3_norm(v3_sub(hd.cjoints[16], hd.cjoints[14])));
                    float cos_pnk = v3_dot(v3_norm(v3_sub(hd.cjoints[18], hd.cjoints[17])), v3_norm(v3_sub(hd.cjoints[20], hd.cjoints[18])));

                    float d_idx = v3_dist(hd.index_tip,  hd.wrist) / hand_span;
                    float d_mid = v3_dist(hd.middle_tip, hd.wrist) / hand_span;
                    float d_rng = v3_dist(hd.ring_tip,   hd.wrist) / hand_span;
                    float d_pnk = v3_dist(hd.pinky_tip,  hd.wrist) / hand_span;
                    float d_thm = v3_dist(hd.thumb_tip,  hd.cjoints[5]) / hand_span;

                    bool idx_ext = (cos_idx > 0.52f && d_idx > 1.42f);
                    bool mid_ext = (cos_mid > 0.52f && d_mid > 1.42f);
                    bool rng_ext = (cos_rng > 0.48f && d_rng > 1.36f);
                    bool pnk_ext = (cos_pnk > 0.46f && d_pnk > 1.28f);

                    // Soft curl for Pointing / Victory / Thumbs-Up
                    bool idx_curl = (cos_idx < 0.22f || d_idx < 1.24f);
                    bool mid_curl = (cos_mid < 0.22f || d_mid < 1.24f);
                    bool rng_curl = (cos_rng < 0.22f || d_rng < 1.20f);
                    bool pnk_curl = (cos_pnk < 0.22f || d_pnk < 1.20f);

                    // Strict true-fist curl: ALL 4 fingers must fold >93 deg inward AND tuck tips inside palm!
                    // Completely eliminates false auto-collapse when hand is open or casually relaxed!
                    bool idx_fist = (cos_idx < -0.05f && v3_dist(hd.index_tip,  hd.palm_center) < hand_span * 0.90f);
                    bool mid_fist = (cos_mid < -0.05f && v3_dist(hd.middle_tip, hd.palm_center) < hand_span * 0.90f);
                    bool rng_fist = (cos_rng < -0.05f && v3_dist(hd.ring_tip,   hd.palm_center) < hand_span * 0.88f);
                    bool pnk_fist = (cos_pnk < -0.05f && v3_dist(hd.pinky_tip,  hd.palm_center) < hand_span * 0.88f);
                    bool all_four_fist = (idx_fist && mid_fist && rng_fist && pnk_fist);

                    int straight_cnt = (cos_idx > 0.30f ? 1 : 0) + (cos_mid > 0.30f ? 1 : 0) +
                                       (cos_rng > 0.30f ? 1 : 0) + (cos_pnk > 0.30f ? 1 : 0);
                    if (straight_cnt >= 2) {
                        hd.fist_rearm_needed = false;
                    }

                    // Index Pinch with Hysteresis (guarded against thumb resting on a clenched fist)
                    hd.pinch_dist = v3_dist(hd.thumb_tip, hd.index_tip);
                    bool was_pinch = hd.pinching;
                    if (!was_pinch && hd.pinch_dist < 0.030f && !all_four_fist) hd.pinching = true;
                    else if (was_pinch && hd.pinch_dist > 0.044f) hd.pinching = false;

                    hd.just_pinched  = (hd.pinching && !was_pinch);
                    hd.just_released = (!hd.pinching && was_pinch);
                    if (hd.just_pinched) {
                        hd.pinch_hold_sec = 0.0f;
                        hd.pinch_down_pos = hd.pinch_pos;
                        hd.pinch_dragged = false;
                    } else if (hd.pinching) {
                        hd.pinch_hold_sec += dt;
                        if (v3_dist(hd.pinch_pos, hd.pinch_down_pos) > 0.026f) {
                            hd.pinch_dragged = true;
                        }
                    }

                    // Middle-finger + thumb pinch (speed control)
                    float mid_pdist = v3_dist(hd.thumb_tip, hd.middle_tip);
                    bool was_mid_p = hd.mid_pinching;
                    if (!hd.pinching && idx_ext) {
                        if (!was_mid_p && mid_pdist < 0.027f) hd.mid_pinching = true;
                        else if (was_mid_p && mid_pdist > 0.041f) hd.mid_pinching = false;
                    } else {
                        hd.mid_pinching = false;
                    }
                    hd.just_mid_pinched = (hd.mid_pinching && !was_mid_p);

                    if (hd.fist_recent_timer > 0.0f) hd.fist_recent_timer -= dt;

                    // Symbolic Pose Classification
                    if (hd.pinching) {
                        hd.pose = GEST_PINCH;
                        hd.fist_hold = hd.open_palm_hold = hd.victory_hold = hd.thumbs_up_hold = 0.0f;
                    } else if (hd.mid_pinching) {
                        hd.pose = GEST_MIDDLE_PINCH;
                        hd.fist_hold = hd.open_palm_hold = hd.victory_hold = hd.thumbs_up_hold = 0.0f;
                    } else if (idx_curl && mid_curl && rng_curl && pnk_curl) {
                        Vec3 cur_up = v3_norm({g_state.head_pose.m[4], g_state.head_pose.m[5], g_state.head_pose.m[6]});
                        bool thumb_up = (d_thm > 0.76f) && (v3_dot(v3_sub(hd.thumb_tip, hd.cjoints[2]), cur_up) > 0.028f);
                        if (thumb_up) {
                            hd.pose = GEST_THUMBS_UP;
                            hd.thumbs_up_hold += dt;
                            hd.fist_hold = 0.0f;
                        } else if (all_four_fist) {
                            hd.pose = GEST_FIST;
                            hd.fist_hold += dt;
                            hd.fist_recent_timer = 0.75f;
                            hd.thumbs_up_hold = 0.0f;
                        } else {
                            hd.pose = GEST_NONE;
                            hd.fist_hold = hd.thumbs_up_hold = 0.0f;
                        }
                        hd.open_palm_hold = hd.victory_hold = 0.0f;
                    } else if (idx_ext && mid_ext && rng_curl && pnk_curl &&
                               v3_dist(hd.index_tip, hd.middle_tip) > 0.020f) {
                        hd.pose = GEST_VICTORY_V;
                        hd.victory_hold += dt;
                        hd.fist_hold = hd.open_palm_hold = hd.thumbs_up_hold = 0.0f;
                    } else if (idx_ext && mid_curl && rng_curl && pnk_curl) {
                        hd.pose = GEST_POINTING;
                        hd.fist_hold = hd.open_palm_hold = hd.victory_hold = hd.thumbs_up_hold = 0.0f;
                    } else if (idx_ext && mid_ext && rng_ext && pnk_ext) {
                        hd.pose = GEST_OPEN_PALM;
                        hd.open_palm_hold += dt;
                        hd.fist_hold = hd.victory_hold = hd.thumbs_up_hold = 0.0f;
                    } else {
                        hd.pose = GEST_NONE;
                        hd.fist_hold = hd.open_palm_hold = hd.victory_hold = hd.thumbs_up_hold = 0.0f;
                    }

                    seen[slot] = true;
                    g_state.hand_frames++;
                }
                g_nr.NRHandStateDestroy(hstate);
            }

            for (int s = 0; s < 2; ++s) {
                if (!seen[s]) {
                    g_state.hands[s].tracked = false;
                    g_state.hands[s].prev_tracked = false;
                    g_state.hands[s].tracked_hold_sec = 0.0f;
                    g_state.hands[s].pinching = false;
                    g_state.hands[s].just_pinched = false;
                    g_state.hands[s].just_released = false;
                    g_state.hands[s].mid_pinching = false;
                    g_state.hands[s].just_mid_pinched = false;
                    g_state.hands[s].ray_valid = false;
                    g_state.hands[s].ray_hover_btn = -1;
                    g_state.hands[s].ray_hover_body = -1;
                    g_state.hands[s].ray_hover_toggle = false;
                    g_state.hands[s].latched_btn = -1;
                    g_state.hands[s].latched_toggle = false;
                    g_state.hands[s].latch_timer = 0.0f;
                    g_state.hands[s].in_rest_zone = false;
                    g_state.hands[s].rest_fade = 0.0f;
                    g_state.hands[s].pose = GEST_NONE;
                    g_state.hands[s].fist_hold = 0.0f;
                    g_state.hands[s].open_palm_hold = 0.0f;
                    g_state.hands[s].fist_rearm_needed = false;
                    g_state.hands[s].trail_count = 0;
                }
            }
            g_nr.NRHandTrackingDataDestroy(hdata);
        }
    }
}

// ============================================================================
// 6. Spatial Physics, Lunar Surface 6DoF Basis, Rest Zone & Spacious Curved UI
// ============================================================================

// Converts HUD-anchor-local offset (rx=right, uy=up, fz=toward viewer) into 3D world coordinates.
// Decoupled from orb_scale so button spacing remains generous & constant at any zoom level,
// and works seamlessly sitting upright (0 deg), reclining (45 deg), or lying flat in bed (90 deg)!
static Vec3 ui_offset_world(float rx, float uy, float fz) {
    return v3_add(g_state.hud_center,
           v3_add(v3_scale(g_state.anchor_right, rx),
           v3_add(v3_scale(g_state.anchor_up, uy),
                  v3_scale(g_state.anchor_fwd, -fz))));
}

static bool is_button_visible_in_current_mode(int btn_idx) {
    if (btn_idx < 0 || btn_idx >= NUM_BUTTONS) return false;
    if (btn_idx == 1) return false; // Solar Flare button removed
    if (g_state.scene_mode == SCENE_MOON_SURFACE) {
        // Spacious 7-button layout on Moon: [7]=重置眼前, [6]=月表画质, [8]=🚪返回AR + 4 destinations [9..12]
        return (btn_idx >= 6 && btn_idx <= 12);
    }
    if (g_state.scene_mode == SCENE_GLOBE_DETAIL ||
        g_state.scene_mode == SCENE_EARTH_LAUNCH ||
        g_state.scene_mode == SCENE_TOKYO_NIGHT) {
        // Clean 6-button top menu: [7]=重置眼前, [8]=🚪返回AR + [9]=🪐详细, [11]=🌍地球, [10]=🌕月球, [12]=🗼东京
        return (btn_idx >= 7 && btn_idx <= 12);
    }
    return true;
}

// Small subtle champagne-gold crystal triangle (▼ when hidden, ▲ when expanded)
// 100% FIXED & STATIONARY in upper 3D world space — never drifts, follows gaze, or shifts!
static Vec3 get_toggle_tri_world_pos() {
    return ui_offset_world(0.0f, 0.148f, 0.024f);
}

static Vec3 get_button_world_pos(int btn_idx) {
    if (g_state.scene_mode == SCENE_MOON_SURFACE) {
        if (btn_idx >= 6 && btn_idx <= 8) {
            float rx = (btn_idx == 7) ? -0.195f : ((btn_idx == 6) ? 0.0f : 0.195f);
            float uy = 0.064f;
            float fz = 0.020f + rx * rx * 0.26f;
            return ui_offset_world(rx, uy, fz);
        }
        if (btn_idx == 9)  return ui_offset_world(-0.174f, -0.058f, 0.030f); // [9]  🪐 详细
        if (btn_idx == 11) return ui_offset_world(-0.058f, -0.058f, 0.039f); // [11] 🌍 地球
        if (btn_idx == 10) return ui_offset_world( 0.058f, -0.058f, 0.039f); // [10] 🌌 返回星系
        return ui_offset_world( 0.174f, -0.058f, 0.030f);                    // [12] 🗼 东京
    }

    if (g_state.scene_mode == SCENE_GLOBE_DETAIL ||
        g_state.scene_mode == SCENE_EARTH_LAUNCH ||
        g_state.scene_mode == SCENE_TOKYO_NIGHT) {
        if (btn_idx == 7)  return ui_offset_world(-0.155f, 0.076f, 0.024f);  // [7]  🎯 重置眼前
        if (btn_idx == 8)  return ui_offset_world( 0.155f, 0.076f, 0.024f);  // [8]  🚪 返回AR
        if (btn_idx == 9)  return ui_offset_world(-0.174f, 0.012f, 0.030f);  // [9]  🪐 详细 / 🌌 返回星系
        if (btn_idx == 11) return ui_offset_world(-0.058f, 0.012f, 0.038f);  // [11] 🌍 地球 / 🌌 返回星系
        if (btn_idx == 10) return ui_offset_world( 0.058f, 0.012f, 0.038f);  // [10] 🌕 月球
        return ui_offset_world( 0.174f, 0.012f, 0.030f);                     // [12] 🗼 东京 / 🌌 返回星系
    }

    // Featured Mode Row under Expanded Triangle: [9]=🪐详细, [11]=🌍地球, [10]=🌕月球, [12]=🗼东京
    if (btn_idx == 9)  return ui_offset_world(-0.174f, -0.058f, 0.030f);
    if (btn_idx == 11) return ui_offset_world(-0.058f, -0.058f, 0.039f);
    if (btn_idx == 10) return ui_offset_world( 0.058f, -0.058f, 0.039f);
    if (btn_idx == 12) return ui_offset_world( 0.174f, -0.058f, 0.030f);

    if (btn_idx >= 0 && btn_idx <= 3) {
        int slot = (btn_idx == 0) ? 0 : (btn_idx - 1);
        float rx = ((float)slot - 1.0f) * 0.138f;
        float uy = 0.088f;
        float fz = 0.018f + rx * rx * 0.28f;
        return ui_offset_world(rx, uy, fz);
    }
    // Row 2: btn_idx 4..8
    float rx = ((float)(btn_idx - 4) - 2.0f) * 0.104f;
    float uy = 0.032f;
    float fz = 0.018f + rx * rx * 0.28f;
    return ui_offset_world(rx, uy, fz);
}

static void get_button_hit_extents(int btn_idx, float* out_hw, float* out_hh) {
    bool on_moon = (g_state.scene_mode == SCENE_MOON_SURFACE);
    bool in_detail = (g_state.scene_mode == SCENE_GLOBE_DETAIL ||
                      g_state.scene_mode == SCENE_EARTH_LAUNCH ||
                      g_state.scene_mode == SCENE_TOKYO_NIGHT);
    if (btn_idx >= 9) {
        *out_hw = 0.054f;
        *out_hh = 0.028f;
    } else if ((on_moon || in_detail) && btn_idx >= 6 && btn_idx <= 8) {
        *out_hw = 0.060f;
        *out_hh = 0.028f;
    } else {
        *out_hw = 0.046f;
        *out_hh = 0.022f;
    }
}

// ============================================================================
// 6B. Interactive Globe Detail & Multi-Planet Carousel Spatial Layout Helpers
// ============================================================================
static inline Vec3 world_to_anchor_dir(Vec3 d) {
    return {
        v3_dot(d, g_state.anchor_right),
        v3_dot(d, g_state.anchor_up),
        v3_dot(d, v3_scale(g_state.anchor_fwd, -1.0f))
    };
}

static inline Vec3 world_to_anchor_offset(Vec3 p) {
    return world_to_anchor_dir(v3_sub(p, g_state.hud_center));
}

static inline float get_globe_hero_radius(int body_id, float user_scale) {
    // Ringed Saturn uses a slightly smaller sphere radius so its 2.45x Cassini rings fit 100% inside left FOV!
    float base_r = (body_id == 6) ? 0.058f : ((body_id == 7) ? 0.078f : 0.095f);
    return base_r * clampf(user_scale, 0.65f, 1.65f);
}

static inline void get_carousel_planet_pose(int slot, float eb, Vec3* out_world_pos, float* out_radius, float* out_alpha) {
    int body_id = kCarouselOrder[slot];
    float delta = (float)slot - g_state.globe.carousel_pos;
    float focus_w = expf(-delta * delta * 1.15f);

    // 1. Carousel Browsing Pose (eb = 0): Horizontal curved 3D planet arc across center FOV
    float rx_b = delta * 0.086f;
    float uy_b = -0.012f - fabsf(delta) * 0.005f;
    float fz_b =  0.036f - delta * delta * 0.011f;
    float r_b  = (0.023f + 0.017f * focus_w) * ((body_id == 6) ? 0.76f : 1.0f);
    float a_b  = 1.0f - smoothstepf(2.6f, 4.2f, fabsf(delta));

    if (slot == g_state.globe.active_slot) {
        // 2A. Selected Planet -> Enlarges smoothly into the giant Hero Globe on the left!
        float rx_h = -0.116f;
        float uy_h =  0.008f;
        float fz_h =  0.030f;
        float r_h  = get_globe_hero_radius(body_id, g_state.globe.globe_scale);
        *out_world_pos = ui_offset_world(rx_b + (rx_h - rx_b) * eb,
                                         uy_b + (uy_h - uy_b) * eb,
                                         fz_b + (fz_h - fz_b) * eb);
        *out_radius = r_b + (r_h - r_b) * eb;
        *out_alpha  = 1.0f;
    } else {
        // 2B. Neighbor Planets -> Dock neatly at lower-right beneath the Sci-Fi Panel (exact Cosmic XR layout!)
        float comp_d = (delta > 0.0f) ? (delta - 0.44f) : (delta + 0.44f);
        float rx_d =  0.096f + comp_d * 0.055f;
        float uy_d = -0.110f - fabsf(comp_d) * 0.003f;
        float fz_d =  0.018f - comp_d * comp_d * 0.005f;
        float r_d  = ((body_id == 6) ? 0.0138f : 0.0185f);
        float a_d  = 1.0f - smoothstepf(1.8f, 3.1f, fabsf(comp_d));
        *out_world_pos = ui_offset_world(rx_b + (rx_d - rx_b) * eb,
                                         uy_b + (uy_d - uy_b) * eb,
                                         fz_b + (fz_d - fz_b) * eb);
        *out_radius = r_b + (r_d - r_b) * eb;
        *out_alpha  = a_b + (a_d - a_b) * eb;
    }
}

// Builds an anchor-aligned 3D HUD panel matrix tilted slightly inward around anchor_up (yaw_rad)
static void mat4_anchor_tilted_panel(float* out, Vec3 pos, float yaw_rad, float sx, float sy) {
    Vec3 r = g_state.anchor_right;
    Vec3 u = g_state.anchor_up;
    Vec3 z = v3_scale(g_state.anchor_fwd, -1.0f); // +Z toward viewer
    float c = cosf(yaw_rad), s = sinf(yaw_rad);
    Vec3 x_axis = v3_add(v3_scale(r, c), v3_scale(z, -s));
    Vec3 z_axis = v3_add(v3_scale(r, s), v3_scale(z,  c));
    out[0] = x_axis.x * sx; out[4] = u.x * sy; out[8]  = z_axis.x; out[12] = pos.x;
    out[1] = x_axis.y * sx; out[5] = u.y * sy; out[9]  = z_axis.y; out[13] = pos.y;
    out[2] = x_axis.z * sx; out[6] = u.z * sy; out[10] = z_axis.z; out[14] = pos.z;
    out[3] = 0.0f;          out[7] = 0.0f;     out[11] = 0.0f;     out[15] = 1.0f;
}

// Exact 3D Ray-vs-Billboard-Rectangle hit test so aiming at ANY part of a wide button pill registers cleanly!
static float intersect_ray_ui_pill(Vec3 ro, Vec3 rd, Vec3 center, Vec3 viewer_pos,
                                   float half_w, float half_h) {
    Vec3 nrm = v3_norm(v3_sub(viewer_pos, center));
    float denom = v3_dot(rd, nrm);
    if (denom > -0.06f) return -1.0f;
    float t = v3_dot(v3_sub(center, ro), nrm) / denom;
    if (t < 0.03f || t > 1.85f) return -1.0f;

    Vec3 up_ref = g_state.anchor_up;
    if (fabsf(v3_dot(nrm, up_ref)) > 0.96f) up_ref = {1.0f, 0.0f, 0.0f};
    Vec3 u_axis = v3_norm(v3_cross(up_ref, nrm));
    Vec3 v_axis = v3_cross(nrm, u_axis);

    Vec3 hit_p = v3_add(ro, v3_scale(rd, t));
    Vec3 rel   = v3_sub(hit_p, center);
    if (fabsf(v3_dot(rel, u_axis)) <= half_w && fabsf(v3_dot(rel, v_axis)) <= half_h) {
        return t;
    }
    return -1.0f;
}

static bool check_poke_ui_pill(Vec3 tip, Vec3 center, Vec3 viewer_pos, float half_w, float half_h) {
    Vec3 nrm = v3_norm(v3_sub(viewer_pos, center));
    Vec3 up_ref = g_state.anchor_up;
    if (fabsf(v3_dot(nrm, up_ref)) > 0.96f) up_ref = {1.0f, 0.0f, 0.0f};
    Vec3 u_axis = v3_norm(v3_cross(up_ref, nrm));
    Vec3 v_axis = v3_cross(nrm, u_axis);
    Vec3 rel    = v3_sub(tip, center);
    return (fabsf(v3_dot(rel, u_axis)) <= half_w &&
            fabsf(v3_dot(rel, v_axis)) <= half_h &&
            fabsf(v3_dot(rel, nrm)) <= 0.056f);
}

static void build_orb_matrix(float* out) {
    float m_basis[16], m_yaw[16], m_pitch[16], m_rot[16];
    mat4_identity(m_basis);
    Vec3 z_back = v3_scale(g_state.anchor_fwd, -1.0f);
    m_basis[0] = g_state.anchor_right.x; m_basis[4] = g_state.anchor_up.x; m_basis[8]  = z_back.x; m_basis[12] = g_state.orb_pos.x;
    m_basis[1] = g_state.anchor_right.y; m_basis[5] = g_state.anchor_up.y; m_basis[9]  = z_back.y; m_basis[13] = g_state.orb_pos.y;
    m_basis[2] = g_state.anchor_right.z; m_basis[6] = g_state.anchor_up.z; m_basis[10] = z_back.z; m_basis[14] = g_state.orb_pos.z;
    mat4_rotate_y(m_yaw, g_state.orb_yaw);
    mat4_rotate_x(m_pitch, g_state.orb_pitch);
    mat4_mul(m_rot, m_yaw, m_pitch);
    mat4_mul(out, m_basis, m_rot);
}

// Builds Stationary 6DoF Lunar Surface World Matrix:
// Places cratered regolith ground 1.68m beneath astronaut's initial eye position so leaning/turning
// head gives authentic binocular 3D parallax across nearby boulders, craters, 4K Earth & Blazing Sun!
static void build_lunar_world_matrix(float* out, float* out_rot) {
    float m_basis[16], m_yaw[16];
    mat4_identity(m_basis);
    Vec3 ground_origin = v3_sub(g_state.lunar_eye_origin, v3_scale(g_state.lunar_up, 1.68f));
    ground_origin = v3_sub(ground_origin, g_state.lunar_walk_offset);
    Vec3 z_back = v3_scale(g_state.lunar_fwd, -1.0f);
    m_basis[0] = g_state.lunar_right.x; m_basis[4] = g_state.lunar_up.x; m_basis[8]  = z_back.x; m_basis[12] = ground_origin.x;
    m_basis[1] = g_state.lunar_right.y; m_basis[5] = g_state.lunar_up.y; m_basis[9]  = z_back.y; m_basis[13] = ground_origin.y;
    m_basis[2] = g_state.lunar_right.z; m_basis[6] = g_state.lunar_up.z; m_basis[10] = z_back.z; m_basis[14] = ground_origin.z;
    mat4_rotate_y(m_yaw, g_state.lunar_yaw_offset);
    mat4_mul(out, m_basis, m_yaw);
    if (out_rot) {
        memcpy(out_rot, out, 16 * sizeof(float));
        out_rot[12] = out_rot[13] = out_rot[14] = 0.0f;
        out_rot[15] = 1.0f;
    }
}

// True 3D camera-facing billboard matrix (zero gimbal lock even when lying 90 deg flat looking at ceiling!)
static void mat4_billboard_facing(float* out, Vec3 pos, Vec3 target_eye, Vec3 up_ref, float sx, float sy) {
    Vec3 z_axis = v3_norm(v3_sub(target_eye, pos));
    if (fabsf(v3_dot(z_axis, up_ref)) > 0.96f) {
        up_ref = g_state.anchor_up;
        if (fabsf(v3_dot(z_axis, up_ref)) > 0.96f) {
            up_ref = {1.0f, 0.0f, 0.0f};
        }
    }
    Vec3 x_axis = v3_norm(v3_cross(up_ref, z_axis));
    Vec3 y_axis = v3_cross(z_axis, x_axis);
    out[0] = x_axis.x * sx; out[4] = y_axis.x * sy; out[8]  = z_axis.x; out[12] = pos.x;
    out[1] = x_axis.y * sx; out[5] = y_axis.y * sy; out[9]  = z_axis.y; out[13] = pos.y;
    out[2] = x_axis.z * sx; out[6] = y_axis.z * sy; out[10] = z_axis.z; out[14] = pos.z;
    out[3] = 0.0f;          out[7] = 0.0f;          out[11] = 0.0f;     out[15] = 1.0f;
}

static void update_scene_and_interactions(float dt) {
    pthread_mutex_lock(&g_state.lock);
    ensure_defaults_locked();
    poll_nrsdk_tracking_locked(dt);

    g_state.real_time += dt;
    g_state.lunar_earth_spin += dt * 0.022f; // Slow majestic eastward spin of 4K Earth in Lunar sky
    if (!g_state.paused && g_state.scene_mode == SCENE_SOLAR_SYSTEM) {
        g_state.sim_time += dt * g_state.speed_mult;
    }

    // Smooth cinematic cross-fade between Solar System & Lunar Surface
    if (g_state.scene_switching) {
        g_state.scene_blackout += dt * 2.35f;
        if (g_state.scene_blackout >= 1.0f) {
            g_state.scene_blackout = 1.0f;
            g_state.scene_mode = g_state.target_scene_mode;
            g_state.scene_switching = false;
            g_state.needs_reanchor = true;
            g_state.grab_one_hand = false;
            g_state.grab_two_hands = false;
            g_state.ray_orbit_dragging = false;
            g_state.wrist_menu_open = false;
            if (g_state.scene_mode == SCENE_MOON_SURFACE) {
                g_state.lunar_basis_ready = false;
                g_state.selected_body = 10;
            } else if (g_state.scene_mode == SCENE_EARTH_LAUNCH) {
                g_state.launch.basis_ready = false;
                g_state.selected_body = 3;
            } else if (g_state.scene_mode == SCENE_TOKYO_NIGHT) {
                g_state.tokyo.basis_ready = false;
            } else if (g_state.post_switch_body >= 0) {
                g_state.selected_body = g_state.post_switch_body;
                g_state.post_switch_body = -1;
            }
        }
    } else if (g_state.scene_blackout > 0.0f) {
        g_state.scene_blackout = fmaxf(0.0f, g_state.scene_blackout - dt * 1.15f);
    }

    if (g_state.last_touch_cooldown > 0.0f) g_state.last_touch_cooldown -= dt;
    if (g_state.button_cooldown > 0.0f)     g_state.button_cooldown -= dt;
    if (g_state.gesture_cooldown > 0.0f)    g_state.gesture_cooldown -= dt;
    if (g_state.gather_lock_timer > 0.0f)   g_state.gather_lock_timer -= dt;
    if (g_state.wave_cooldown > 0.0f)       g_state.wave_cooldown -= dt;
    if (g_state.comet_cooldown > 0.0f)      g_state.comet_cooldown -= dt;
    if (g_state.button_flash_timer > 0.0f)  g_state.button_flash_timer -= dt;
    if (g_state.toggle_flash_timer > 0.0f)  g_state.toggle_flash_timer -= dt;
    if (g_state.banner_hold_timer > 0.0f) {
        g_state.banner_hold_timer -= dt;
    } else {
        g_state.active_banner_idx = 0;
    }

    if (!g_state.has_6dof_pose) {
        // Strictly NEVER fall back to phone gyroscope when external glasses are connected!
        mat4_identity(g_state.head_pose.m);
        if (!g_state.ext_glasses_connected && g_state.has_sensor_quat) {
            // Pure handheld phone single-screen fallback (no external glasses attached)
            quat_to_mat4(g_state.head_pose.m, g_state.sensor_quat);
        }
    }

    // Full 3D Orthonormal Head Basis — works identically sitting upright, reclining, or lying 90 deg flat!
    Vec3 head_p     = {g_state.head_pose.m[12], g_state.head_pose.m[13], g_state.head_pose.m[14]};
    Vec3 raw_right  = v3_norm({g_state.head_pose.m[0], g_state.head_pose.m[1], g_state.head_pose.m[2]});
    Vec3 gaze_fwd   = v3_norm({-g_state.head_pose.m[8], -g_state.head_pose.m[9], -g_state.head_pose.m[10]});
    Vec3 head_up    = v3_norm(v3_cross(raw_right, gaze_fwd));
    Vec3 head_right = v3_norm(v3_cross(gaze_fwd, head_up));

    const bool on_moon   = (g_state.scene_mode == SCENE_MOON_SURFACE);
    const bool in_solar  = (g_state.scene_mode == SCENE_SOLAR_SYSTEM);
    const bool in_detail = (g_state.scene_mode == SCENE_GLOBE_DETAIL);
    const bool in_launch = (g_state.scene_mode == SCENE_EARTH_LAUNCH);
    const bool in_tokyo  = (g_state.scene_mode == SCENE_TOKYO_NIGHT);

    // 1) World-Locked Upper ▼ Triangle & Spatial UI Anchor
    if (g_state.hud_needs_reanchor) {
        if (fabsf(gaze_fwd.y) < 0.58f) {
            Vec3 h_up = {0.0f, 1.0f, 0.0f};
            Vec3 horiz = {gaze_fwd.x, 0.0f, gaze_fwd.z};
            Vec3 h_fwd = (v3_len(horiz) > 0.05f) ? v3_norm(horiz) : v3(0.0f, 0.0f, -1.0f);
            Vec3 h_right = v3_norm(v3_cross(h_fwd, h_up));
            g_state.anchor_right = h_right;
            g_state.anchor_up    = h_up;
            g_state.anchor_fwd   = h_fwd;
            g_state.hud_center   = v3_add(head_p, v3_scale(h_fwd, 0.64f));
        } else {
            g_state.anchor_right = head_right;
            g_state.anchor_up    = head_up;
            g_state.anchor_fwd   = gaze_fwd;
            g_state.hud_center   = v3_add(head_p, v3_scale(gaze_fwd, 0.64f));
        }
        g_state.hud_needs_reanchor = false;
    }

    // 2) Scene World Basis (Solar System / Lunar Surface / Reclined Earth Launch Cockpit / 6DoF Tokyo Night)
    if (g_state.needs_reanchor || (on_moon && !g_state.lunar_basis_ready) ||
        (in_launch && !g_state.launch.basis_ready) || (in_tokyo && !g_state.tokyo.basis_ready)) {
        if (on_moon) {
            Vec3 l_up, l_fwd, l_right;
            if (fabsf(gaze_fwd.y) < 0.55f) {
                l_up = {0.0f, 1.0f, 0.0f};
                Vec3 horiz = {gaze_fwd.x, 0.0f, gaze_fwd.z};
                l_fwd = (v3_len(horiz) > 0.05f) ? v3_norm(horiz) : v3(0.0f, 0.0f, -1.0f);
                l_right = v3_norm(v3_cross(l_fwd, l_up));
            } else {
                l_right = head_right;
                l_up    = head_up;
                l_fwd   = gaze_fwd;
            }
            g_state.lunar_eye_origin  = head_p;
            g_state.lunar_right       = l_right;
            g_state.lunar_up          = l_up;
            g_state.lunar_fwd         = l_fwd;
            g_state.lunar_yaw_offset  = 0.0f;
            g_state.lunar_walk_offset = {0.0f, 0.0f, 0.0f};
            g_state.lunar_basis_ready = true;
        } else if (in_launch) {
            Vec3 c_up, c_fwd, c_right;
            if (fabsf(gaze_fwd.y) < 0.55f) {
                c_up = {0.0f, 1.0f, 0.0f};
                Vec3 horiz = {gaze_fwd.x, 0.0f, gaze_fwd.z};
                c_fwd = (v3_len(horiz) > 0.05f) ? v3_norm(horiz) : v3(0.0f, 0.0f, -1.0f);
                c_right = v3_norm(v3_cross(c_fwd, c_up));
            } else {
                c_right = head_right;
                c_up    = head_up;
                c_fwd   = gaze_fwd;
            }
            g_state.launch.eye_origin  = head_p;
            g_state.launch.right       = c_right;
            g_state.launch.up          = c_up;
            g_state.launch.fwd         = c_fwd;
            g_state.launch.basis_ready = true;
        } else if (in_tokyo) {
            Vec3 t_up, t_fwd, t_right;
            if (fabsf(gaze_fwd.y) < 0.68f) {
                t_up = {0.0f, 1.0f, 0.0f};
                Vec3 horiz = {gaze_fwd.x, 0.0f, gaze_fwd.z};
                t_fwd = (v3_len(horiz) > 0.05f) ? v3_norm(horiz) : v3(0.0f, 0.0f, -1.0f);
                t_right = v3_norm(v3_cross(t_fwd, t_up));
            } else {
                t_right = head_right;
                t_up    = head_up;
                t_fwd   = gaze_fwd;
            }
            // Spawn 6DoF world-locked city right at arm's reach (0.61m forward, -0.145m below eye level)
            // -> Tokyo Tower sits ~0.40m in front of chest/hands, central skyscrapers ~0.48..0.62m!
            g_state.tokyo.pos         = v3_add(head_p, v3_sub(v3_scale(t_fwd, 0.61f), v3_scale(t_up, 0.145f)));
            g_state.tokyo.right       = t_right;
            g_state.tokyo.up          = t_up;
            g_state.tokyo.fwd         = t_fwd;
            g_state.tokyo.basis_ready = true;
        } else {
            g_state.orb_pos   = v3_add(head_p, v3_sub(v3_scale(g_state.anchor_fwd, 0.68f),
                                                      v3_scale(g_state.anchor_up, 0.058f)));
            g_state.orb_scale = 1.0f;
            g_state.orb_yaw   = 0.0f;
            g_state.orb_pitch = 0.22f;
            g_state.vel_yaw   = 0.0f;
            g_state.vel_pitch = 0.0f;
        }
        g_state.needs_reanchor = false;
    }

    float m_launch_cockpit[16];
    mat4_identity(m_launch_cockpit);
    g_state.launch.hover_check_btn = -1;
    if (in_launch) {
        evaluate_earth_launch_choreography_locked(dt);
        build_earth_launch_cockpit_matrix(m_launch_cockpit, nullptr);
    }

    // Smooth collapsible UI animation (0 = pure cosmos/Moon + small ▼ gem; 1 = spacious UI + ▲ gem)
    g_state.ui_open_blend += ((g_state.spatial_ui_expanded ? 1.0f : 0.0f) - g_state.ui_open_blend) * fminf(1.0f, dt * 10.0f);

    // Apply rotational momentum & smooth damping (Solar System mode)
    if (in_solar && !g_state.ray_orbit_dragging && !g_state.grab_two_hands) {
        g_state.orb_yaw   += g_state.vel_yaw * dt;
        g_state.orb_pitch = clampf(g_state.orb_pitch + g_state.vel_pitch * dt, -1.15f, 1.15f);
        float damp = powf(0.16f, dt);
        g_state.vel_yaw   *= damp;
        g_state.vel_pitch *= damp;
    }

    // Apply Gamepad Axes (Right Stick heading/attitude 100% decoupled from 6DoF head_pose!)
    if (fabsf(g_state.pad_lx) > 1e-3f || fabsf(g_state.pad_ly) > 1e-3f ||
        fabsf(g_state.pad_rx) > 1e-3f || fabsf(g_state.pad_ry) > 1e-3f ||
        g_state.pad_lt > 1e-3f || g_state.pad_rt > 1e-3f) {
        float trig_delta = g_state.pad_rt - g_state.pad_lt;
        if (fabsf(trig_delta) > 1e-3f) {
            float zoom_factor = 1.0f + trig_delta * 0.95f * dt;
            if (on_moon && g_state.lunar_render_mode == 2) {
                g_state.splat_user_scale = clampf(g_state.splat_user_scale * zoom_factor, 0.12f, 12.0f);
            } else if (in_detail) {
                g_state.globe.globe_scale = clampf(g_state.globe.globe_scale * zoom_factor, 0.65f, 1.65f);
            } else if (in_tokyo) {
                g_state.tokyo.scale = clampf(g_state.tokyo.scale * zoom_factor, 0.55f, 2.40f);
            } else {
                g_state.orb_scale = clampf(g_state.orb_scale * zoom_factor, 0.30f, 5.00f);
            }
        }
        if (on_moon) {
            g_state.lunar_yaw_offset -= g_state.pad_rx * 1.45f * dt;
            if (fabsf(g_state.pad_lx) > 1e-3f || fabsf(g_state.pad_ly) > 1e-3f) {
                float cy = cosf(g_state.lunar_yaw_offset), sy = sinf(g_state.lunar_yaw_offset);
                Vec3 move_r = v3_add(v3_scale(g_state.lunar_right, cy), v3_scale(g_state.lunar_fwd, sy));
                Vec3 move_f = v3_add(v3_scale(g_state.lunar_fwd, cy), v3_scale(g_state.lunar_right, -sy));
                Vec3 step = v3_add(v3_scale(move_r, g_state.pad_lx * 1.6f * dt),
                                   v3_scale(move_f, -g_state.pad_ly * 1.6f * dt));
                Vec3 next_walk = v3_add(g_state.lunar_walk_offset, step);
                if (v3_len(next_walk) <= 12.0f) {
                    g_state.lunar_walk_offset = next_walk;
                }
            }
        } else if (in_launch) {
            g_state.launch.target_yaw_offset = clampf(
                    g_state.launch.target_yaw_offset + g_state.pad_rx * 1.35f * dt, -0.85f, 0.95f);
            g_state.launch.pitch_offset = clampf(
                    g_state.launch.pitch_offset - g_state.pad_ry * 1.05f * dt, -0.65f, 1.42f);
        } else if (in_tokyo) {
            g_state.tokyo.yaw   += g_state.pad_rx * 1.80f * dt;
            g_state.tokyo.pitch  = clampf(g_state.tokyo.pitch + g_state.pad_ry * 1.15f * dt, -0.45f, 0.95f);
            if (fabsf(g_state.pad_lx) > 1e-3f || fabsf(g_state.pad_ly) > 1e-3f) {
                g_state.tokyo.pos = v3_add(g_state.tokyo.pos,
                        v3_add(v3_scale(g_state.tokyo.right, g_state.pad_lx * 0.45f * dt),
                               v3_scale(g_state.tokyo.fwd,  -g_state.pad_ly * 0.45f * dt)));
            }
        } else if (in_detail) {
            if (fabsf(g_state.pad_lx) > 0.25f) {
                g_state.globe.enlarged = false;
                g_state.globe.dwell_sec = 0.0f;
                g_state.globe.carousel_pos = clampf(
                        g_state.globe.carousel_pos + g_state.pad_lx * 3.0f * dt, -0.35f, (float)(NUM_BODIES - 1) + 0.35f);
            }
            if (fabsf(g_state.pad_rx) > 1e-3f || fabsf(g_state.pad_ry) > 1e-3f) {
                Quat qy = quat_from_axis_angle({0.0f, 1.0f, 0.0f}, g_state.pad_rx * 2.4f * dt);
                Quat qx = quat_from_axis_angle({1.0f, 0.0f, 0.0f}, g_state.pad_ry * 2.0f * dt);
                g_state.globe.globe_rot = quat_norm(quat_mul(qx, quat_mul(qy, g_state.globe.globe_rot)));
            }
        } else {
            g_state.orb_yaw   += g_state.pad_rx * 1.85f * dt;
            g_state.orb_pitch  = clampf(g_state.orb_pitch + g_state.pad_ry * 1.35f * dt, -1.15f, 1.15f);
            if (fabsf(g_state.pad_lx) > 1e-3f || fabsf(g_state.pad_ly) > 1e-3f) {
                g_state.orb_pos = v3_add(g_state.orb_pos,
                        v3_add(v3_scale(g_state.anchor_right, g_state.pad_lx * 0.42f * dt),
                               v3_scale(g_state.anchor_fwd,   -g_state.pad_ly * 0.42f * dt)));
            }
        }
    }

    if (g_state.touch_active) {
        g_state.touch_tip_world = ui_offset_world(
            g_state.touch_norm_x * 0.30f,
            g_state.touch_norm_y * 0.24f,
            0.02f);
    }

    // Smooth mode blends
    g_state.gather_blend += ((g_state.gathered ? 1.0f : 0.0f) - g_state.gather_blend) * fminf(1.0f, dt * 5.0f);
    g_state.align_blend  += ((g_state.aligned  ? 1.0f : 0.0f) - g_state.align_blend)  * fminf(1.0f, dt * 4.0f);
    g_state.focus_blend  += ((g_state.focus_planet_mode ? 1.0f : 0.0f) - g_state.focus_blend) * fminf(1.0f, dt * 5.5f);

    g_state.flare_progress = -1.0f;
    g_state.flare_hit_mask = 0;
    g_state.sun_impact_pulse *= powf(0.08f, dt);
    for (int i = 0; i < NUM_BODIES; ++i) {
        g_state.planet_bow_shock[i] *= powf(0.16f, dt);
    }
    for (int fi = 0; fi < MAX_COSMIC_FLASHES; ++fi) {
        CosmicFlash& fl = g_state.cosmic_flashes[fi];
        if (!fl.active) continue;
        fl.life += dt;
        if (fl.life >= fl.max_life) fl.active = false;
    }

    // Build Posture-Invariant Orb Transform
    float m_orb[16], m_orb_inv[16];
    build_orb_matrix(m_orb);
    mat4_invert_rigid(m_orb_inv, m_orb);

    float eff_scale = g_state.orb_scale * (1.0f + 1.15f * g_state.focus_blend);
    float r_scale = 1.0f - 0.72f * g_state.gather_blend;

    if (in_solar) {
        // Compute Sun + 9 Planets (0..9) + Tidally-Locked 4K Moon (10) orbiting Earth (3)
        Vec3 raw_local_pos[NUM_BODIES];

        for (int i = 0; i < 10; ++i) {
            if (!g_state.paused) {
                g_state.orbit_angles[i] += kPlanets[i].orbit_speed * dt * g_state.speed_mult;
            }
            float boost = g_state.body_boost[i];
            g_state.spin_angles[i] += (kPlanets[i].spin_speed + boost * 8.0f) * dt;
            g_state.body_boost[i] *= powf(0.22f, dt);

            float angle = g_state.orbit_angles[i] * (1.0f - g_state.align_blend) + 0.35f * g_state.align_blend;
            float r = kPlanets[i].orbit_r * eff_scale * r_scale;
            raw_local_pos[i] = {cosf(angle) * r, 0.0f, sinf(angle) * r};
        }

        // Moon (index 10): orbits Earth (index 3) with exact LRO Near-Side tidal locking!
        {
            if (!g_state.paused) {
                g_state.orbit_angles[10] += kPlanets[10].orbit_speed * dt * g_state.speed_mult;
            }
            float ma = g_state.orbit_angles[10] * (1.0f - g_state.align_blend) + 0.35f * g_state.align_blend;
            g_state.spin_angles[10] = -ma + g_state.body_boost[10] * 0.35f;
            g_state.body_boost[10] *= powf(0.22f, dt);
            float mr = kPlanets[10].orbit_r * eff_scale * (0.60f + 0.40f * r_scale);
            if (g_state.focus_blend > 0.01f && (g_state.selected_body == 3 || g_state.selected_body == 10)) {
                mr *= (1.0f + 0.35f * g_state.focus_blend);
            }
            raw_local_pos[10] = {
                raw_local_pos[3].x + cosf(ma) * mr,
                raw_local_pos[3].y + sinf(ma * 0.5f) * (0.0032f * eff_scale),
                raw_local_pos[3].z + sinf(ma) * mr
            };
        }

        Vec3 target_focus_off = {0, 0, 0};
        if (g_state.selected_body >= 0 && g_state.selected_body < NUM_BODIES) {
            target_focus_off = v3_scale(raw_local_pos[g_state.selected_body], -g_state.focus_blend);
        }
        g_state.focus_offset_local = v3_lerp(g_state.focus_offset_local, target_focus_off, fminf(1.0f, dt * 8.0f));

        for (int i = 0; i < NUM_BODIES; ++i) {
            Vec3 lp = v3_add(raw_local_pos[i], g_state.focus_offset_local);
            g_state.body_world_pos[i] = mat4_transform_point(m_orb, lp);
        }

        // Update Newtonian Gravity Comets & Multi-Wave Bolide Fireballs
        for (int ci = 0; ci < MAX_COMETS; ++ci) {
            GravityComet& c = g_state.comets[ci];
            if (!c.active) continue;
            if (c.delay > 0.0f) {
                c.delay -= dt;
                continue;
            }
            c.life += dt;
            if (c.life >= c.max_life || v3_len(c.local_pos) > 0.78f) {
                c.active = false;
                continue;
            }
            float dist_sq = v3_dot(c.local_pos, c.local_pos);
            float dist = sqrtf(fmaxf(0.0008f, dist_sq));
            Vec3 grav = v3_scale(c.local_pos, -0.020f / (dist * dist * dist));
            c.local_vel = v3_add(c.local_vel, v3_scale(grav, dt));
            c.local_pos = v3_add(c.local_pos, v3_scale(c.local_vel, dt));

            if (dist < 0.044f) {
                // Sungrazer Solar Corona Detonation Splash!
                Vec3 imp = v3_scale(v3_norm(c.local_pos), 0.044f);
                spawn_cosmic_flash_locked(imp, 0.052f, 0.54f, 1.00f, 0.78f, 0.24f,
                                          atan2f(imp.y, imp.z), atan2f(imp.x, imp.y));
                g_state.sun_impact_pulse = fminf(1.0f, g_state.sun_impact_pulse + 0.42f);
                g_state.body_boost[0] = 0.55f;
                c.active = false;
                continue;
            }
            Vec3 wp = mat4_transform_point(m_orb, v3_add(v3_scale(c.local_pos, eff_scale), g_state.focus_offset_local));
            for (int b = 1; b < NUM_BODIES; ++b) {
                float graze_r = fmaxf(kPlanets[b].radius * eff_scale * 2.5f, 0.018f * eff_scale);
                if (v3_dist(wp, g_state.body_world_pos[b]) < graze_r) {
                    g_state.body_boost[b] = 0.42f;
                    g_state.planet_bow_shock[b] = fmaxf(g_state.planet_bow_shock[b], 0.92f);
                    c.grazed_mask |= (1 << b);
                }
            }
            // Sub-stepped smooth 28-sample volumetric plasma ribbon tail!
            if (c.tail_len > 0) {
                Vec3 mid_wp = v3_lerp(c.world_tail[0], wp, 0.5f);
                int n1 = (c.tail_len + 2 <= COMET_TAIL_LEN) ? (c.tail_len + 2) : COMET_TAIL_LEN;
                for (int t = n1 - 1; t >= 2; --t) {
                    c.world_tail[t] = c.world_tail[t - 2];
                }
                c.world_tail[1] = mid_wp;
                c.world_tail[0] = wp;
                c.tail_len = n1;
            } else {
                c.world_tail[0] = wp;
                c.tail_len = 1;
            }
        }
    }

    // ========================================================================
    // Bottom 1/4 Vertical FOV Hand Rest Deadzone (Lie-Down Anti-Mistrigger!)
    // Hands resting in the lower 25% of optical FOV (or below display < 0% on
    // chest/stomach/blanket) smoothly enter silent sleep mode with zero actions!
    // ========================================================================
    float top_tan = fabsf(g_state.eye_fov[0].top_tan);
    float bot_tan = -fabsf(g_state.eye_fov[0].bottom_tan);
    if (top_tan - bot_tan < 0.10f) { top_tan = 0.245f; bot_tan = -0.245f; }

    for (int h = 0; h < 2; ++h) {
        HandData& hd = g_state.hands[h];
        if (!hd.tracked) {
            hd.in_rest_zone = false;
            hd.rest_fade = 0.0f;
            continue;
        }
        bool active_manip = (in_solar && (g_state.grab_two_hands ||
                            (g_state.grab_one_hand && g_state.grab_hand_idx == h) ||
                            (g_state.ray_orbit_dragging && g_state.ray_orbit_hand_idx == h))) ||
                            (in_detail && (g_state.globe.two_hand_zoom ||
                            (g_state.globe.swiping_carousel && g_state.globe.swipe_hand_idx == h) ||
                            (g_state.globe.pinch_spinning && g_state.globe.spin_hand_idx == h))) ||
                            (in_tokyo && g_state.tokyo.two_hand_manip);
        Vec3 ctrl_pt = v3_lerp(hd.palm_center, hd.pinch_pos, 0.5f);
        Vec3 rel_h   = v3_sub(ctrl_pt, head_p);
        float hz_fwd = fmaxf(0.12f, v3_dot(rel_h, gaze_fwd));
        float hy_up  = v3_dot(rel_h, head_up);
        float tan_v  = hy_up / hz_fwd;
        float v_norm = (tan_v - bot_tan) / (top_tan - bot_tan);
        // Preserve full bottom 1/4 (0.25f) anti-mistrigger deadzone when UI is collapsed!
        float rest_enter = g_state.spatial_ui_expanded ? 0.04f : 0.25f;
        float rest_exit  = g_state.spatial_ui_expanded ? 0.07f : 0.29f;

        if (active_manip) {
            hd.in_rest_zone = false;
        } else if (!hd.in_rest_zone && v_norm < rest_enter) {
            hd.in_rest_zone = true;
        } else if (hd.in_rest_zone && v_norm > rest_exit) {
            hd.in_rest_zone = false;
        }

        float target_fade = hd.in_rest_zone ? 1.0f : 0.0f;
        hd.rest_fade += (target_fade - hd.rest_fade) * fminf(1.0f, dt * 10.0f);

        if (hd.in_rest_zone) {
            hd.just_pinched = false;
            hd.just_released = false;
            hd.just_mid_pinched = false;
            hd.fist_hold = 0.0f;
            hd.open_palm_hold = 0.0f;
            hd.victory_hold = 0.0f;
            hd.thumbs_up_hold = 0.0f;
            hd.fist_recent_timer = 0.0f;
            hd.ray_valid = false;
            hd.ray_hover_btn = -1;
            hd.ray_hover_body = -1;
            hd.ray_hover_toggle = false;
            hd.latched_btn = -1;
            hd.latched_toggle = false;
            hd.latch_timer = 0.0f;
            if (hd.trail_count > 0) hd.trail_count--;
        }
    }

    // ========================================================================
    // Bare-Hand Spatial Control Pipeline (Gated by Rest Deadzone & Scene Mode)
    // ========================================================================
    bool h0_active = g_state.hands[0].tracked && !g_state.hands[0].in_rest_zone;
    bool h1_active = g_state.hands[1].tracked && !g_state.hands[1].in_rest_zone;
    bool h0_pinch  = h0_active && g_state.hands[0].pinching;
    bool h1_pinch  = h1_active && g_state.hands[1].pinching;
    float shell_r  = 0.285f * g_state.orb_scale;

    // A. Left-Palm Holographic Wrist Menu Check (Solar System mode only)
    g_state.wrist_menu_open = false;
    if (in_solar && h0_active && !h0_pinch && !g_state.grab_two_hands &&
        g_state.hands[0].pose == GEST_OPEN_PALM) {
        const HandData& lh = g_state.hands[0];
        Vec3 palm_n = lh.palm_normal;
        Vec3 to_eye = v3_norm(v3_sub(head_p, lh.palm_center));
        float d_eye = v3_dist(head_p, lh.palm_center);
        if (v3_dot(palm_n, to_eye) > 0.52f && d_eye > 0.16f && d_eye < 0.65f) {
            g_state.wrist_menu_open = true;
            Vec3 menu_right = v3_norm(v3_cross(head_up, to_eye));
            Vec3 base = v3_add(lh.palm_center, v3_add(v3_scale(to_eye, 0.048f), v3_scale(head_up, 0.068f)));
            for (int wb = 0; wb < NUM_WRIST_BTNS; ++wb) {
                float ox = ((float)wb - 1.5f) * 0.056f;
                g_state.wrist_btn_pos[wb] = v3_add(base, v3_scale(menu_right, ox));
            }
            if (g_state.banner_hold_timer <= 0.0f) {
                g_state.active_banner_idx = 13;
            }
            if (h1_active && g_state.button_cooldown <= 0.0f) {
                Vec3 rtip = g_state.hands[1].index_tip;
                for (int wb = 0; wb < NUM_WRIST_BTNS; ++wb) {
                    if (v3_dist(rtip, g_state.wrist_btn_pos[wb]) < 0.032f) {
                        g_state.button_cooldown = 0.55f;
                        int map_act[4] = {3, 4, 6, 7}; // Closeup, Meteor, Speed, Reset
                        trigger_action_locked(map_act[wb]);
                        break;
                    }
                }
            }
        }
    }

    // B. Two-Hand Pinch: Seamless Scale (0.30x..5.00x) + Posture-Invariant Twist Yaw + Tilt Pitch!
    if (in_solar && h0_pinch && h1_pinch) {
        Vec3 p0 = g_state.hands[0].pinch_pos;
        Vec3 p1 = g_state.hands[1].pinch_pos;
        float dist = fmaxf(0.045f, v3_dist(p0, p1));
        Vec3 mid = v3_lerp(p0, p1, 0.5f);
        Vec3 d2h = v3_sub(p1, p0);
        float lx = v3_dot(d2h, g_state.anchor_right);
        float ly = v3_dot(d2h, g_state.anchor_up);
        float lz = v3_dot(d2h, v3_scale(g_state.anchor_fwd, -1.0f));
        float cur_angle = atan2f(lz, lx);
        float cur_tilt  = asinf(clampf(ly / dist, -0.92f, 0.92f));

        if (!g_state.grab_two_hands) {
            g_state.grab_two_hands = true;
            g_state.grab_one_hand = false;
            g_state.ray_orbit_dragging = false;
            g_state.two_hand_start_dist = dist;
            g_state.two_hand_start_scale = g_state.orb_scale;
            g_state.two_hand_start_yaw = g_state.orb_yaw;
            g_state.two_hand_start_angle = cur_angle;
            g_state.two_hand_start_pitch = g_state.orb_pitch;
            g_state.two_hand_start_tilt = cur_tilt;
            g_state.two_hand_start_mid = mid;
            g_state.two_hand_start_orb = g_state.orb_pos;
        } else {
            float ratio = dist / g_state.two_hand_start_dist;
            g_state.orb_scale = clampf(g_state.two_hand_start_scale * ratio, 0.30f, 5.00f);
            g_state.orb_pos = v3_add(g_state.two_hand_start_orb, v3_sub(mid, g_state.two_hand_start_mid));
            float d_ang = cur_angle - g_state.two_hand_start_angle;
            if (d_ang >  3.14159265f) d_ang -= 6.2831853f;
            if (d_ang < -3.14159265f) d_ang += 6.2831853f;
            g_state.orb_yaw = g_state.two_hand_start_yaw - d_ang * 1.15f;
            g_state.orb_pitch = clampf(g_state.two_hand_start_pitch + (cur_tilt - g_state.two_hand_start_tilt) * 0.65f,
                                       -1.15f, 1.15f);
        }
        set_banner_locked(4, "双手缩放+扭转旋转", 0.35f);
    } else if (in_tokyo && h0_pinch && h1_pinch) {
        // Intentional Two-Hand Pinch in Tokyo Night: scale (0.55x..2.40x), twist-yaw & reposition hovering city!
        // (All single-hand movements remain 100% free & non-blocking so hands pass directly through skyscrapers!)
        Vec3 p0 = g_state.hands[0].pinch_pos;
        Vec3 p1 = g_state.hands[1].pinch_pos;
        float dist = fmaxf(0.045f, v3_dist(p0, p1));
        Vec3 mid = v3_lerp(p0, p1, 0.5f);
        Vec3 d2h = v3_sub(p1, p0);
        float lx = v3_dot(d2h, g_state.tokyo.right);
        float lz = v3_dot(d2h, v3_scale(g_state.tokyo.fwd, -1.0f));
        float cur_angle = atan2f(lz, lx);

        if (!g_state.tokyo.two_hand_manip) {
            g_state.tokyo.two_hand_manip = true;
            g_state.tokyo.two_hand_start_dist  = dist;
            g_state.tokyo.two_hand_start_scale = g_state.tokyo.scale;
            g_state.tokyo.two_hand_start_yaw   = g_state.tokyo.yaw;
            g_state.tokyo.two_hand_start_angle = cur_angle;
            g_state.tokyo.two_hand_start_mid   = mid;
            g_state.tokyo.two_hand_start_pos   = g_state.tokyo.pos;
        } else {
            float ratio = dist / g_state.tokyo.two_hand_start_dist;
            g_state.tokyo.scale = clampf(g_state.tokyo.two_hand_start_scale * ratio, 0.55f, 2.40f);
            g_state.tokyo.pos   = v3_add(g_state.tokyo.two_hand_start_pos,
                                         v3_sub(mid, g_state.tokyo.two_hand_start_mid));
            float d_ang = cur_angle - g_state.tokyo.two_hand_start_angle;
            if (d_ang >  3.14159265f) d_ang -= 6.2831853f;
            if (d_ang < -3.14159265f) d_ang += 6.2831853f;
            g_state.tokyo.yaw = g_state.tokyo.two_hand_start_yaw - d_ang * 1.15f;
        }
        set_banner_locked(4, "双手缩放+旋转东京立体沙盘", 0.35f);
    } else {
        g_state.grab_two_hands = false;
        g_state.tokyo.two_hand_manip = false;

        // C. Update Far-Field Aiming Rays for Active Hands (Outside Rest Zone)
        Vec3 toggle_pos = get_toggle_tri_world_pos();
        for (int h = 0; h < 2; ++h) {
            HandData& hd = g_state.hands[h];
            hd.ray_valid = false;
            hd.ray_hover_btn = -1;
            hd.ray_hover_body = -1;
            hd.ray_hover_toggle = false;
            if (!hd.tracked || hd.in_rest_zone || !g_state.ray_gesture_enabled) continue;
            if (hd.pose == GEST_FIST || hd.pose == GEST_VICTORY_V || hd.pose == GEST_THUMBS_UP) continue;
            if (h == 0 && g_state.wrist_menu_open) continue;

            if (in_solar && !g_state.spatial_ui_expanded) {
                float d_orb = v3_dist(hd.pinch_pos, g_state.orb_pos);
                bool is_near = (d_orb < shell_r * 1.18f) || (g_state.grab_one_hand && g_state.grab_hand_idx == h);
                if (is_near) continue;
            } else if (in_solar && g_state.grab_one_hand && g_state.grab_hand_idx == h) {
                continue;
            }

            Vec3 shoulder = v3_add(head_p, v3_sub(v3_scale(head_right, (h == 1) ? 0.14f : -0.14f),
                                                  v3_scale(head_up, 0.20f)));
            Vec3 dir_ergo   = v3_norm(v3_sub(hd.pinch_pos, shoulder));
            Vec3 dir_finger = v3_norm(v3_sub(hd.index_tip, hd.wrist));
            Vec3 raw_dir    = v3_norm(v3_add(v3_scale(dir_ergo, 0.72f), v3_scale(dir_finger, 0.28f)));

            // Pre-pinch magnetic stabilization so closing fingers never shifts aim!
            float ray_alpha = (hd.pinch_dist < 0.048f && !hd.pinch_dragged) ? 0.12f : 0.38f;
            hd.ray_origin = hd.pinch_pos;
            hd.ray_dir    = v3_norm(v3_lerp(hd.ray_dir, raw_dir, ray_alpha));
            hd.ray_valid  = true;

            if (hd.latch_timer > 0.0f) {
                hd.latch_timer -= dt;
                if (hd.latch_timer <= 0.0f) {
                    hd.latched_btn = -1;
                    hd.latched_toggle = false;
                }
            }

            float best_t = 1.85f;
            // 1) Ray vs Stationary Upper Triangle UI Toggle (▼ / ▲) — Generous 4.4cm radius!
            {
                float t_tri = intersect_ray_sphere(hd.ray_origin, hd.ray_dir, toggle_pos, 0.044f);
                if (t_tri > 0.0f && t_tri < best_t) {
                    best_t = t_tri;
                    hd.ray_hover_toggle = true;
                }
            }
            // 2) Ray vs Staggered Spatial Buttons (Full-pill 3D rectangular hit test -> zero edge misses!)
            if (g_state.spatial_ui_expanded) {
                for (int btn = 0; btn < NUM_BUTTONS; ++btn) {
                    if (!is_button_visible_in_current_mode(btn)) continue;
                    Vec3 bp = get_button_world_pos(btn);
                    float hw = 0.046f, hh = 0.022f;
                    get_button_hit_extents(btn, &hw, &hh);
                    float t = intersect_ray_ui_pill(hd.ray_origin, hd.ray_dir, bp, head_p, hw, hh);
                    if (t > 0.0f && t < best_t) {
                        best_t = t;
                        hd.ray_hover_toggle = false;
                        hd.ray_hover_btn = btn;
                        hd.ray_hover_body = -1;
                    }
                }
            }

            // 240ms Pre-Pinch Target Latch: locks hovered button right before fingers close to pinch!
            if (hd.ray_hover_toggle || hd.ray_hover_btn >= 0) {
                hd.latched_toggle  = hd.ray_hover_toggle;
                hd.latched_btn     = hd.ray_hover_btn;
                hd.latch_timer     = 0.24f;
                hd.latched_hit_pos = v3_add(hd.ray_origin, v3_scale(hd.ray_dir, best_t));
            } else if (hd.latch_timer > 0.0f && hd.pinch_dist < 0.058f) {
                // Keep target locked during the finger-closing motion of pinching!
                if (hd.latched_toggle) {
                    hd.ray_hover_toggle = true;
                    best_t = v3_dist(hd.ray_origin, hd.latched_hit_pos);
                } else if (g_state.spatial_ui_expanded && hd.latched_btn >= 0 &&
                           is_button_visible_in_current_mode(hd.latched_btn)) {
                    hd.ray_hover_btn = hd.latched_btn;
                    best_t = v3_dist(hd.ray_origin, hd.latched_hit_pos);
                }
            }
            // 3) Ray vs 11 Celestial Bodies (Solar System) OR Neighbor Carousel Planets (Globe Detail)
            if (in_solar && !hd.ray_hover_toggle && hd.ray_hover_btn < 0) {
                for (int b = 0; b < NUM_BODIES; ++b) {
                    float br = fmaxf(kPlanets[b].radius * eff_scale * 2.0f, 0.028f);
                    float t = intersect_ray_sphere(hd.ray_origin, hd.ray_dir, g_state.body_world_pos[b], br);
                    if (t > 0.0f && t < best_t) {
                        best_t = t;
                        hd.ray_hover_body = b;
                    }
                }
            } else if (in_detail && !hd.ray_hover_toggle && hd.ray_hover_btn < 0) {
                for (int s = 0; s < NUM_BODIES; ++s) {
                    if (g_state.globe.enlarged && s == g_state.globe.active_slot) continue;
                    Vec3 sp; float sr = 0.02f, sa = 0.0f;
                    get_carousel_planet_pose(s, g_state.globe.enlarge_blend, &sp, &sr, &sa);
                    if (sa < 0.15f) continue;
                    float t = intersect_ray_sphere(hd.ray_origin, hd.ray_dir, sp, fmaxf(sr * 1.45f, 0.028f));
                    if (t > 0.0f && t < best_t) {
                        best_t = t;
                        hd.ray_hover_body = s; // Stores carousel slot index in Globe Detail mode
                    }
                }
            } else if (in_launch && !g_state.launch.launch_authorized && !hd.ray_hover_toggle && hd.ray_hover_btn < 0) {
                for (int k = 0; k < 3; ++k) {
                    Vec3 cbp = get_launch_check_btn_world_pos(k, m_launch_cockpit);
                    float t = intersect_ray_ui_pill(hd.ray_origin, hd.ray_dir, cbp, head_p, 0.072f, 0.032f);
                    if (t > 0.0f && t < best_t) {
                        best_t = t;
                        hd.ray_hover_body = k; // Stores pre-flight check button index [0..2]
                        g_state.launch.hover_check_btn = k;
                    }
                }
            }
            hd.ray_end = v3_add(hd.ray_origin, v3_scale(hd.ray_dir, best_t));
            if (in_solar && g_state.banner_hold_timer <= 0.0f &&
                (hd.ray_hover_toggle || hd.ray_hover_btn >= 0 || hd.ray_hover_body >= 0)) {
                g_state.active_banner_idx = 1;
            }
        }

        // D. Single-Hand Pinch: UI Toggle / Spatial Button / Grab / Orbit Drag / Globe Detail Control
        int pinch_idx = h1_pinch ? 1 : (h0_pinch ? 0 : -1);
        if (pinch_idx >= 0) {
            HandData& ph = g_state.hands[pinch_idx];
            float d_orb = v3_dist(ph.pinch_pos, g_state.orb_pos);

            if (ph.just_pinched) {
                if (ph.ray_valid && ph.ray_hover_toggle && g_state.button_cooldown <= 0.0f) {
                    g_state.button_cooldown = 0.45f;
                    ph.latched_toggle = false;
                    ph.latched_btn = -1;
                    ph.latch_timer = 0.0f;
                    trigger_action_locked(10); // Expand / Collapse 3D UI
                } else if (g_state.spatial_ui_expanded && ph.ray_valid && ph.ray_hover_btn >= 0 && g_state.button_cooldown <= 0.0f) {
                    int clicked_btn = ph.ray_hover_btn;
                    g_state.button_cooldown = 0.48f;
                    ph.latched_toggle = false;
                    ph.latched_btn = -1;
                    ph.latch_timer = 0.0f;
                    trigger_action_locked(button_idx_to_action_id(clicked_btn));

                } else if (in_launch && !g_state.launch.launch_authorized &&
                           ph.ray_valid && ph.ray_hover_body >= 0 && ph.ray_hover_body < 3 &&
                           g_state.button_cooldown <= 0.0f) {
                    g_state.button_cooldown = 0.40f;
                    confirm_launch_check_item_locked(ph.ray_hover_body);
                } else if (in_detail) {
                    Vec3 p_off = world_to_anchor_offset(ph.pinch_pos);
                    g_state.ray_click_candidate_body = ph.ray_valid ? ph.ray_hover_body : -1;
                    bool in_dock_zone = (p_off.y < -0.055f && p_off.x > -0.06f);
                    if (!g_state.globe.enlarged || in_dock_zone || g_state.ray_click_candidate_body >= 0) {
                        g_state.globe.swiping_carousel = true;
                        g_state.globe.swipe_hand_idx = pinch_idx;
                        g_state.globe.swipe_last_rx = p_off.x;
                        g_state.globe.pinch_spinning = false;
                    } else {
                        g_state.globe.pinch_spinning = true;
                        g_state.globe.spin_hand_idx = pinch_idx;
                        g_state.globe.spin_last_local = p_off;
                        g_state.globe.swiping_carousel = false;
                    }
                } else if (in_solar && d_orb < shell_r * 1.24f) {
                    g_state.grab_one_hand = true;
                    g_state.grab_hand_idx = pinch_idx;
                    g_state.grab_offset = v3_sub(g_state.orb_pos, ph.pinch_pos);
                } else if (in_solar) {
                    g_state.ray_orbit_dragging = true;
                    g_state.ray_orbit_hand_idx = pinch_idx;
                    g_state.ray_orbit_last_pt = ph.pinch_pos;
                    g_state.ray_click_candidate_body = ph.ray_valid ? ph.ray_hover_body : -1;
                }
            } else if (in_detail && g_state.globe.swiping_carousel && g_state.globe.swipe_hand_idx == pinch_idx) {
                Vec3 p_off = world_to_anchor_offset(ph.pinch_pos);
                float drx = p_off.x - g_state.globe.swipe_last_rx;
                g_state.globe.swipe_last_rx = p_off.x;
                if (ph.pinch_dragged) {
                    g_state.globe.enlarged = false;
                    g_state.globe.dwell_sec = 0.0f;
                    float d_slot = -drx / 0.082f;
                    g_state.globe.carousel_pos = clampf(g_state.globe.carousel_pos + d_slot, -0.35f, (float)(NUM_BODIES - 1) + 0.35f);
                    g_state.globe.carousel_vel = clampf((d_slot / fmaxf(0.005f, dt)) * 0.65f, -9.0f, 9.0f);
                }
            } else if (in_detail && g_state.globe.pinch_spinning && g_state.globe.spin_hand_idx == pinch_idx) {
                Vec3 p_off = world_to_anchor_offset(ph.pinch_pos);
                Vec3 dp = v3_sub(p_off, g_state.globe.spin_last_local);
                g_state.globe.spin_last_local = p_off;
                if (ph.pinch_dragged) {
                    float hero_r = get_globe_hero_radius(g_state.selected_body, g_state.globe.globe_scale);
                    float gain = 0.56f / (fmaxf(hero_r, 0.06f) * fmaxf(0.005f, dt));
                    Vec3 omega_p = {
                        clampf(-dp.y * gain, -7.5f, 7.5f),
                        clampf( dp.x * gain, -7.5f, 7.5f),
                        0.0f
                    };
                    g_state.globe.globe_ang_vel = v3_lerp(g_state.globe.globe_ang_vel, omega_p, 0.62f);
                    g_state.globe.touch_glow = 0.85f;
                }
            } else if (in_solar && g_state.grab_one_hand && g_state.grab_hand_idx == pinch_idx) {
                Vec3 target_p = v3_add(ph.pinch_pos, g_state.grab_offset);
                Vec3 next_orb = v3_lerp(g_state.orb_pos, target_p, fminf(1.0f, dt * 16.0f));
                g_state.orb_pos = next_orb;
                set_banner_locked(2, "近距捏合移动球体", 0.30f);
            } else if (in_solar && g_state.ray_orbit_dragging && g_state.ray_orbit_hand_idx == pinch_idx) {
                Vec3 delta = v3_sub(ph.pinch_pos, g_state.ray_orbit_last_pt);
                g_state.ray_orbit_last_pt = ph.pinch_pos;
                if (ph.pinch_dragged) {
                    float dx_head = v3_dot(delta, head_right);
                    float dy_head = v3_dot(delta, head_up);
                    g_state.orb_yaw   += dx_head * 5.2f;
                    g_state.orb_pitch = clampf(g_state.orb_pitch - dy_head * 4.2f, -1.15f, 1.15f);
                    g_state.vel_yaw   = (dx_head / fmaxf(0.005f, dt)) * 1.8f;
                    g_state.vel_pitch = (-dy_head / fmaxf(0.005f, dt)) * 1.4f;
                    set_banner_locked(3, "远距捏合旋转星系", 0.30f);
                }
            }
        } else {
            if (in_detail) {
                for (int h = 0; h < 2; ++h) {
                    HandData& hd = g_state.hands[h];
                    if (hd.just_released && !hd.pinch_dragged && hd.pinch_hold_sec < 0.45f &&
                        g_state.ray_click_candidate_body >= 0 && g_state.ray_click_candidate_body < NUM_BODIES) {
                        int tapped_slot = g_state.ray_click_candidate_body;
                        if (tapped_slot != g_state.globe.active_slot) {
                            reset_globe_for_slot_locked(tapped_slot, true);
                            g_state.globe.carousel_vel = ((float)tapped_slot - g_state.globe.carousel_pos) * 4.2f;
                            g_state.pending_event_type = 1;
                            g_state.pending_event_arg = g_state.selected_body;
                        }
                    }
                }
                g_state.globe.swiping_carousel = false;
                g_state.globe.swipe_hand_idx = -1;
                g_state.globe.pinch_spinning = false;
                g_state.globe.spin_hand_idx = -1;
            }
            if (in_solar) {
                for (int h = 0; h < 2; ++h) {
                    HandData& hd = g_state.hands[h];
                    if (hd.just_released && g_state.ray_orbit_dragging && g_state.ray_orbit_hand_idx == h) {
                        if (!hd.pinch_dragged && hd.pinch_hold_sec < 0.45f && g_state.ray_click_candidate_body >= 0) {
                            int b = g_state.ray_click_candidate_body;
                            bool double_tap = (g_state.real_time - hd.last_pinch_tap_time) < 0.50f;
                            hd.last_pinch_tap_time = g_state.real_time;
                            if (b == 10) {
                                // Single pinch-click on 3D Moon enters Lunar Surface!
                                enter_lunar_surface_locked();
                            } else if (b == 3 && double_tap) {
                                // Double-pinch on 3D Earth enters Reclined Spacecraft Launch Cockpit!
                                enter_earth_launch_locked();
                            } else if (g_state.selected_body == b || double_tap) {
                                g_state.focus_planet_mode = !g_state.focus_planet_mode;
                                set_banner_locked(10, g_state.focus_planet_mode ? "行星微距特写开启" : "返回全景视野", 1.8f);
                                g_state.selected_body = b;
                                g_state.body_boost[b] = 1.0f;
                                g_state.pending_event_type = 1;
                                g_state.pending_event_arg = b;
                            } else {
                                g_state.selected_body = b;
                                g_state.body_boost[b] = 1.0f;
                                g_state.pending_event_type = 1;
                                g_state.pending_event_arg = b;
                            }
                        }
                    }
                }
            }
            g_state.grab_one_hand = false;
            g_state.grab_hand_idx = -1;
            g_state.ray_orbit_dragging = false;
            g_state.ray_orbit_hand_idx = -1;
            g_state.ray_click_candidate_body = -1;
        }
    }

    // D2. Globe Detail Mode: Direct Bare-Hand 3D Globe Spinning + Open-Hand Carousel Swiping + 1.0s Dwell!
    if (in_detail) {
        for (int i = 0; i < NUM_BODIES; ++i) {
            g_state.spin_angles[i] += kPlanets[i].spin_speed * 0.45f * dt;
        }

        // Two-hand pinch zoom on the Hero Globe (0.65x .. 1.65x)
        if (g_state.globe.enlarged && h0_pinch && h1_pinch) {
            float dist = fmaxf(0.045f, v3_dist(g_state.hands[0].pinch_pos, g_state.hands[1].pinch_pos));
            if (!g_state.globe.two_hand_zoom) {
                g_state.globe.two_hand_zoom = true;
                g_state.globe.two_hand_start_dist = dist;
                g_state.globe.two_hand_start_scale = g_state.globe.globe_scale;
            } else {
                g_state.globe.globe_scale = clampf(
                    g_state.globe.two_hand_start_scale * (dist / g_state.globe.two_hand_start_dist),
                    0.65f, 1.65f);
            }
        } else {
            g_state.globe.two_hand_zoom = false;
        }

        Vec3 hero_c; float hero_r = 0.095f, hero_a = 1.0f;
        get_carousel_planet_pose(g_state.globe.active_slot, g_state.globe.enlarge_blend, &hero_c, &hero_r, &hero_a);

        bool hand_touching_globe = false;
        if (!g_state.spatial_ui_expanded && !g_state.globe.two_hand_zoom) {
            for (int h = 0; h < 2; ++h) {
                const HandData& hd = g_state.hands[h];
                if (!hd.tracked || hd.in_rest_zone) continue;

                // 1) Direct Physical 3D Globe Touch / Stroke (like spinning a real physical desk globe!)
                if (g_state.globe.enlarge_blend > 0.45f && !g_state.globe.swiping_carousel) {
                    float d_idx  = v3_dist(hd.index_tip,  hero_c);
                    float d_mid  = v3_dist(hd.middle_tip, hero_c);
                    float d_palm = v3_dist(hd.palm_center, hero_c);
                    Vec3 contact_p = hd.index_tip;
                    Vec3 contact_v = hd.index_vel;
                    float best_d = d_idx;
                    if (d_mid < best_d)  { best_d = d_mid;  contact_p = hd.middle_tip; contact_v = hd.index_vel; }
                    if (d_palm < best_d) { best_d = d_palm; contact_p = hd.palm_center; contact_v = hd.palm_vel; }

                    if (best_d < hero_r * 1.48f) {
                        hand_touching_globe = true;
                        g_state.globe.touch_glow = 1.0f;
                        Vec3 r_loc = world_to_anchor_dir(v3_sub(contact_p, hero_c));
                        Vec3 v_loc = world_to_anchor_dir(contact_v);
                        Vec3 n_hat = v3_norm(r_loc);
                        Vec3 v_tan = v3_sub(v_loc, v3_scale(n_hat, v3_dot(v_loc, n_hat)));
                        float denom = fmaxf(v3_dot(r_loc, r_loc), hero_r * hero_r * 0.68f);
                        Vec3 omega = v3_scale(v3_cross(r_loc, v_tan), 1.25f / denom);
                        float om_len = v3_len(omega);
                        if (om_len > 8.2f) omega = v3_scale(omega, 8.2f / om_len);
                        g_state.globe.globe_ang_vel = v3_lerp(g_state.globe.globe_ang_vel, omega, fminf(1.0f, dt * 22.0f));
                        continue;
                    }
                }

                // 2) Pinchless Open-Hand / Finger Horizontal Carousel Slide & Flick!
                if (!hd.pinching && !g_state.globe.pinch_spinning) {
                    Vec3 h_off = world_to_anchor_offset(hd.palm_center);
                    Vec3 v_off = world_to_anchor_dir(hd.palm_vel);
                    bool in_selector_band = (!g_state.globe.enlarged) || (h_off.y < -0.055f && h_off.x > -0.08f);

                    if (in_selector_band && fabsf(h_off.z) < 0.16f &&
                        fabsf(v_off.x) > 0.18f && fabsf(v_off.x) > fabsf(v_off.y) * 1.28f) {
                        g_state.globe.enlarged = false;
                        g_state.globe.dwell_sec = 0.0f;
                        g_state.globe.carousel_vel = clampf(-v_off.x * 5.0f, -8.5f, 8.5f);
                    } else if (in_selector_band && (hd.pose == GEST_OPEN_PALM || hd.pose == GEST_POINTING) &&
                               fabsf(v_off.x) > 0.48f && fabsf(v_off.x) > fabsf(v_off.y) * 1.45f &&
                               g_state.wave_cooldown <= 0.0f) {
                        g_state.wave_cooldown = 0.34f;
                        select_body_delta_locked((v_off.x < 0.0f) ? 1 : -1);
                    }
                }
            }
        }

        // 3) Carousel Inertial Glide + Magnetic Slot Snap + Exact 1.0-Second Auto-Enlarge Timer!
        if (!g_state.globe.swiping_carousel) {
            g_state.globe.carousel_pos += g_state.globe.carousel_vel * dt;
            g_state.globe.carousel_vel *= powf(0.035f, dt);
            int nearest = (int)floorf(clampf(g_state.globe.carousel_pos, 0.0f, (float)(NUM_BODIES - 1)) + 0.5f);
            if (fabsf(g_state.globe.carousel_vel) < 2.2f) {
                g_state.globe.carousel_pos += ((float)nearest - g_state.globe.carousel_pos) * fminf(1.0f, dt * 9.5f);
            }
            g_state.globe.carousel_pos = clampf(g_state.globe.carousel_pos, -0.35f, (float)(NUM_BODIES - 1) + 0.35f);
        }

        int cur_slot = (int)floorf(clampf(g_state.globe.carousel_pos, 0.0f, (float)(NUM_BODIES - 1)) + 0.5f);
        if (cur_slot != g_state.globe.active_slot) {
            reset_globe_for_slot_locked(cur_slot, true);
            g_state.pending_event_type = 1;
            g_state.pending_event_arg = g_state.selected_body;
        }

        bool settled = !g_state.globe.swiping_carousel &&
                       (fabsf(g_state.globe.carousel_vel) < 0.32f) &&
                       (fabsf(g_state.globe.carousel_pos - (float)g_state.globe.active_slot) < 0.18f);
        if (!g_state.globe.enlarged) {
            if (settled) {
                g_state.globe.dwell_sec += dt;
                if (g_state.globe.dwell_sec >= 1.0f) {
                    g_state.globe.dwell_sec = 1.0f;
                    g_state.globe.enlarged = true;
                    g_state.pending_event_type = 8; // Subtle haptic tick as planet enlarges!
                    g_state.pending_event_arg = 20;
                }
            } else {
                g_state.globe.dwell_sec = fmaxf(0.0f, g_state.globe.dwell_sec - dt * 3.5f);
            }
        }

        float target_eb = g_state.globe.enlarged ? 1.0f : 0.0f;
        g_state.globe.enlarge_blend += (target_eb - g_state.globe.enlarge_blend) * fminf(1.0f, dt * 5.8f);

        // 4) Integrate 3D Quaternion Globe Rotation & Smooth Brass-Bearing Rotational Inertia
        float w_len = v3_len(g_state.globe.globe_ang_vel);
        if (w_len > 1e-5f) {
            Quat dq = quat_from_axis_angle(v3_scale(g_state.globe.globe_ang_vel, 1.0f / w_len), w_len * dt);
            g_state.globe.globe_rot = quat_norm(quat_mul(dq, g_state.globe.globe_rot));
        }
        if (!hand_touching_globe && !g_state.globe.pinch_spinning) {
            Vec3 idle_w = {0.0f, (g_state.selected_body == 2 || g_state.selected_body == 7) ? -0.048f : 0.052f, 0.0f};
            g_state.globe.globe_ang_vel = v3_lerp(idle_w, g_state.globe.globe_ang_vel, powf(0.32f, dt));
        }
        g_state.globe.touch_glow *= powf(0.08f, dt);
    }

    // E. Symbolic & Dynamic Bare-Hand Gestures (Per-Hand, Gated by Rest Deadzone)
    for (int h = 0; h < 2; ++h) {
        HandData& hd = g_state.hands[h];
        if (!hd.tracked) {
            hd.trail_count = 0;
            continue;
        }
        if (hd.in_rest_zone) {
            continue;
        }

        // 👍 Thumbs-Up -> Works in ALL 3 modes (re-anchors horizon/cockpit without stopping music!)
        if (hd.pose == GEST_THUMBS_UP && hd.thumbs_up_hold > 0.42f && g_state.gesture_cooldown <= 0.0f) {
            hd.thumbs_up_hold = -1.0f;
            g_state.gesture_cooldown = 1.25f;
            trigger_action_locked(7);
            g_state.pending_event_type = !in_solar ? 8 : 6;
            g_state.pending_event_arg = 3;
        }

        if (!in_solar) {
            if (hd.trail_count > 0) hd.trail_count--;
            continue;
        }

        // 1) 👌 Middle-Finger + Thumb Pinch -> Cycle Time Speed
        if (hd.just_mid_pinched && g_state.gesture_cooldown <= 0.0f) {
            g_state.gesture_cooldown = 0.55f;
            trigger_action_locked(6);
            g_state.pending_event_type = 6;
            g_state.pending_event_arg = 2;
        }

        // 2) ✊ Steady True-Fist Hold -> Gravity Collapse (Gather Solar System into Palm)
        if (hd.pose == GEST_FIST && !hd.fist_rearm_needed && hd.fist_hold > 0.48f &&
            v3_len(hd.palm_vel) < 0.40f && !g_state.gathered &&
            g_state.gather_lock_timer <= 0.0f && g_state.gesture_cooldown <= 0.0f) {
            g_state.gathered = true;
            g_state.gather_lock_timer = 1.05f;
            hd.fist_rearm_needed = true;
            g_state.gesture_cooldown = 0.65f;
            g_state.pending_event_type = 6;
            g_state.pending_event_arg = 1;
            set_banner_locked(5, "握拳引力坍缩!", 2.0f);
        }

        // 3) 🖐 Natural Open-Palm Expand (Expands Solar System cleanly without Solar Flare)
        if (hd.pose == GEST_OPEN_PALM) {
            bool fist_burst = (hd.fist_recent_timer > 0.05f);
            if (g_state.gathered && g_state.gather_lock_timer <= 0.0f &&
                (hd.open_palm_hold > 0.18f || fist_burst)) {
                g_state.gathered = false;
                g_state.gather_lock_timer = 1.25f;
                hd.fist_recent_timer = 0.0f;
                g_state.gesture_cooldown = 0.70f;
                if (fist_burst) spawn_meteor_shower_locked();
                g_state.pending_event_type = 6;
                g_state.pending_event_arg = 4;
                set_banner_locked(6, fist_burst ? "张开手掌 · 星系展开与流星风暴!" : "张开手掌 · 星系展开!", 2.2f);
            }
        }

        // 4) ✌️ Victory "V" Sign -> Toggle 9-Planet Cosmic Alignment!
        if (hd.pose == GEST_VICTORY_V && hd.victory_hold > 0.38f && g_state.gesture_cooldown <= 0.0f) {
            hd.victory_hold = -1.0f;
            g_state.gesture_cooldown = 1.25f;
            trigger_action_locked(2);
            g_state.pending_event_type = 6;
            g_state.pending_event_arg = 5;
        }

        // 6) 👋 Horizontal Air Wave (Left / Right) -> Switch Selected Planet!
        if (hd.pose == GEST_OPEN_PALM && !g_state.grab_one_hand && !g_state.grab_two_hands &&
            g_state.wave_cooldown <= 0.0f) {
            float vx_h = v3_dot(hd.palm_vel, head_right);
            float vy_h = v3_dot(hd.palm_vel, head_up);
            float d_orb = v3_dist(hd.palm_center, g_state.orb_pos);
            if (d_orb > shell_r * 0.95f && fabsf(vx_h) > 0.64f && fabsf(vx_h) > fabsf(vy_h) * 1.55f) {
                g_state.wave_cooldown = 0.55f;
                select_body_delta_locked((vx_h > 0.0f) ? 1 : -1);
                set_banner_locked(8, "挥手切换星球!", 1.6f);
            } else if (d_orb < shell_r * 1.15f && v3_len(hd.palm_vel) > 0.28f) {
                g_state.vel_yaw   += vx_h * 3.2f * dt * 12.0f;
                g_state.vel_pitch -= vy_h * 2.2f * dt * 12.0f;
            }
        }

        // 7) ☝️ Index-Pointing Star-Trail & Gravity Comet Spawner!
        if (hd.pose == GEST_POINTING) {
            int nlen = (hd.trail_count < TRAIL_LEN) ? (hd.trail_count + 1) : TRAIL_LEN;
            for (int t = nlen - 1; t > 0; --t) {
                hd.trail_pts[t] = hd.trail_pts[t - 1];
            }
            hd.trail_pts[0] = hd.index_tip;
            hd.trail_count = nlen;

            float ispd = v3_len(hd.index_vel);
            if (ispd > 0.46f && g_state.comet_cooldown <= 0.0f) {
                g_state.comet_cooldown = 0.28f;
                Vec3 lp = mat4_transform_point(m_orb_inv, hd.index_tip);
                lp = v3_scale(v3_sub(lp, g_state.focus_offset_local), 1.0f / fmaxf(0.2f, eff_scale));
                if (v3_len(lp) > 0.42f) {
                    lp = v3_scale(v3_norm(lp), 0.34f);
                }
                Vec3 lv_world = v3_norm(hd.index_vel);
                Vec3 to_sun   = v3_norm(v3_sub(g_state.body_world_pos[0], hd.index_tip));
                Vec3 launch_w = v3_norm(v3_add(v3_scale(lv_world, 0.55f), v3_scale(to_sun, 0.45f)));
                Vec3 lv_local = v3_scale(mat4_transform_dir(m_orb_inv, launch_w), 0.34f);
                spawn_comet_local_locked(lp, lv_local,
                                         1.0f,
                                         (h == 0) ? 0.92f : 0.84f,
                                         (h == 0) ? 0.74f : 0.46f);
                g_state.pending_event_type = 5;
                g_state.pending_event_arg = h;
                set_banner_locked(9, "食指发射引力彗星!", 1.6f);
            }
        } else if (hd.trail_count > 0) {
            hd.trail_count--;
        }
    }

    // F. Near-Field Shell Ripples, Direct Planet Poke, Toggle Poke & Widely-Spaced 3D Button Poke
    Vec3 toggle_tri_pos = get_toggle_tri_world_pos();
    for (int h = 0; h < 2; ++h) {
        g_state.ripple_strength[h] *= powf(0.08f, dt);

        Vec3 tip = {0, 0, 0};
        Vec3 tip2 = {0, 0, 0};
        bool active_tip = false;

        if (g_state.hands[h].tracked && !g_state.hands[h].in_rest_zone) {
            tip = g_state.hands[h].index_tip;
            tip2 = g_state.hands[h].middle_tip;
            active_tip = true;
        } else if (h == 1 && g_state.touch_active) {
            tip = tip2 = g_state.touch_tip_world;
            active_tip = true;
        }

        if (!active_tip) {
            g_state.hand_inside_orb[h] = false;
            continue;
        }

        if (in_solar) {
            float dist_center = v3_dist(tip, g_state.orb_pos);
            bool inside_now = (dist_center < shell_r);
            if (fabsf(dist_center - shell_r) < 0.055f * g_state.orb_scale || inside_now != g_state.hand_inside_orb[h]) {
                Vec3 dir = v3_norm(v3_sub(tip, g_state.orb_pos));
                g_state.ripple_pos[h] = v3_add(g_state.orb_pos, v3_scale(dir, shell_r));
                g_state.ripple_strength[h] = 1.0f;
                if (inside_now && !g_state.hand_inside_orb[h] && g_state.last_touch_cooldown <= 0.0f) {
                    g_state.pending_event_type = 3;
                    g_state.pending_event_arg = h;
                    g_state.last_touch_cooldown = 0.28f;
                }
            }
            g_state.hand_inside_orb[h] = inside_now;

            for (int b = 0; b < NUM_BODIES; ++b) {
                float body_r = kPlanets[b].radius * eff_scale;
                float hit_r = fmaxf(body_r * 1.65f, 0.026f);
                if (v3_dist(tip, g_state.body_world_pos[b]) < hit_r ||
                    v3_dist(tip2, g_state.body_world_pos[b]) < hit_r) {
                    g_state.body_boost[b] = 1.0f;
                    if (g_state.selected_body != b || g_state.last_touch_cooldown <= 0.0f) {
                        g_state.selected_body = b;
                        g_state.last_touch_cooldown = 0.35f;
                        g_state.pending_event_type = 1;
                        g_state.pending_event_arg = b;
                    }
                }
            }
        } else if (in_detail && !g_state.spatial_ui_expanded && g_state.last_touch_cooldown <= 0.0f) {
            for (int s = 0; s < NUM_BODIES; ++s) {
                if (s == g_state.globe.active_slot) continue;
                Vec3 sp; float sr = 0.02f, sa = 0.0f;
                get_carousel_planet_pose(s, g_state.globe.enlarge_blend, &sp, &sr, &sa);
                if (sa < 0.25f) continue;
                float hit_r = fmaxf(sr * 1.45f, 0.026f);
                if (v3_dist(tip, sp) < hit_r || v3_dist(tip2, sp) < hit_r) {
                    g_state.last_touch_cooldown = 0.42f;
                    reset_globe_for_slot_locked(s, true);
                    g_state.globe.carousel_vel = ((float)s - g_state.globe.carousel_pos) * 4.0f;
                    g_state.pending_event_type = 1;
                    g_state.pending_event_arg = g_state.selected_body;
                    break;
                }
            }
        } else if (in_launch && !g_state.launch.launch_authorized && !g_state.spatial_ui_expanded &&
                   g_state.button_cooldown <= 0.0f) {
            for (int k = 0; k < 3; ++k) {
                Vec3 cbp = get_launch_check_btn_world_pos(k, m_launch_cockpit);
                if (check_poke_ui_pill(tip, cbp, head_p, 0.074f, 0.034f) ||
                    check_poke_ui_pill(tip2, cbp, head_p, 0.074f, 0.034f)) {
                    g_state.button_cooldown = 0.42f;
                    confirm_launch_check_item_locked(k);
                    break;
                }
            }
        }

        if (g_state.button_cooldown <= 0.0f) {
            if (v3_dist(tip, toggle_tri_pos) < 0.044f) {
                g_state.button_cooldown = 0.48f;
                trigger_action_locked(10);

            } else if (g_state.spatial_ui_expanded) {
                for (int btn = 0; btn < NUM_BUTTONS; ++btn) {
                    if (!is_button_visible_in_current_mode(btn)) continue;
                    Vec3 bp = get_button_world_pos(btn);
                    float hw = 0.046f, hh = 0.022f;
                    get_button_hit_extents(btn, &hw, &hh);
                    if (check_poke_ui_pill(tip, bp, head_p, hw, hh)) {
                        g_state.button_cooldown = 0.50f;
                        trigger_action_locked(button_idx_to_action_id(btn));
                        break;
                    }
                }
            }
        }
    }

    if (g_nr.perception_active) {
        const char* l_st = !g_state.hands[0].tracked ? "--" : (g_state.hands[0].in_rest_zone ? "左静息" : "左在线");
        const char* r_st = !g_state.hands[1].tracked ? "--" : (g_state.hands[1].in_rest_zone ? "右静息" : "右在线");
        if (on_moon) {
            if (g_state.lunar_render_mode == 1) {
                snprintf(g_state.status_line, sizeof(g_state.status_line),
                         "⚡初始省电月表 (%u帧) | 4万面低功耗模式 | 手势:%s/%s",
                         g_state.head_pose_frames, l_st, r_st);
            } else if (g_state.lunar_render_mode == 2) {
                char sp_lbl[96] = "3DGS就绪";
                pthread_mutex_lock(&g_splat_mutex);
                if (g_splat_scene) snprintf(sp_lbl, sizeof(sp_lbl), "%s", g_splat_scene->label);
                pthread_mutex_unlock(&g_splat_mutex);
                snprintf(g_state.status_line, sizeof(g_state.status_line),
                         "✨外部3DGS (%u帧) | %s | %.2fx | 手势:%s/%s",
                         g_state.head_pose_frames, sp_lbl, g_state.splat_user_scale, l_st, r_st);
            } else {
                snprintf(g_state.status_line, sizeof(g_state.status_line),
                         "🌕静海软月壤 (%u帧) | 平整松软无碎石·仰望璀璨银河 | 手势:%s/%s",
                         g_state.head_pose_frames, l_st, r_st);
            }
        } else if (in_detail) {
            snprintf(g_state.status_line, sizeof(g_state.status_line),
                     "🪐详细模式 (%u帧) | %s | %s (%.2fs) | 手势:%s/%s",
                     g_state.head_pose_frames,
                     kPlanets[g_state.selected_body].name_zh,
                     g_state.globe.enlarged ? "已放大·可手拨地球仪" : "滑动选星中",
                     g_state.globe.dwell_sec,
                     l_st, r_st);
        } else if (in_launch) {
            int chk_cnt = ((g_state.launch.checklist_mask & 1) ? 1 : 0) +
                          ((g_state.launch.checklist_mask & 2) ? 1 : 0) +
                          ((g_state.launch.checklist_mask & 4) ? 1 : 0);
            if (!g_state.launch.launch_authorized) {
                snprintf(g_state.status_line, sizeof(g_state.status_line),
                         "🌍地球座舱 | 起飞前检查 [%d/3] 待确认 | 手势:%s/%s",
                         chk_cnt, l_st, r_st);
            } else {
                snprintf(g_state.status_line, sizeof(g_state.status_line),
                         "🚀发射同步 T+%.1fs | 高:%.0fm | 红光:%.0f%% | 震:%.0f%% | 手势:%s/%s",
                         g_state.launch.sync_sec,
                         g_state.launch.ship_alt_m,
                         g_state.launch.red_burst * 100.0f,
                         g_state.launch.shake_amp * 100.0f,
                         l_st, r_st);
            }
        } else if (in_tokyo) {
            snprintf(g_state.status_line, sizeof(g_state.status_line),
                     "🗼东京夜景 6DoF (%u帧) | %.2fx · 伸手可直接穿过摩天大楼 | 手势:%s/%s",
                     g_state.head_pose_frames,
                     g_state.tokyo.scale,
                     l_st, r_st);
        } else {
            snprintf(g_state.status_line, sizeof(g_state.status_line),
                     "6DoF (%u帧) | 手势:%s (%s/%s) | 目标:%s | %.2fx",
                     g_state.head_pose_frames,
                     g_state.last_gesture_label,
                     l_st,
                     r_st,
                     kPlanets[g_state.selected_body].name_zh,
                     g_state.orb_scale);
        }
    }

    pthread_mutex_unlock(&g_state.lock);
}

// ============================================================================
// 7. Per-Eye Stereo 3D Renderer (3840x1080 @ 72Hz Pure Realistic Celestial AR)
// ============================================================================
static void draw_dust_points(const float* vp, const Vec3* pts, int count,
                             float pt_size, float r, float g, float b, float a) {
    if (count < 1 || !g_dyn_line_vbo) return;
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, g_dyn_line_vbo);
    glBufferData(GL_ARRAY_BUFFER, count * sizeof(Vec3), pts, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vec3), (void*)0);
    glUniformMatrix4fv(glGetUniformLocation(g_prog_solid, "uMVP"), 1, GL_FALSE, vp);
    glUniform1i(glGetUniformLocation(g_prog_solid, "uIsPoint"), 1);
    glUniform1f(glGetUniformLocation(g_prog_solid, "uPointSize"), pt_size);
    glUniform4f(glGetUniformLocation(g_prog_solid, "uColor"), r, g, b, a);
    glDrawArrays(GL_POINTS, 0, count);
    glDisableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// Emits watertight 3D sculpted anatomical hand volume (sleek oval wrist cuff + cupped 3D palm +
// cushioned thumb thenar muscle pad + 5 tapered articulated fingers + rounded knuckle/tip caps).
// Called identically in Depth-Envelope Pass 1 (GL_LESS) & Subsurface Starlight-Pearl Pass 2 (GL_EQUAL)
// so overlapping primitives fuse into a single seamless translucent 3D hand with 0% internal seams!
static void emit_sculpted_hand_geometry(const HandData& hd) {
    float s = clampf(hd.hand_span / 0.085f, 0.78f, 1.24f);
    Vec3 W = hd.cjoints[0];
    Vec3 along = v3_norm(v3_sub(hd.cjoints[9], W));
    Vec3 across = v3_norm(v3_sub(hd.cjoints[17], hd.cjoints[5]));
    Vec3 pnorm = hd.palm_normal;

    Vec3 W_base = v3_add(W, v3_scale(along, 0.005f * s));
    const float w_off[4] = {-0.020f, -0.007f, 0.007f, 0.020f};
    const float w_rad[4] = { 0.0094f * s, 0.0102f * s, 0.0100f * s, 0.0092f * s};
    const float c_rad[4] = { 0.0086f * s, 0.0093f * s, 0.0091f * s, 0.0084f * s};
    Vec3 W_col[4], C_col[4];
    for (int k = 0; k < 4; ++k) {
        W_col[k] = v3_add(W_base, v3_scale(across, w_off[k] * s));
        C_col[k] = v3_sub(W_col[k], v3_scale(along, 0.019f * s));
    }

    const Vec3 mcp[4] = {hd.cjoints[5], hd.cjoints[9], hd.cjoints[13], hd.cjoints[17]};
    const float mcp_rad[4] = {0.0085f * s, 0.0088f * s, 0.0082f * s, 0.0073f * s};

    auto draw_bone = [&](Vec3 a, Vec3 b, float r0, float r1) {
        float m_seg[16];
        float len = mat4_from_segment(m_seg, a, b);
        if (len < 1e-4f) return;
        glUniformMatrix4fv(g_hand_u.model, 1, GL_FALSE, m_seg);
        glUniform3f(g_hand_u.bone_params, r0, r1, len);
        glDrawElements(GL_TRIANGLES, g_cyl_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
    };

    glBindVertexArray(g_cyl_mesh.vao);
    glUniform1i(g_hand_u.is_bone, 1);

    const bool lite_hand = g_state.perf_lite_mode;

    // 1. Sleek oval wrist cuff & carpal base
    for (int k = 0; k < 4; ++k) {
        draw_bone(C_col[k], W_col[k], c_rad[k], w_rad[k]);
        if (k < 3) {
            if (!lite_hand) draw_bone(C_col[k], C_col[k + 1], c_rad[k], c_rad[k + 1]);
            draw_bone(W_col[k], W_col[k + 1], w_rad[k], w_rad[k + 1]);
        }
    }

    // 2. 4 Primary Metacarpal Columns + 3 Inter-Metacarpal Web Columns (with anatomical finger valleys)
    if (lite_hand) {
        for (int k = 0; k < 4; ++k) {
            draw_bone(W_col[k], mcp[k], w_rad[k], mcp_rad[k]);
        }
        for (int k = 0; k < 3; ++k) {
            Vec3 w_mid = v3_lerp(W_col[k], W_col[k + 1], 0.5f);
            Vec3 m_web = v3_sub(v3_lerp(mcp[k], mcp[k + 1], 0.5f), v3_scale(along, 0.007f * s));
            float rw0 = (w_rad[k] + w_rad[k + 1]) * 0.50f;
            float rw1 = (mcp_rad[k] + mcp_rad[k + 1]) * 0.48f;
            draw_bone(w_mid, m_web, rw0, rw1);
        }
    } else {
        for (int k = 0; k < 4; ++k) {
            Vec3 cmc_k = v3_lerp(W_col[k], hd.metacarpals[k], 0.55f);
            float r_mid = (w_rad[k] + mcp_rad[k]) * 0.52f;
            draw_bone(W_col[k], cmc_k, w_rad[k], r_mid);
            draw_bone(cmc_k, mcp[k], r_mid, mcp_rad[k]);
        }
        for (int k = 0; k < 3; ++k) {
            Vec3 w_mid = v3_lerp(W_col[k], W_col[k + 1], 0.5f);
            Vec3 m_web = v3_sub(v3_lerp(mcp[k], mcp[k + 1], 0.5f), v3_scale(along, 0.007f * s));
            Vec3 cup = v3_scale(pnorm, (k == 1 ? -0.0022f : -0.0012f) * s);
            Vec3 p_mid = v3_add(v3_lerp(w_mid, m_web, 0.52f), cup);
            float rw0 = (w_rad[k] + w_rad[k + 1]) * 0.50f;
            float rw1 = (mcp_rad[k] + mcp_rad[k + 1]) * 0.48f;
            draw_bone(w_mid, p_mid, rw0, (rw0 + rw1) * 0.52f);
            draw_bone(p_mid, m_web, (rw0 + rw1) * 0.52f, rw1);
        }
    }

    // 3. Curved Transverse Palmar Arches (3 arches in lite_hand vs 6 arches in full)
    const float arch_u[6] = {0.18f, 0.34f, 0.50f, 0.66f, 0.81f, 0.94f};
    const int arch_step = lite_hand ? 2 : 1;
    for (int ai = (lite_hand ? 1 : 0); ai < 6; ai += arch_step) {
        float u = arch_u[ai];
        Vec3 row_pts[4];
        float row_r[4];
        for (int k = 0; k < 4; ++k) {
            Vec3 p = v3_lerp(W_col[k], mcp[k], u);
            if (k == 1 || k == 2) {
                float hollow = sinf(u * 3.14159265f) * 0.0024f * s;
                p = v3_sub(p, v3_scale(pnorm, hollow));
            }
            row_pts[k] = p;
            row_r[k] = (w_rad[k] * (1.0f - u) + mcp_rad[k] * u) * 0.98f;
        }
        for (int k = 0; k < 3; ++k) {
            draw_bone(row_pts[k], row_pts[k + 1], row_r[k], row_r[k + 1]);
        }
    }

    // 4. Cushioned Thenar Muscle Pad & Thumb Webbing
    float r_tcmc = 0.0104f * s;
    float r_tmcp = 0.0090f * s;
    float r_tip_ip = 0.0076f * s;
    float r_ttip = 0.0064f * s;
    draw_bone(W_col[0], hd.cjoints[1], w_rad[0], r_tcmc);
    const float web_t[4] = {0.16f, 0.42f, 0.68f, 0.92f};
    for (int wi = (lite_hand ? 1 : 0); wi < 4; wi += (lite_hand ? 2 : 1)) {
        float t = web_t[wi];
        float iu = 0.20f + 0.56f * t;
        Vec3 th_p = v3_lerp(hd.cjoints[1], hd.cjoints[2], t);
        Vec3 idx_p = v3_lerp(W_col[0], mcp[0], iu);
        float rt = (r_tcmc * (1.0f - t) + r_tmcp * t) * 0.94f;
        float ri = (w_rad[0] * (1.0f - iu) + mcp_rad[0] * iu) * 0.94f;
        draw_bone(th_p, idx_p, rt, ri);
    }

    // 5. 5 Articulated Tapered Fingers (15 Phalanges)
    draw_bone(hd.cjoints[1], hd.cjoints[2], r_tcmc,   r_tmcp);
    draw_bone(hd.cjoints[2], hd.cjoints[3], r_tmcp,   r_tip_ip);
    draw_bone(hd.cjoints[3], hd.cjoints[4], r_tip_ip, r_ttip);

    const int f_base[4] = {5, 9, 13, 17};
    const float f_rad[4][4] = {
        {0.0085f * s, 0.0071f * s, 0.0060f * s, 0.0051f * s}, // Index
        {0.0088f * s, 0.0074f * s, 0.0062f * s, 0.0053f * s}, // Middle
        {0.0082f * s, 0.0068f * s, 0.0057f * s, 0.0049f * s}, // Ring
        {0.0073f * s, 0.0059f * s, 0.0050f * s, 0.0044f * s}  // Pinky
    };
    for (int f = 0; f < 4; ++f) {
        int b = f_base[f];
        draw_bone(hd.cjoints[b + 0], hd.cjoints[b + 1], f_rad[f][0], f_rad[f][1]);
        draw_bone(hd.cjoints[b + 1], hd.cjoints[b + 2], f_rad[f][1], f_rad[f][2]);
        draw_bone(hd.cjoints[b + 2], hd.cjoints[b + 3], f_rad[f][2], f_rad[f][3]);
    }

    // 6. Smooth Rounded Knuckle & Fingertip Dome Spheres
    glBindVertexArray(g_joint_sphere_mesh.vao);
    glUniform1i(g_hand_u.is_bone, 0);
    auto draw_sphere_cap = [&](Vec3 c, float r) {
        glUniform4f(g_hand_u.sphere_pos_rad, c.x, c.y, c.z, r);
        glDrawElements(GL_TRIANGLES, g_joint_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
    };

    for (int k = 0; k < 4; ++k) {
        draw_sphere_cap(C_col[k], c_rad[k] * 1.004f);
        draw_sphere_cap(W_col[k], w_rad[k] * 0.996f);
    }
    draw_sphere_cap(hd.cjoints[1], r_tcmc * 0.996f);
    draw_sphere_cap(hd.cjoints[2], r_tmcp * 0.996f);
    draw_sphere_cap(hd.cjoints[3], r_tip_ip * 0.996f);
    draw_sphere_cap(hd.cjoints[4], r_ttip * 1.004f);

    for (int f = 0; f < 4; ++f) {
        int b = f_base[f];
        draw_sphere_cap(hd.cjoints[b + 0], f_rad[f][0] * 0.996f);
        draw_sphere_cap(hd.cjoints[b + 1], f_rad[f][1] * 0.996f);
        draw_sphere_cap(hd.cjoints[b + 2], f_rad[f][2] * 0.996f);
        draw_sphere_cap(hd.cjoints[b + 3], f_rad[f][3] * 1.004f);
    }
}

static void draw_fullscreen_quad_tint(float r, float g, float b, float a, bool additive) {
    if (a <= 0.002f || !g_prog_solid || !g_quad_mesh.vao) return;
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    if (additive) {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    } else {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    glUseProgram(g_prog_solid);
    glBindVertexArray(g_quad_mesh.vao);
    float m_clip[16];
    mat4_scale(m_clip, 2.0f, 2.0f, 1.0f);
    glUniformMatrix4fv(glGetUniformLocation(g_prog_solid, "uMVP"), 1, GL_FALSE, m_clip);
    glUniform1i(glGetUniformLocation(g_prog_solid, "uIsPoint"), 0);
    glUniform4f(glGetUniformLocation(g_prog_solid, "uColor"), r, g, b, a);
    glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

static float g_cur_frame_splat_model[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

static void build_splat_model_matrix(float* out_m, const float* m_lunar,
                                     bool centered_at_camera, bool flip_y, float user_scale) {
    float local_m[16];
    mat4_identity(local_m);
    float s = clampf(user_scale, 0.08f, 16.0f);
    if (centered_at_camera) {
        local_m[0]  = s;
        local_m[5]  = flip_y ? -s : s;
        local_m[10] = flip_y ? -s : s;
        local_m[12] = 0.0f;
        local_m[13] = 1.68f; // Place .ply/.splat camera origin (0,0,0) right at astronaut eye height
        local_m[14] = 0.0f;
    } else {
        local_m[0]  = s;
        local_m[5]  = s;
        local_m[10] = s;
    }
    mat4_mul(out_m, m_lunar, local_m);
}

static void prepare_splats_for_stereo_frame() {
    ensure_builtin_demo_3dgs_if_empty();

    float m_lunar[16], m_lunar_rot[16];
    Vec3 head_p, gaze_fwd;
    bool flip_y = true;
    float user_scale = 1.0f;

    pthread_mutex_lock(&g_state.lock);
    build_lunar_world_matrix(m_lunar, m_lunar_rot);
    head_p   = {g_state.head_pose.m[12], g_state.head_pose.m[13], g_state.head_pose.m[14]};
    gaze_fwd = v3_norm({-g_state.head_pose.m[8], -g_state.head_pose.m[9], -g_state.head_pose.m[10]});
    flip_y   = g_state.splat_flip_y;
    user_scale = g_state.splat_user_scale;
    pthread_mutex_unlock(&g_state.lock);

    std::shared_ptr<SplatSceneCPU> scene;
    pthread_mutex_lock(&g_splat_mutex);
    scene = g_splat_scene;
    pthread_mutex_unlock(&g_splat_mutex);
    if (!scene || scene->count <= 0) return;

    build_splat_model_matrix(g_cur_frame_splat_model, m_lunar, scene->centered_at_camera, flip_y, user_scale);

    // 1. Upload 3DGS RGBA32F GPU Data Texture if a new scene was loaded or EGL surface recreated
    if (g_splat_gpu_uploaded_id != scene->scene_id) {
        if (g_splat_data_tex == 0) {
            glGenTextures(1, &g_splat_data_tex);
        }
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, g_splat_data_tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, SPLAT_TEX_WIDTH, scene->tex_h,
                     0, GL_RGBA, GL_FLOAT, scene->tex_rgba32f.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);

        // Seed initial index order immediately so Frame 0 has zero blank flash
        std::vector<uint32_t> init_ids((size_t)scene->count);
        for (int i = 0; i < scene->count; ++i) init_ids[(size_t)i] = (uint32_t)i;
        glBindBuffer(GL_ARRAY_BUFFER, g_splat_order_vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(init_ids.size() * sizeof(uint32_t)),
                     init_ids.data(), GL_STREAM_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);

        g_splat_drawn_count = (GLsizei)scene->count;
        g_splat_gpu_uploaded_id = scene->scene_id;
        g_splat_vbo_sort_seq = 0;
        LOGI("Uploaded 3DGS GPU texture (%dx%d RGBA32F, %d splats)",
             SPLAT_TEX_WIDTH, scene->tex_h, scene->count);
    }

    // 2. Pull latest back-to-front sorted index buffer from Oryon background sort worker
    pthread_mutex_lock(&g_splat_mutex);
    if (g_splat_ready_scene_id == scene->scene_id && g_splat_ready_sort_seq != g_splat_vbo_sort_seq) {
        g_splat_drawn_count = (GLsizei)g_splat_ready_indices.size();
        if (g_splat_drawn_count > 0) {
            glBindBuffer(GL_ARRAY_BUFFER, g_splat_order_vbo);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)g_splat_drawn_count * sizeof(uint32_t)),
                         g_splat_ready_indices.data(), GL_STREAM_DRAW);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
        }
        g_splat_vbo_sort_seq = g_splat_ready_sort_seq;
    }
    memcpy(g_splat_req_model, g_cur_frame_splat_model, sizeof(g_cur_frame_splat_model));
    g_splat_req_head_pos = head_p;
    g_splat_req_head_fwd = gaze_fwd;
    g_splat_sort_wanted  = true;
    pthread_cond_signal(&g_splat_cond);
    pthread_mutex_unlock(&g_splat_mutex);
}

static void render_eye_scene(int eye_idx, int vp_x, int vp_y, int vp_w, int vp_h) {
    glViewport(vp_x, vp_y, vp_w, vp_h);

    const bool on_moon   = (g_state.scene_mode == SCENE_MOON_SURFACE);
    const bool in_solar  = (g_state.scene_mode == SCENE_SOLAR_SYSTEM);
    const bool in_detail = (g_state.scene_mode == SCENE_GLOBE_DETAIL);
    const bool in_launch = (g_state.scene_mode == SCENE_EARTH_LAUNCH);
    const bool in_tokyo  = (g_state.scene_mode == SCENE_TOKYO_NIGHT);

    float eye_world[16];
    if (eye_idx == 2) {
        // 1920x1080 2D Spatial Single-Screen Mode (XREAL One default 1080p / Mirroring fallback):
        // Centered cyclopean eye at head_pose with zero left/right IPD shift
        memcpy(eye_world, g_state.head_pose.m, 16 * sizeof(float));
    } else {
        mat4_mul(eye_world, g_state.head_pose.m, g_state.eye_from_head[eye_idx].m);
    }
    Vec3 eye_pos     = {eye_world[12], eye_world[13], eye_world[14]};
    Vec3 eye_right   = v3_norm({eye_world[0], eye_world[1], eye_world[2]});
    Vec3 eye_up      = v3_norm({eye_world[4], eye_world[5], eye_world[6]});
    Vec3 eye_fwd     = v3_norm({-eye_world[8], -eye_world[9], -eye_world[10]});
    Vec3 head_center = {g_state.head_pose.m[12], g_state.head_pose.m[13], g_state.head_pose.m[14]};
    Vec3 raw_right   = v3_norm({g_state.head_pose.m[0], g_state.head_pose.m[1], g_state.head_pose.m[2]});
    Vec3 gaze_fwd    = v3_norm({-g_state.head_pose.m[8], -g_state.head_pose.m[9], -g_state.head_pose.m[10]});
    Vec3 cur_head_up = v3_norm(v3_cross(raw_right, gaze_fwd));

    float view[16];
    mat4_invert_rigid(view, eye_world);

    float proj[16];
    float fov_tl = 0.0f, fov_tr = 0.0f, fov_tt = 0.0f, fov_tb = 0.0f;
    if (eye_idx == 2) {
        float tv = 0.5f * (fabsf(g_state.eye_fov[0].top_tan) + fabsf(g_state.eye_fov[0].bottom_tan));
        if (tv < 0.05f) tv = tanf(23.5f * 3.14159265f / 180.0f) * (1080.0f / 1920.0f);
        float aspect = (vp_h > 0) ? ((float)vp_w / (float)vp_h) : (16.0f / 9.0f);
        float th = tv * aspect;
        fov_tl = -th; fov_tr = th; fov_tt = tv; fov_tb = -tv;
        mat4_frustum_fov(proj, fov_tl, fov_tr, fov_tt, fov_tb,
                         (on_moon || in_launch) ? 0.055f : 0.05f,
                         in_launch ? 7500.0f : (on_moon ? 320.0f : 25.0f));
    } else {
        const NRFov4f& fov = g_state.eye_fov[eye_idx];
        fov_tl = -fabsf(fov.left_tan);
        fov_tr =  fabsf(fov.right_tan);
        fov_tt =  fabsf(fov.top_tan);
        fov_tb = -fabsf(fov.bottom_tan);
        if (fov_tr - fov_tl < 1e-5f || fov_tt - fov_tb < 1e-5f) {
            float th = tanf(23.5f * 3.14159265f / 180.0f);
            float tv = th * (1080.0f / 1920.0f);
            fov_tl = -th; fov_tr = th; fov_tt = tv; fov_tb = -tv;
        }
        mat4_frustum_fov(proj, fov.left_tan, fov.right_tan, fov.top_tan, fov.bottom_tan,
                         (on_moon || in_launch) ? 0.055f : 0.05f,
                         in_launch ? 7500.0f : (on_moon ? 320.0f : 25.0f));
    }

    float vp[16];
    mat4_mul(vp, proj, view);

    float m_orb[16], m_orb_rot[16];
    build_orb_matrix(m_orb);
    memcpy(m_orb_rot, m_orb, 16 * sizeof(float));
    m_orb_rot[12] = m_orb_rot[13] = m_orb_rot[14] = 0.0f;
    m_orb_rot[15] = 1.0f;

    float m_lunar[16], m_lunar_rot[16];
    Vec3 lunar_earth_world = {0.0f, 20.0f, -80.0f};
    Vec3 lunar_sun_world   = {60.0f, 35.0f, -60.0f};
    Vec3 lunar_sun_dir     = {0.705f, 0.375f, -0.602f};
    if (on_moon) {
        build_lunar_world_matrix(m_lunar, m_lunar_rot);
        lunar_sun_dir     = v3_norm(mat4_transform_dir(m_lunar_rot, get_lunar_sun_local_dir()));
        lunar_earth_world = mat4_transform_point(m_lunar, v3_scale(get_lunar_earth_local_dir(), 84.0f));
        lunar_sun_world   = mat4_transform_point(m_lunar, v3_scale(get_lunar_sun_local_dir(), 420.0f));
    }

    float m_launch_cockpit[16], m_launch_rot[16];
    mat4_identity(m_launch_cockpit);
    mat4_identity(m_launch_rot);
    Vec3 launch_zenith_w = {0.0f, 1.0f, 0.0f};
    Vec3 launch_ahead_w  = {0.0f, 0.0f, -1.0f};
    Vec3 launch_right_w  = {1.0f, 0.0f, 0.0f};
    Vec3 launch_sun_dir  = {0.52f, 0.68f, -0.51f};
    Vec3 launch_sun_world = {220.0f, 280.0f, -210.0f};
    if (in_launch) {
        build_earth_launch_cockpit_matrix(m_launch_cockpit, m_launch_rot);
        const float rec = g_state.launch.gravity_turn_deg * 3.14159265f / 180.0f;
        launch_zenith_w = v3_norm(mat4_transform_dir(m_launch_rot, {0.0f,  cosf(rec), -sinf(rec)}));
        launch_ahead_w  = v3_norm(mat4_transform_dir(m_launch_rot, {0.0f, -sinf(rec), -cosf(rec)}));
        launch_right_w  = v3_norm(v3_cross(launch_ahead_w, launch_zenith_w));
        launch_sun_dir  = v3_norm(mat4_transform_dir(m_launch_rot, {0.58f, 0.46f, -0.67f}));
        launch_sun_world = v3_add(eye_pos, v3_scale(launch_sun_dir, 460.0f));
    }

    float eff_scale = g_state.orb_scale * (1.0f + 1.15f * g_state.focus_blend);
    Vec3 detail_sun_world = ui_offset_world(-1.05f, 0.72f, 3.60f);
    Vec3 tokyo_sun_world  = ui_offset_world( 0.55f, 0.92f, 1.80f);
    Vec3 sun_world = on_moon ? lunar_sun_world
                   : (in_launch ? launch_sun_world
                   : (in_detail ? detail_sun_world
                   : (in_tokyo ? tokyo_sun_world : g_state.body_world_pos[0])));

    // Anchor rotation matrix (shared by Globe Detail planets & rings)
    float m_anchor_rot[16];
    mat4_identity(m_anchor_rot);
    {
        Vec3 zb = v3_scale(g_state.anchor_fwd, -1.0f);
        m_anchor_rot[0] = g_state.anchor_right.x; m_anchor_rot[4] = g_state.anchor_up.x; m_anchor_rot[8]  = zb.x;
        m_anchor_rot[1] = g_state.anchor_right.y; m_anchor_rot[5] = g_state.anchor_up.y; m_anchor_rot[9]  = zb.y;
        m_anchor_rot[2] = g_state.anchor_right.z; m_anchor_rot[6] = g_state.anchor_up.z; m_anchor_rot[10] = zb.z;
    }

    // Check ray hover highlights
    int hovered_body = -1;
    int hovered_btn  = -1;
    bool hovered_toggle = false;
    for (int h = 0; h < 2; ++h) {
        if (g_state.hands[h].ray_valid && !g_state.hands[h].in_rest_zone) {
            if (g_state.hands[h].ray_hover_toggle)    hovered_toggle = true;
            if (g_state.hands[h].ray_hover_body >= 0) hovered_body = g_state.hands[h].ray_hover_body;
            if (g_state.hands[h].ray_hover_btn >= 0)  hovered_btn  = g_state.hands[h].ray_hover_btn;
        }
    }

    GLint uLocMVP          = g_launch_u.planet_mvp;
    GLint uLocModel        = g_launch_u.planet_model;
    GLint uLocBodyId       = g_launch_u.planet_body_id;
    GLint uLocBaseCol      = g_launch_u.planet_base_col;
    GLint uLocAccCol       = g_launch_u.planet_acc_col;
    GLint uLocHighlight    = g_launch_u.planet_highlight;
    GLint uLocPlanetTex    = g_launch_u.planet_tex;
    GLint uLocAuxTex       = g_launch_u.planet_aux_tex;
    GLint uLocHasPlanetTex = g_launch_u.planet_has_tex;
    GLint uLocHasAuxTex    = g_launch_u.planet_has_aux;
    GLint uLocMoonSkyMode  = g_launch_u.planet_moon_sky;

    // Helper: Draws elevated 3D parallax clouds (103) + volumetric outer Rayleigh/Corona shell (104)
    auto draw_planet_shells = [&](int body_id, const float* m_unscaled_tr, float r, bool use_hero_mesh, int moon_sky) {
        const MeshGL& smesh = (use_hero_mesh && g_hero_sphere_mesh.vao != 0) ? g_hero_sphere_mesh : g_sphere_mesh;
        const GLenum idx_type = (use_hero_mesh && g_hero_sphere_mesh.vao != 0) ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
        glBindVertexArray(smesh.vao);

        // Note: build_sphere_mesh winds CW on exterior faces, so GL_CW marks outer faces as GL_FRONT!
        glFrontFace(GL_CW);

        // 1) Earth Elevated 3D Parallax Cloud & Stratospheric Cirrus Mist Shell (1.009 x R)
        if (body_id == 3 && g_planet_textures[11] != 0) {
            float rc = r * ((moon_sky == 3) ? 1.0085f : 1.011f);
            float m_cs[16], m_cm[16], m_cmvp[16];
            mat4_scale(m_cs, rc, rc, rc);
            mat4_mul(m_cm, m_unscaled_tr, m_cs);
            mat4_mul(m_cmvp, vp, m_cm);

            glEnable(GL_CULL_FACE);
            glCullFace(GL_BACK);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);

            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, g_planet_textures[11]);
            glUniform1i(uLocHasAuxTex, 1);
            glUniform1i(uLocMoonSkyMode, moon_sky);
            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_cmvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_cm);
            glUniform1i(uLocBodyId, 103);
            glDrawElements(GL_TRIANGLES, smesh.index_count, idx_type, nullptr);
        }

        // 2) Outer Volumetric Rayleigh Atmosphere / Solar Corona Shell (back-hemisphere additive)
        if (body_id != 1 && body_id != 10) {
            float ratio = 1.034f;
            float bcol[3] = {0.20f, 0.62f, 1.00f};
            float acol[3] = {1.00f, 0.46f, 0.14f};
            int sky_mode = moon_sky;
            switch (body_id) {
                case 0: // Sun Corona
                    ratio = 1.092f; sky_mode = 2;
                    bcol[0] = 1.00f; bcol[1] = 0.42f; bcol[2] = 0.08f;
                    acol[0] = 1.00f; acol[1] = 0.86f; acol[2] = 0.34f; break;
                case 2: // Venus
                    ratio = 1.036f;
                    bcol[0] = 0.96f; bcol[1] = 0.76f; bcol[2] = 0.38f;
                    acol[0] = 1.00f; acol[1] = 0.50f; acol[2] = 0.15f; break;
                case 3: // Earth Sapphire-Cyan Rayleigh Halo
                    ratio = 1.046f;
                    bcol[0] = 0.20f; bcol[1] = 0.64f; bcol[2] = 1.00f;
                    acol[0] = 1.00f; acol[1] = 0.44f; acol[2] = 0.12f; break;
                case 4: // Mars Butterscotch CO2 Haze
                    ratio = 1.030f;
                    bcol[0] = 0.90f; bcol[1] = 0.46f; bcol[2] = 0.22f;
                    acol[0] = 1.00f; acol[1] = 0.34f; acol[2] = 0.10f; break;
                case 5: // Jupiter
                    ratio = 1.028f;
                    bcol[0] = 0.82f; bcol[1] = 0.66f; bcol[2] = 0.44f;
                    acol[0] = 0.95f; acol[1] = 0.52f; acol[2] = 0.24f; break;
                case 6: // Saturn
                    ratio = 1.030f;
                    bcol[0] = 0.90f; bcol[1] = 0.78f; bcol[2] = 0.50f;
                    acol[0] = 0.96f; acol[1] = 0.62f; acol[2] = 0.28f; break;
                case 7: // Uranus
                    ratio = 1.038f;
                    bcol[0] = 0.34f; bcol[1] = 0.88f; bcol[2] = 0.98f;
                    acol[0] = 0.20f; acol[1] = 0.66f; acol[2] = 0.90f; break;
                case 8: // Neptune
                    ratio = 1.040f;
                    bcol[0] = 0.16f; bcol[1] = 0.48f; bcol[2] = 1.00f;
                    acol[0] = 0.32f; acol[1] = 0.72f; acol[2] = 1.00f; break;
                case 9: // Pluto Nitrogen Haze
                    ratio = 1.026f;
                    bcol[0] = 0.26f; bcol[1] = 0.60f; bcol[2] = 0.96f;
                    acol[0] = 0.40f; acol[1] = 0.72f; acol[2] = 1.00f; break;
                default: break;
            }
            float ra = r * ratio;
            float m_as[16], m_am[16], m_amvp[16];
            mat4_scale(m_as, ra, ra, ra);
            mat4_mul(m_am, m_unscaled_tr, m_as);
            mat4_mul(m_amvp, vp, m_am);

            glEnable(GL_CULL_FACE);
            glCullFace(GL_FRONT);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE);
            glDepthMask(GL_FALSE);

            glUniform1i(uLocMoonSkyMode, sky_mode);
            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_amvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_am);
            glUniform1i(uLocBodyId, 104);
            glUniform3fv(uLocBaseCol, 1, bcol);
            glUniform3fv(uLocAccCol, 1, acol);
            glUniform1f(uLocHighlight, ratio);
            glDrawElements(GL_TRIANGLES, smesh.index_count, idx_type, nullptr);
        }

        glFrontFace(GL_CCW);
        glDisable(GL_CULL_FACE);
        glUniform1i(uLocMoonSkyMode, 0);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    };

    // ========================================================================
    // PASS A: Opaque World Geometry (Lunar Surface Vista OR 4K Solar System)
    // ========================================================================
    if (on_moon) {
        // ====================================================================
        // ORIGINAL AUTHENTIC LUNAR SURFACE RENDERING PIPELINE:
        // 1) Vacuum Sky + Milky Way + Unfiltered White-Hot Solar Glare at optical infinity
        // 2) 2,400 Crisp Deep-Space Stars (naturally occluded by Earth & Lunar Terrain!)
        // 3) 4K NASA Blue Marble Earth + 3D Cloud Parallax & Rayleigh Atmosphere Shell
        // 4) Lunar Surface Ground (Mode 0: 672k-tri Soft Lunar Flour + 4K Shadows;
        //                          Mode 1: 40k-tri Classic Regolith; Mode 2: External 3DGS)
        // ====================================================================
        if (g_prog_lunar_vacuum_sky != 0 && g_quad_mesh.vao != 0) {
            glDisable(GL_DEPTH_TEST);
            glDepthMask(GL_FALSE);
            glDisable(GL_BLEND);

            float sky_inv_rot[9] = {
                m_lunar_rot[0], m_lunar_rot[4], m_lunar_rot[8],
                m_lunar_rot[1], m_lunar_rot[5], m_lunar_rot[9],
                m_lunar_rot[2], m_lunar_rot[6], m_lunar_rot[10]
            };

            glUseProgram(g_prog_lunar_vacuum_sky);
            glBindVertexArray(g_quad_mesh.vao);
            glUniform3f(glGetUniformLocation(g_prog_lunar_vacuum_sky, "uCamRight"), eye_right.x, eye_right.y, eye_right.z);
            glUniform3f(glGetUniformLocation(g_prog_lunar_vacuum_sky, "uCamUp"),    eye_up.x,    eye_up.y,    eye_up.z);
            glUniform3f(glGetUniformLocation(g_prog_lunar_vacuum_sky, "uCamFwd"),   eye_fwd.x,   eye_fwd.y,   eye_fwd.z);
            glUniform4f(glGetUniformLocation(g_prog_lunar_vacuum_sky, "uFovTan"),   fov_tl, fov_tr, fov_tb, fov_tt);
            glUniformMatrix3fv(glGetUniformLocation(g_prog_lunar_vacuum_sky, "uSkyInvRot"), 1, GL_FALSE, sky_inv_rot);
            glUniform3f(glGetUniformLocation(g_prog_lunar_vacuum_sky, "uSunDir"),   lunar_sun_dir.x, lunar_sun_dir.y, lunar_sun_dir.z);
            glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
        }

        if (g_prog_lunar_sky != 0 && g_lunar_stars_vao != 0) {
            glDisable(GL_DEPTH_TEST);
            glDepthMask(GL_FALSE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);

            float m_sky[16], m_sky_mvp[16];
            memcpy(m_sky, m_lunar_rot, 16 * sizeof(float));
            m_sky[12] = eye_pos.x;
            m_sky[13] = eye_pos.y;
            m_sky[14] = eye_pos.z;
            mat4_mul(m_sky_mvp, vp, m_sky);

            glUseProgram(g_prog_lunar_sky);
            glBindVertexArray(g_lunar_stars_vao);
            glUniformMatrix4fv(glGetUniformLocation(g_prog_lunar_sky, "uMVP"), 1, GL_FALSE, m_sky_mvp);
            glUniform1f(glGetUniformLocation(g_prog_lunar_sky, "uTwinkle"), 0.5f + 0.5f * sinf(g_state.real_time * 1.4f));
            glUniform1f(glGetUniformLocation(g_prog_lunar_sky, "uStarGain"), 1.0f);
            glDrawArrays(GL_POINTS, 0, LUNAR_STAR_COUNT);
        }

        // Magnificent 4K NASA Blue Marble Earth + Cloud & Rayleigh Shell
        const float r_lunar_earth = 7.10f;
        float m_l_et2[16];
        {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);

            glUseProgram(g_prog_planet);
            glBindVertexArray(g_sphere_mesh.vao);
            glFrontFace(GL_CW);
            glEnable(GL_CULL_FACE);
            glCullFace(GL_BACK);
            glUniform1f(g_launch_u.planet_time, g_state.real_time);
            glUniform3f(g_launch_u.planet_sun_pos, lunar_sun_world.x, lunar_sun_world.y, lunar_sun_world.z);
            glUniform3f(g_launch_u.planet_eye_pos, eye_pos.x, eye_pos.y, eye_pos.z);
            glUniform1i(g_launch_u.planet_perf_lite, 0);
            glUniform1i(uLocPlanetTex, 0);
            glUniform1i(uLocAuxTex, 1);
            glUniform1i(uLocMoonSkyMode, 1);

            float m_bt[16], m_bs[16], m_bspin[16], m_btilt[16], m_t0[16], m_t1[16], m_model[16], m_mvp[16];
            mat4_translate(m_bt, lunar_earth_world.x, lunar_earth_world.y, lunar_earth_world.z);
            mat4_rotate_z(m_btilt, 23.44f * 3.14159265f / 180.0f);
            mat4_rotate_y(m_bspin, g_state.lunar_earth_spin);
            mat4_scale(m_bs, r_lunar_earth, r_lunar_earth, r_lunar_earth);
            mat4_mul(m_t0, m_bt, m_lunar_rot);
            mat4_mul(m_t1, m_t0, m_btilt);
            mat4_mul(m_l_et2, m_t1, m_bspin);
            mat4_mul(m_model, m_l_et2, m_bs);
            mat4_mul(m_mvp, vp, m_model);

            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, g_planet_textures[3]);
            glUniform1i(uLocHasPlanetTex, (g_planet_textures[3] != 0) ? 1 : 0);
            if (g_planet_textures[11] != 0) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, g_planet_textures[11]);
                glUniform1i(uLocHasAuxTex, 1);
            } else {
                glUniform1i(uLocHasAuxTex, 0);
            }

            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_mvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_model);
            glUniform1i(uLocBodyId, 3);
            glUniform3fv(uLocBaseCol, 1, kPlanets[3].base_color);
            glUniform3fv(uLocAccCol, 1, kPlanets[3].accent_color);
            glUniform1f(uLocHighlight, 0.15f);
            glDrawElements(GL_TRIANGLES, g_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            glFrontFace(GL_CCW);
            glDisable(GL_CULL_FACE);
            glUniform1i(uLocMoonSkyMode, 0);

            draw_planet_shells(3, m_l_et2, r_lunar_earth, false, 1);
        }

        // Lunar Surface Ground (occludes sky, stars & horizon Earth naturally!)
        if (g_state.lunar_render_mode == 1 && g_prog_lunar_classic != 0 && g_lunar_classic_mesh.vao != 0) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);

            glUseProgram(g_prog_lunar_classic);
            float m_lunar_mvp[16];
            mat4_mul(m_lunar_mvp, vp, m_lunar);
            glUniformMatrix4fv(glGetUniformLocation(g_prog_lunar_classic, "uMVP"), 1, GL_FALSE, m_lunar_mvp);
            glUniformMatrix4fv(glGetUniformLocation(g_prog_lunar_classic, "uModel"), 1, GL_FALSE, m_lunar);
            glUniform3f(glGetUniformLocation(g_prog_lunar_classic, "uSunPos"), lunar_sun_world.x, lunar_sun_world.y, lunar_sun_world.z);
            glUniform3f(glGetUniformLocation(g_prog_lunar_classic, "uEarthPos"), lunar_earth_world.x, lunar_earth_world.y, lunar_earth_world.z);
            glUniform3f(glGetUniformLocation(g_prog_lunar_classic, "uEyePos"), eye_pos.x, eye_pos.y, eye_pos.z);

            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, g_planet_textures[10]);
            glUniform1i(glGetUniformLocation(g_prog_lunar_classic, "uMoonTex"), 0);
            glUniform1i(glGetUniformLocation(g_prog_lunar_classic, "uHasMoonTex"), (g_planet_textures[10] != 0) ? 1 : 0);

            glBindVertexArray(g_lunar_classic_mesh.vao);
            glDrawElements(GL_TRIANGLES, g_lunar_classic_mesh.index_count, GL_UNSIGNED_INT, nullptr);
            glBindVertexArray(0);
        } else if (g_state.lunar_render_mode == 2) {
            if (g_prog_splat != 0 && g_splat_quad_vao != 0 && g_splat_data_tex != 0 && g_splat_drawn_count > 0) {
                glEnable(GL_DEPTH_TEST);
                glDepthFunc(GL_LEQUAL);
                glDepthMask(GL_FALSE);
                glEnable(GL_BLEND);
                glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

                glUseProgram(g_prog_splat);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, g_splat_data_tex);
                glUniform1i(glGetUniformLocation(g_prog_splat, "uSplatTex"), 0);
                glUniformMatrix4fv(glGetUniformLocation(g_prog_splat, "uSplatModel"), 1, GL_FALSE, g_cur_frame_splat_model);
                glUniformMatrix4fv(glGetUniformLocation(g_prog_splat, "uView"), 1, GL_FALSE, view);
                glUniformMatrix4fv(glGetUniformLocation(g_prog_splat, "uProj"), 1, GL_FALSE, proj);
                glUniform2f(glGetUniformLocation(g_prog_splat, "uViewport"), (float)vp_w, (float)vp_h);

                glBindVertexArray(g_splat_quad_vao);
                glDrawElementsInstanced(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr, g_splat_drawn_count);
                glBindVertexArray(0);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            }
        } else if (g_prog_lunar != 0 && g_lunar_terrain_mesh.vao != 0) {
            Vec3 sun_local_dir = get_lunar_sun_local_dir();
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);

            glUseProgram(g_prog_lunar);
            GLint uLunarVP    = glGetUniformLocation(g_prog_lunar, "uVP");
            GLint uLunarModel = glGetUniformLocation(g_prog_lunar, "uLunarModel");
            GLint uIsBoulder  = glGetUniformLocation(g_prog_lunar, "uIsBoulder");

            glUniformMatrix4fv(uLunarVP, 1, GL_FALSE, vp);
            glUniformMatrix4fv(uLunarModel, 1, GL_FALSE, m_lunar);
            glUniformMatrix4fv(glGetUniformLocation(g_prog_lunar, "uLightVPNear"), 1, GL_FALSE, g_lunar_light_vp_near);
            glUniformMatrix4fv(glGetUniformLocation(g_prog_lunar, "uLightVPFar"),  1, GL_FALSE, g_lunar_light_vp_far);
            glUniform3f(glGetUniformLocation(g_prog_lunar, "uSunPos"), lunar_sun_world.x, lunar_sun_world.y, lunar_sun_world.z);
            glUniform3f(glGetUniformLocation(g_prog_lunar, "uSunLocalDir"), sun_local_dir.x, sun_local_dir.y, sun_local_dir.z);
            glUniform3f(glGetUniformLocation(g_prog_lunar, "uEarthPos"), lunar_earth_world.x, lunar_earth_world.y, lunar_earth_world.z);
            glUniform3f(glGetUniformLocation(g_prog_lunar, "uEyePos"), eye_pos.x, eye_pos.y, eye_pos.z);

            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, g_lunar_regolith_albedo_tex);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, g_lunar_regolith_normal_tex);
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, g_lunar_smap_near_tex);
            glActiveTexture(GL_TEXTURE3);
            glBindTexture(GL_TEXTURE_2D, g_lunar_smap_far_tex);

            glUniform1i(uIsBoulder, 0);
            glBindVertexArray(g_lunar_terrain_mesh.vao);
            glDrawElements(GL_TRIANGLES, g_lunar_terrain_mesh.index_count, GL_UNSIGNED_INT, nullptr);

            glUniform1i(uIsBoulder, 1);
            for (int k = 0; k < NUM_ROCK_ARCHETYPES; ++k) {
                if (g_lunar_rock_meshes[k].vao != 0 && g_lunar_rock_inst_counts[k] > 0) {
                    glBindVertexArray(g_lunar_rock_meshes[k].vao);
                    glDrawElementsInstanced(GL_TRIANGLES, g_lunar_rock_meshes[k].index_count,
                                            GL_UNSIGNED_SHORT, nullptr, g_lunar_rock_inst_counts[k]);
                }
            }
            glBindVertexArray(0);
            glActiveTexture(GL_TEXTURE0);
        }

        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    } else if (in_detail) {
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glFrontFace(GL_CW);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);

        glUseProgram(g_prog_planet);
        glUniform1f(g_launch_u.planet_time, g_state.real_time);
        glUniform3f(g_launch_u.planet_sun_pos, sun_world.x, sun_world.y, sun_world.z);
        glUniform3f(g_launch_u.planet_eye_pos, eye_pos.x, eye_pos.y, eye_pos.z);
        glUniform1i(g_launch_u.planet_perf_lite, g_state.perf_lite_mode ? 1 : 0);
        glUniform1i(uLocPlanetTex, 0);
        glUniform1i(uLocAuxTex, 1);
        glUniform1i(uLocMoonSkyMode, 0);

        float eb = g_state.globe.enlarge_blend;
        for (int s = 0; s < NUM_BODIES; ++s) {
            Vec3 bp; float r = 0.02f, vis_a = 1.0f;
            get_carousel_planet_pose(s, eb, &bp, &r, &vis_a);
            if (vis_a < 0.04f) continue;
            float eff_r = r * smoothstepf(0.0f, 0.35f, vis_a);
            if (hovered_body == s && s != g_state.globe.active_slot) eff_r *= 1.12f;

            int b = kCarouselOrder[s];
            bool is_hero = (s == g_state.globe.active_slot);
            Quat q_loc;
            if (is_hero) {
                q_loc = g_state.globe.globe_rot;
            } else {
                Quat q_base = get_globe_showcase_rot(b);
                Quat q_spin = quat_from_axis_angle({0.0f, 1.0f, 0.0f}, g_state.spin_angles[b] * 0.28f);
                q_loc = quat_norm(quat_mul(q_base, q_spin));
            }

            float m_bt[16], m_q[16], m_rot_w[16], m_tr[16], m_bs[16], m_model[16], m_mvp[16];
            mat4_translate(m_bt, bp.x, bp.y, bp.z);
            quat_to_mat4(m_q, q_loc);
            mat4_mul(m_rot_w, m_anchor_rot, m_q);
            mat4_mul(m_tr, m_bt, m_rot_w);
            mat4_scale(m_bs, eff_r, eff_r, eff_r);
            mat4_mul(m_model, m_tr, m_bs);
            mat4_mul(m_mvp, vp, m_model);

            GLuint ptex = g_planet_textures[b];
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, ptex);
            glUniform1i(uLocHasPlanetTex, (ptex != 0) ? 1 : 0);

            if (b == 3 && g_planet_textures[11] != 0) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, g_planet_textures[11]);
                glUniform1i(uLocHasAuxTex, 1);
            } else if (b == 6 && g_planet_textures[12] != 0) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, g_planet_textures[12]);
                glUniform1i(uLocHasAuxTex, 1);
            } else {
                glUniform1i(uLocHasAuxTex, 0);
            }

            float hl = is_hero ? (0.10f + 0.35f * g_state.globe.touch_glow) : ((hovered_body == s) ? 0.65f : 0.0f);
            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_mvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_model);
            glUniform1i(uLocBodyId, kPlanets[b].shader_id);
            glUniform3fv(uLocBaseCol, 1, kPlanets[b].base_color);
            glUniform3fv(uLocAccCol, 1, kPlanets[b].accent_color);
            glUniform1f(uLocHighlight, hl);

            if (is_hero && g_hero_sphere_mesh.vao != 0) {
                glBindVertexArray(g_hero_sphere_mesh.vao);
                glDrawElements(GL_TRIANGLES, g_hero_sphere_mesh.index_count, GL_UNSIGNED_INT, nullptr);
            } else {
                glBindVertexArray(g_sphere_mesh.vao);
                glDrawElements(GL_TRIANGLES, g_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            }
        }
        glFrontFace(GL_CCW);
        glDisable(GL_CULL_FACE);
    } else if (in_launch) {
        const EarthLaunchState& ls = g_state.launch;
        float chk_ratio = (float)(((ls.checklist_mask & 1) ? 1 : 0) +
                                  ((ls.checklist_mask & 2) ? 1 : 0) +
                                  ((ls.checklist_mask & 4) ? 1 : 0)) * (1.0f / 3.0f);

        // ====================================================================
        // FRONT-TO-BACK EARLY-Z RENDERING ORDER (72 FPS Locked, Zero Overdraw!)
        // 1) Opaque Reclined Cockpit FIRST -> masks ~65% of screen in Adreno LRZ!
        // 2) Opaque 5 Control Towers -> Early-Z skips cockpit-occluded pixels!
        // 3) Opaque Orbital Earth (when alpha >= 0.998) -> masks Earth pixels!
        // 4) Volumetric 3D Cloud Sky at z_ndc = +1.0 (GL_LEQUAL) -> runs ONLY on ~30% sky!
        // 5) Emerging Stars + Fading Earth + Stereo-3D Cloud Sprites -> Early-Z clipped!
        // ====================================================================
        if (g_prog_cockpit_pbr != 0) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
            glDisable(GL_CULL_FACE);

            glUseProgram(g_prog_cockpit_pbr);
            glUniform3f(g_launch_u.pbr_eye_pos,      eye_pos.x, eye_pos.y, eye_pos.z);
            glUniform3f(g_launch_u.pbr_sun_dir,      launch_sun_dir.x, launch_sun_dir.y, launch_sun_dir.z);
            glUniform3f(g_launch_u.pbr_world_zenith, launch_zenith_w.x, launch_zenith_w.y, launch_zenith_w.z);
            glUniform1f(g_launch_u.pbr_time,         g_state.real_time);
            glUniform1f(g_launch_u.pbr_day_exp,      ls.day_exposure);
            glUniform1f(g_launch_u.pbr_space_blend,  ls.space_blend);
            glUniform1f(g_launch_u.pbr_red_burst,    ls.red_burst);
            glUniform1f(g_launch_u.pbr_flame_glow,   ls.flame_glow);
            glUniform1f(g_launch_u.pbr_steam,        ls.steam_density);
            glUniform1f(g_launch_u.pbr_smoke_phase,  ls.smoke_phase);
            glUniform1f(g_launch_u.pbr_ship_alt,     ls.ship_alt_m);
            glUniform1f(g_launch_u.pbr_check_ratio,  chk_ratio);

            // (1) Opaque Reclined Cockpit Interior (`cockpit_body.bin`) FIRST -> Early-Z occluder!
            if (g_cockpit_body_mesh.vao != 0) {
                glUniform1i(g_launch_u.pbr_mode, 0);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, g_cockpit_pbr_tex[0]);
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, g_cockpit_pbr_tex[1]);
                glActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_2D, g_cockpit_pbr_tex[2]);

                float m_cmvp[16];
                mat4_mul(m_cmvp, vp, m_launch_cockpit);
                glUniformMatrix4fv(g_launch_u.pbr_mvp, 1, GL_FALSE, m_cmvp);
                glUniformMatrix4fv(g_launch_u.pbr_model, 1, GL_FALSE, m_launch_cockpit);
                glBindVertexArray(g_cockpit_body_mesh.vao);
                glDrawElements(GL_TRIANGLES, g_cockpit_body_mesh.index_count, GL_UNSIGNED_INT, nullptr);
                glActiveTexture(GL_TEXTURE0);
            }

            float m_pad_basis[16];
            mat4_identity(m_pad_basis);
            Vec3 pad_z_back = v3_scale(launch_ahead_w, -1.0f);
            m_pad_basis[0] = launch_right_w.x; m_pad_basis[4] = launch_zenith_w.x; m_pad_basis[8]  = pad_z_back.x;
            m_pad_basis[1] = launch_right_w.y; m_pad_basis[5] = launch_zenith_w.y; m_pad_basis[9]  = pad_z_back.y;
            m_pad_basis[2] = launch_right_w.z; m_pad_basis[6] = launch_zenith_w.z; m_pad_basis[10] = pad_z_back.z;

            // (2) 3 Widely-Spaced Front Signal/Service Towers (`前面的信号塔从原来的5根变成3根，分散一点` — all 3 visible in front!)
            //     Per-eye 3D Bounding-Sphere Frustum Culling skips off-screen towers during head rotation (`移动视角零卡顿`!)
            if (g_tower_upper_mesh.vao != 0 && ls.ship_alt_m < 450.0f) {
                static const float kTowers[3][5] = {
                    {-17.8f, 45.5f, -18.3f, 45.8f,  26.0f}, // Left-front tower (~ -21.4 deg, wide spacing!)
                    {  0.6f, 54.5f, -18.3f, 48.8f, -10.0f}, // Center-front tower (~ +0.6 deg, deeper setback)
                    { 18.2f, 44.5f, -18.3f, 45.4f, -34.0f}  // Right-front tower (~ +22.2 deg, wide spacing!)
                };
                const float max_tx = fmaxf(fabsf(fov_tl), fabsf(fov_tr));
                const float max_ty = fmaxf(fabsf(fov_tb), fabsf(fov_tt));
                const float cone_tan = sqrtf(max_tx * max_tx + max_ty * max_ty) * 1.08f;

                glUniform1i(g_launch_u.pbr_mode, 1);
                glBindVertexArray(g_tower_upper_mesh.vao);

                for (int ti = 0; ti < 3; ++ti) {
                    float tx      = kTowers[ti][0];
                    float d_ahead = kTowers[ti][1];
                    float cut_alt = kTowers[ti][2] - ls.ship_alt_m;
                    float sc_h    = kTowers[ti][3];
                    float yaw_rad = kTowers[ti][4] * 3.14159265f / 180.0f;

                    Vec3 base_w = v3_add(ls.eye_origin,
                                  v3_add(v3_scale(launch_right_w, tx),
                                  v3_add(v3_scale(launch_ahead_w, d_ahead),
                                         v3_scale(launch_zenith_w, cut_alt))));
                    Vec3 tower_mid = v3_add(base_w, v3_scale(launch_zenith_w, sc_h * 0.50f));
                    float r_bound  = sc_h * 0.62f;
                    Vec3 rel_t     = v3_sub(tower_mid, eye_pos);
                    float z_t      = v3_dot(rel_t, eye_fwd);
                    if (z_t < -r_bound) continue;
                    float dist_axis = v3_len(v3_sub(rel_t, v3_scale(eye_fwd, z_t)));
                    if (z_t > 0.0f && dist_axis > z_t * cone_tan + r_bound) continue;

                    m_pad_basis[12] = base_w.x;
                    m_pad_basis[13] = base_w.y;
                    m_pad_basis[14] = base_w.z;

                    float m_tyaw[16], m_tsc[16], m_t0[16], m_tmodel[16], m_tmvp[16];
                    mat4_rotate_y(m_tyaw, yaw_rad);
                    mat4_scale(m_tsc, sc_h * 0.68f, sc_h, sc_h * 0.68f);
                    mat4_mul(m_t0, m_pad_basis, m_tyaw);
                    mat4_mul(m_tmodel, m_t0, m_tsc);
                    mat4_mul(m_tmvp, vp, m_tmodel);

                    glUniformMatrix4fv(g_launch_u.pbr_mvp, 1, GL_FALSE, m_tmvp);
                    glUniformMatrix4fv(g_launch_u.pbr_model, 1, GL_FALSE, m_tmodel);
                    glDrawElements(GL_TRIANGLES, g_tower_upper_mesh.index_count, GL_UNSIGNED_INT, nullptr);
                }
            }

            // (2A) 360-Degree Encircling Aerospace Launch Base Complex (`周围先包围一圈发射基地`, R = 52..245m!)
#ifdef BEAM_PRO_EDITION
            const float max_base_alt = 240.0f;
#else
            const float max_base_alt = 1450.0f;
#endif
            if (g_launch_base_mesh.vao != 0 && ls.ship_alt_m < max_base_alt) {
                glUniform1i(g_launch_u.pbr_mode, 1);
                Vec3 pad_orig_w = v3_sub(ls.eye_origin, v3_scale(launch_zenith_w, ls.ship_alt_m));
                m_pad_basis[12] = pad_orig_w.x;
                m_pad_basis[13] = pad_orig_w.y;
                m_pad_basis[14] = pad_orig_w.z;

                float m_bmvp[16];
                mat4_mul(m_bmvp, vp, m_pad_basis);
                glUniformMatrix4fv(g_launch_u.pbr_mvp, 1, GL_FALSE, m_bmvp);
                glUniformMatrix4fv(g_launch_u.pbr_model, 1, GL_FALSE, m_pad_basis);
                glBindVertexArray(g_launch_base_mesh.vao);
                glDrawElements(GL_TRIANGLES, g_launch_base_mesh.index_count, GL_UNSIGNED_INT, nullptr);
            }

            // (2B) Opaque 3D Spaceport Base Apron & Distant Greenery/Earth (`远处绿色植被和裸露土地`)
            //      Hardware Backface Culling (GL_CW) skips far-ridge undersides; yields to volumetric smoke during peak liftoff!
            const bool engulfed_in_liftoff_smoke = (ls.steam_density > 0.94f && ls.ship_alt_m > 20.0f && ls.ship_alt_m < 195.0f);
            if (g_spaceport_terrain_mesh.vao != 0 && ls.ship_alt_m < 2820.0f && !engulfed_in_liftoff_smoke) {
                glFrontFace(GL_CW);
                glEnable(GL_CULL_FACE);
                glCullFace(GL_BACK);
                glUniform1i(g_launch_u.pbr_mode, 3);
                Vec3 pad_orig_w = v3_sub(ls.eye_origin, v3_scale(launch_zenith_w, ls.ship_alt_m));
                m_pad_basis[12] = pad_orig_w.x;
                m_pad_basis[13] = pad_orig_w.y;
                m_pad_basis[14] = pad_orig_w.z;

                float m_gmvp[16];
                mat4_mul(m_gmvp, vp, m_pad_basis);
                glUniformMatrix4fv(g_launch_u.pbr_mvp, 1, GL_FALSE, m_gmvp);
                glUniformMatrix4fv(g_launch_u.pbr_model, 1, GL_FALSE, m_pad_basis);
                glBindVertexArray(g_spaceport_terrain_mesh.vao);
                glDrawElements(GL_TRIANGLES, g_spaceport_terrain_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
                glFrontFace(GL_CCW);
                glDisable(GL_CULL_FACE);
            }
        }

        // Precompute Orbital Earth transform locked directly over East & Southeast Asia (`亚洲的版型和绿化`!)
        //   - Launches from subtropical Asian spaceport (23.5N, 110.5E) -> coasts ENE across South/East China,
        //     Hainan, Taiwan, Indochina, Yangtze Lush Green Basin, Korean Peninsula & Japanese Archipelago!
        const bool earth_vis = (ls.earth_arc_vis > 0.004f && g_sphere_mesh.vao != 0);
        const float r_orb_earth = 122.0f;
        float earth_alpha = 0.0f;
        Vec3 orb_sun_pos = {0.0f, 0.0f, 0.0f};
        float m_etr_spin[16], m_em[16], m_emvp[16];
        if (earth_vis) {
            float rise = ls.earth_arc_vis;
            earth_alpha = smoothstepf(0.0f, 1.0f, rise);
            Vec3 e_dir_local = v3_norm({0.0f, -0.565f - 0.045f * rise, -0.795f});
            Vec3 e_center = v3_add(eye_pos, v3_scale(mat4_transform_dir(m_launch_rot, e_dir_local), 178.0f));
            // Full sunlit daytime across East & Southeast Asia (left, forward & right windows — ZERO purple twilight or glare!)
            Vec3 orb_sun_dir = v3_norm(mat4_transform_dir(m_launch_rot, {0.22f, 0.86f, 0.46f}));
            orb_sun_pos = v3_add(e_center, v3_scale(orb_sun_dir, 900.0f));

            // Exact Spherical Orthonormal Basis placing Asian Continent & Greenery (Indochina, Hainan, South/East China,
            // Taiwan, Yangtze Basin, Korea & Japan) across the windshield & side canopy beneath curved sapphire horizon!
            float orb_u   = clampf((ls.sync_sec - 68.0f) * (1.0f / 35.0f), 0.0f, 1.0f);
            float lat_deg = 5.5f + 4.0f * orb_u;
            float lon_deg = 105.5f + 5.5f * orb_u;
            float phi     = (90.0f - lat_deg) * (3.14159265f / 180.0f);
            float theta   = (180.0f - lon_deg) * (3.14159265f / 180.0f);
            float sp = sinf(phi), cp = cosf(phi), st = sinf(theta), ct = cosf(theta);

            // Unit sphere local right-handed triad at sub-spacecraft anchor: E_loc x N_loc == +P_loc
            Vec3 E_loc = { st,      0.0f, -ct     };
            Vec3 N_loc = {-cp * ct, sp,   -cp * st};
            Vec3 P_loc = { sp * ct, cp,    sp * st};

            // World-space target triad: P_loc -> sub-spacecraft normal (-e_dir_local); N_loc -> northward across China/Japan!
            Vec3 W_p     = v3_norm(mat4_transform_dir(m_launch_rot, {0.0f, 0.608f, 0.794f}));
            Vec3 W_e_raw = mat4_transform_dir(m_launch_rot, {0.985f, 0.045f, -0.165f});
            Vec3 W_n     = v3_norm(v3_cross(W_p, W_e_raw));
            Vec3 W_e     = v3_norm(v3_cross(W_n, W_p));

            // R = [W_e | W_n | W_p] * [E_loc | N_loc | P_loc]^T (column-major OpenGL matrix)
            mat4_identity(m_etr_spin);
            m_etr_spin[0]  = W_e.x * E_loc.x + W_n.x * N_loc.x + W_p.x * P_loc.x;
            m_etr_spin[1]  = W_e.y * E_loc.x + W_n.y * N_loc.x + W_p.y * P_loc.x;
            m_etr_spin[2]  = W_e.z * E_loc.x + W_n.z * N_loc.x + W_p.z * P_loc.x;

            m_etr_spin[4]  = W_e.x * E_loc.y + W_n.x * N_loc.y + W_p.x * P_loc.y;
            m_etr_spin[5]  = W_e.y * E_loc.y + W_n.y * N_loc.y + W_p.y * P_loc.y;
            m_etr_spin[6]  = W_e.z * E_loc.y + W_n.z * N_loc.y + W_p.z * P_loc.y;

            m_etr_spin[8]  = W_e.x * E_loc.z + W_n.x * N_loc.z + W_p.x * P_loc.z;
            m_etr_spin[9]  = W_e.y * E_loc.z + W_n.y * N_loc.z + W_p.y * P_loc.z;
            m_etr_spin[10] = W_e.z * E_loc.z + W_n.z * N_loc.z + W_p.z * P_loc.z;

            m_etr_spin[12] = e_center.x;
            m_etr_spin[13] = e_center.y;
            m_etr_spin[14] = e_center.z;

            float m_es[16];
            mat4_scale(m_es, r_orb_earth, r_orb_earth, r_orb_earth);
            mat4_mul(m_em, m_etr_spin, m_es);
            mat4_mul(m_emvp, vp, m_em);
        }

        // (3) If Orbital Earth is fully opaque (t >= 76.5s), draw its solid body BEFORE Sky to Early-Z mask Earth pixels too!
        if (earth_vis && earth_alpha >= 0.998f) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
            glFrontFace(GL_CW);
            glEnable(GL_CULL_FACE);
            glCullFace(GL_BACK);

            glUseProgram(g_prog_planet);
            glUniform1f(g_launch_u.planet_time, g_state.real_time);
            glUniform3f(g_launch_u.planet_sun_pos, orb_sun_pos.x, orb_sun_pos.y, orb_sun_pos.z);
            glUniform3f(g_launch_u.planet_eye_pos, eye_pos.x, eye_pos.y, eye_pos.z);
            glUniform1i(uLocMoonSkyMode, 3);
            glUniform1f(g_launch_u.planet_opacity, 1.0f);

            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, g_planet_textures[3]);
            glUniform1i(uLocHasPlanetTex, (g_planet_textures[3] != 0) ? 1 : 0);
            if (g_planet_textures[11] != 0) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, g_planet_textures[11]);
                glUniform1i(uLocHasAuxTex, 1);
            } else {
                glUniform1i(uLocHasAuxTex, 0);
            }
            if (g_launch_cloud_vol_tex != 0) {
                glActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_3D, g_launch_cloud_vol_tex);
                glUniform1i(g_launch_u.planet_has_cloud_vol, 1);
            } else {
                glUniform1i(g_launch_u.planet_has_cloud_vol, 0);
            }
            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_emvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_em);
            glUniform1i(uLocBodyId, 3);
            glUniform3fv(uLocBaseCol, 1, kPlanets[3].base_color);
            glUniform3fv(uLocAccCol, 1, kPlanets[3].accent_color);
            glUniform1f(uLocHighlight, 0.08f);
            glBindVertexArray(g_sphere_mesh.vao);
            glDrawElements(GL_TRIANGLES, g_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);

            if (g_launch_cloud_vol_tex != 0) {
                glActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_3D, 0);
                glActiveTexture(GL_TEXTURE0);
            }
            glUniform1i(g_launch_u.planet_has_cloud_vol, 0);
            glFrontFace(GL_CCW);
            glDisable(GL_CULL_FACE);
            glUniform1i(uLocMoonSkyMode, 0);
        }

        // (4) Hardware-Sampler3D Volumetric Cloud Sky at Far Plane z_ndc = +1.0 (GL_LEQUAL)!
        //     Adreno Early-Z skips 100% of Cockpit, Tower & Opaque Earth pixels!
        if (g_prog_launch_sky != 0 && g_quad_mesh.vao != 0 && g_launch_cloud_vol_tex != 0) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LEQUAL);
            glDepthMask(GL_FALSE);
            glDisable(GL_BLEND);

            glUseProgram(g_prog_launch_sky);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_3D, g_launch_cloud_vol_tex);
            glBindVertexArray(g_quad_mesh.vao);

            glUniform3f(g_launch_u.sky_cam_right,    eye_right.x, eye_right.y, eye_right.z);
            glUniform3f(g_launch_u.sky_cam_up,       eye_up.x,    eye_up.y,    eye_up.z);
            glUniform3f(g_launch_u.sky_cam_fwd,      eye_fwd.x,   eye_fwd.y,   eye_fwd.z);
            glUniform4f(g_launch_u.sky_fov_tan,      fov_tl, fov_tr, fov_tb, fov_tt);
            glUniform3f(g_launch_u.sky_launch_right, launch_right_w.x,  launch_right_w.y,  launch_right_w.z);
            glUniform3f(g_launch_u.sky_world_zenith, launch_zenith_w.x, launch_zenith_w.y, launch_zenith_w.z);
            glUniform3f(g_launch_u.sky_launch_ahead, launch_ahead_w.x,  launch_ahead_w.y,  launch_ahead_w.z);
            glUniform3f(g_launch_u.sky_sun_dir,      launch_sun_dir.x,  launch_sun_dir.y,  launch_sun_dir.z);
            glUniform1f(g_launch_u.sky_time,         g_state.real_time);
            glUniform1f(g_launch_u.sky_ship_alt,     ls.ship_alt_m);
            glUniform1f(g_launch_u.sky_day_exp,      ls.day_exposure);
            glUniform1f(g_launch_u.sky_space_blend,  ls.space_blend);
            glUniform1f(g_launch_u.sky_red_burst,    ls.red_burst);
            glUniform1f(g_launch_u.sky_flame_glow,   ls.flame_glow);
            glUniform1f(g_launch_u.sky_steam,        ls.steam_density);
            glUniform1f(g_launch_u.sky_smoke_phase,  ls.smoke_phase);
            glUniform1f(g_launch_u.sky_oms,          ls.oms_blue_pulse);
            glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            glBindTexture(GL_TEXTURE_3D, 0);
        }

        // (5) 2,400 Deep-Space Stars at Far Plane (GL_LEQUAL -> occluded cleanly by Cockpit & Opaque Earth!)
        if (ls.space_blend > 0.24f && g_prog_lunar_sky != 0 && g_lunar_stars_vao != 0) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LEQUAL);
            glDepthMask(GL_FALSE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);

            float m_sky[16], m_sky_mvp[16];
            memcpy(m_sky, m_launch_rot, 16 * sizeof(float));
            m_sky[12] = eye_pos.x;
            m_sky[13] = eye_pos.y;
            m_sky[14] = eye_pos.z;
            mat4_mul(m_sky_mvp, vp, m_sky);

            float star_gain = powf(smoothstepf(0.24f, 0.96f, ls.space_blend), 1.55f);
            glUseProgram(g_prog_lunar_sky);
            glBindVertexArray(g_lunar_stars_vao);
            glUniformMatrix4fv(g_launch_u.lsky_mvp, 1, GL_FALSE, m_sky_mvp);
            glUniform1f(g_launch_u.lsky_twinkle, 0.5f + 0.5f * sinf(g_state.real_time * 1.4f));
            glUniform1f(g_launch_u.lsky_gain, star_gain);
            glDrawArrays(GL_POINTS, 0, LUNAR_STAR_COUNT);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }

        // (6) Translucent Emerging Asian Earth (t in 68.0..76.5s) + Hardware-Volume 3D Cloud & Sapphire Rayleigh Shells
        if (earth_vis) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glUseProgram(g_prog_planet);
            glUniform1f(g_launch_u.planet_time, g_state.real_time);
            glUniform3f(g_launch_u.planet_sun_pos, orb_sun_pos.x, orb_sun_pos.y, orb_sun_pos.z);
            glUniform3f(g_launch_u.planet_eye_pos, eye_pos.x, eye_pos.y, eye_pos.z);
            glUniform1i(uLocMoonSkyMode, 3);
            glUniform1f(g_launch_u.planet_opacity, earth_alpha);

            if (g_launch_cloud_vol_tex != 0) {
                glActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_3D, g_launch_cloud_vol_tex);
                glUniform1i(g_launch_u.planet_has_cloud_vol, 1);
            } else {
                glUniform1i(g_launch_u.planet_has_cloud_vol, 0);
            }

            if (earth_alpha < 0.998f) {
                glDepthMask(GL_TRUE);
                glFrontFace(GL_CW);
                glEnable(GL_CULL_FACE);
                glCullFace(GL_BACK);
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, g_planet_textures[3]);
                glUniform1i(uLocHasPlanetTex, (g_planet_textures[3] != 0) ? 1 : 0);
                if (g_planet_textures[11] != 0) {
                    glActiveTexture(GL_TEXTURE1);
                    glBindTexture(GL_TEXTURE_2D, g_planet_textures[11]);
                    glUniform1i(uLocHasAuxTex, 1);
                } else {
                    glUniform1i(uLocHasAuxTex, 0);
                }
                glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_emvp);
                glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_em);
                glUniform1i(uLocBodyId, 3);
                glUniform3fv(uLocBaseCol, 1, kPlanets[3].base_color);
                glUniform3fv(uLocAccCol, 1, kPlanets[3].accent_color);
                glUniform1f(uLocHighlight, 0.08f);
                glBindVertexArray(g_sphere_mesh.vao);
                glDrawElements(GL_TRIANGLES, g_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            }

            draw_planet_shells(3, m_etr_spin, r_orb_earth, false, 3);
            if (g_launch_cloud_vol_tex != 0) {
                glActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_3D, 0);
                glActiveTexture(GL_TEXTURE0);
            }
            glUniform1i(g_launch_u.planet_has_cloud_vol, 0);
            glUniform1f(g_launch_u.planet_opacity, 1.0f);
            glFrontFace(GL_CCW);
            glDisable(GL_CULL_FACE);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
            glUniform1i(uLocMoonSkyMode, 0);
        }

        // (7) Stereo-3D Near-Field Cumulus & Vapor Billows (Skipped on Beam Pro Smooth Edition to eliminate 8x alpha sprite overdraw!)
#ifndef BEAM_PRO_EDITION
        if (g_prog_launch_clouds != 0 && g_launch_cloud_mesh.vao != 0 && g_launch_puff_tex != 0 && ls.ship_alt_m < 13500.0f) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_FALSE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

            glUseProgram(g_prog_launch_clouds);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, g_launch_puff_tex);

            glUniformMatrix4fv(g_launch_u.cld_vp, 1, GL_FALSE, vp);
            glUniform3f(g_launch_u.cld_eye_orig,     ls.eye_origin.x, ls.eye_origin.y, ls.eye_origin.z);
            glUniform3f(g_launch_u.cld_eye_pos,      eye_pos.x, eye_pos.y, eye_pos.z);
            glUniform3f(g_launch_u.cld_launch_right, launch_right_w.x, launch_right_w.y, launch_right_w.z);
            glUniform3f(g_launch_u.cld_world_zenith, launch_zenith_w.x, launch_zenith_w.y, launch_zenith_w.z);
            glUniform3f(g_launch_u.cld_launch_ahead, launch_ahead_w.x, launch_ahead_w.y, launch_ahead_w.z);
            glUniform3f(g_launch_u.cld_cam_right,    eye_right.x, eye_right.y, eye_right.z);
            glUniform3f(g_launch_u.cld_cam_up,       eye_up.x, eye_up.y, eye_up.z);
            glUniform3f(g_launch_u.cld_cam_fwd,      eye_fwd.x, eye_fwd.y, eye_fwd.z);
            glUniform3f(g_launch_u.cld_sun_dir,      launch_sun_dir.x, launch_sun_dir.y, launch_sun_dir.z);
            glUniform1f(g_launch_u.cld_ship_alt,     ls.ship_alt_m);
            glUniform1f(g_launch_u.cld_time,         g_state.real_time);
            glUniform1f(g_launch_u.cld_day_exp,      ls.day_exposure);
            glUniform1f(g_launch_u.cld_space_blend,  ls.space_blend);
            glUniform1f(g_launch_u.cld_red_burst,    ls.red_burst);
            glUniform1f(g_launch_u.cld_flame_glow,   ls.flame_glow);
            glUniform1f(g_launch_u.cld_steam,        ls.steam_density);
            glUniform1f(g_launch_u.cld_smoke_phase,  ls.smoke_phase);

            glBindVertexArray(g_launch_cloud_mesh.vao);
            glDrawElements(GL_TRIANGLES, g_launch_cloud_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            glBindVertexArray(0);
        }
#endif

        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    } else if (in_tokyo) {
        // ====================================================================
        // 6DoF World-Locked Stereo-3D Tokyo Night Cityscape (`SCENE_TOKYO_NIGHT`)
        // Writes exact millimeter-accurate 3D skyscraper & Tokyo Tower depths into
        // the hardware Z-buffer so bare hands in Section 6 physically pass through!
        // ====================================================================
        if (g_prog_tokyo_city != 0 && g_tokyo_city_mesh.vao != 0 && g_tokyo_atlas_tex != 0) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
            glDisable(GL_CULL_FACE);

            float m_tk_model[16], m_tk_mvp[16];
            Vec3 tk_up = {0.0f, 1.0f, 0.0f};
            build_tokyo_city_matrix(m_tk_model, &tk_up);
            mat4_mul(m_tk_mvp, vp, m_tk_model);

            // Pack up to 12 live 3D hand interaction points (5 fingertips + 1 palm center per tracked hand)
            float hand_pts[36] = {0.0f};
            float hand_types[12] = {0.0f};
            int hand_cnt = 0;
            const int tip_j[5] = {4, 8, 12, 16, 20};
            for (int h = 0; h < 2; ++h) {
                const HandData& hd = g_state.hands[h];
                if (!hd.tracked || hd.in_rest_zone) continue;
                for (int ti = 0; ti < 5 && hand_cnt < 12; ++ti) {
                    Vec3 tp = hd.cjoints[tip_j[ti]];
                    hand_pts[hand_cnt * 3 + 0] = tp.x;
                    hand_pts[hand_cnt * 3 + 1] = tp.y;
                    hand_pts[hand_cnt * 3 + 2] = tp.z;
                    hand_types[hand_cnt] = 0.0f;
                    hand_cnt++;
                }
                if (hand_cnt < 12) {
                    hand_pts[hand_cnt * 3 + 0] = hd.palm_center.x;
                    hand_pts[hand_cnt * 3 + 1] = hd.palm_center.y;
                    hand_pts[hand_cnt * 3 + 2] = hd.palm_center.z;
                    hand_types[hand_cnt] = 1.0f;
                    hand_cnt++;
                }
            }

            glUseProgram(g_prog_tokyo_city);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, g_tokyo_atlas_tex);
            glUniformMatrix4fv(g_tokyo_u.mvp, 1, GL_FALSE, m_tk_mvp);
            glUniformMatrix4fv(g_tokyo_u.model, 1, GL_FALSE, m_tk_model);
            glUniform3f(g_tokyo_u.eye_pos, eye_pos.x, eye_pos.y, eye_pos.z);
            glUniform3f(g_tokyo_u.city_up, tk_up.x, tk_up.y, tk_up.z);
            glUniform1f(g_tokyo_u.time, g_state.real_time);
            glUniform1i(g_tokyo_u.hand_count, hand_cnt);
            if (hand_cnt > 0) {
                glUniform3fv(g_tokyo_u.hand_pts, hand_cnt, hand_pts);
                glUniform1fv(g_tokyo_u.hand_types, hand_cnt, hand_types);
            }

            glBindVertexArray(g_tokyo_city_mesh.vao);
            glDrawElements(GL_TRIANGLES, g_tokyo_city_mesh.index_count, GL_UNSIGNED_INT, nullptr);
            glBindVertexArray(0);
        }
    } else {
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glFrontFace(GL_CW);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);

        glUseProgram(g_prog_planet);
        glBindVertexArray(g_sphere_mesh.vao);

        glUniform1f(g_launch_u.planet_time, g_state.real_time);
        glUniform3f(g_launch_u.planet_sun_pos, sun_world.x, sun_world.y, sun_world.z);
        glUniform3f(g_launch_u.planet_eye_pos, eye_pos.x, eye_pos.y, eye_pos.z);
        glUniform1i(g_launch_u.planet_perf_lite, g_state.perf_lite_mode ? 1 : 0);
        glUniform1i(uLocPlanetTex, 0);
        glUniform1i(uLocAuxTex, 1);
        glUniform1i(uLocMoonSkyMode, 0);

        for (int i = 0; i < NUM_BODIES; ++i) {
            Vec3 bp = g_state.body_world_pos[i];
            float r = kPlanets[i].radius * eff_scale;
            if (i == 0 && (g_state.flare_progress >= 0.0f || g_state.sun_impact_pulse > 0.01f)) {
                float fp = (g_state.flare_progress >= 0.0f)
                    ? sinf(fminf(1.0f, g_state.flare_progress * 2.4f) * 3.14159265f) * (1.0f - g_state.flare_progress)
                    : 0.0f;
                r *= (1.0f + 0.18f * fp + 0.08f * g_state.sun_impact_pulse);
            }
            if (i == g_state.selected_body) {
                r *= 1.16f + 0.05f * sinf(g_state.real_time * 6.0f);
                if (g_state.focus_planet_mode) r *= (i == 10 ? 1.85f : 1.38f);
            } else if (i == hovered_body) {
                r *= 1.14f;
            }

            float m_bt[16], m_bs[16], m_bspin[16], m_btilt[16], m_t0[16], m_t1[16], m_t2[16], m_model[16], m_mvp[16];
            mat4_translate(m_bt, bp.x, bp.y, bp.z);
            mat4_rotate_z(m_btilt, kPlanets[i].tilt_deg * 3.14159265f / 180.0f);
            mat4_rotate_y(m_bspin, g_state.spin_angles[i]);
            mat4_scale(m_bs, r, r, r);

            mat4_mul(m_t0, m_bt, m_orb_rot);
            mat4_mul(m_t1, m_t0, m_btilt);
            mat4_mul(m_t2, m_t1, m_bspin);
            mat4_mul(m_model, m_t2, m_bs);
            mat4_mul(m_mvp, vp, m_model);

            GLuint ptex = g_planet_textures[i];
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, ptex);
            glUniform1i(uLocHasPlanetTex, (ptex != 0) ? 1 : 0);

            if (i == 3 && g_planet_textures[11] != 0) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, g_planet_textures[11]);
                glUniform1i(uLocHasAuxTex, 1);
            } else if (i == 6 && g_planet_textures[12] != 0) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, g_planet_textures[12]);
                glUniform1i(uLocHasAuxTex, 1);
            } else {
                glUniform1i(uLocHasAuxTex, 0);
            }

            float hl = (i == g_state.selected_body || i == hovered_body) ? 0.55f : g_state.body_boost[i] * 0.55f;
            if (i == 0 && g_state.flare_progress >= 0.0f) {
                hl += 0.78f * (1.0f - smoothstepf(0.0f, 0.55f, g_state.flare_progress));
            }
            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_mvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_model);
            glUniform1i(uLocBodyId, kPlanets[i].shader_id);
            glUniform3fv(uLocBaseCol, 1, kPlanets[i].base_color);
            glUniform3fv(uLocAccCol, 1, kPlanets[i].accent_color);
            glUniform1f(uLocHighlight, hl);

            bool use_hero = (i == g_state.selected_body && g_state.focus_planet_mode && g_hero_sphere_mesh.vao != 0);
            if (use_hero) {
                glBindVertexArray(g_hero_sphere_mesh.vao);
                glDrawElements(GL_TRIANGLES, g_hero_sphere_mesh.index_count, GL_UNSIGNED_INT, nullptr);
                glBindVertexArray(g_sphere_mesh.vao);
            } else {
                glDrawElements(GL_TRIANGLES, g_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            }
        }

        // Draw Compact Incandescent Diamond Meteoroid Nuclei with lightweight g_joint_sphere_mesh (32x fewer tris!)
        glBindVertexArray(g_joint_sphere_mesh.vao);
        glUniform1i(uLocHasPlanetTex, 0);
        glUniform1i(uLocHasAuxTex, 0);
        for (int ci = 0; ci < MAX_COMETS; ++ci) {
            const GravityComet& c = g_state.comets[ci];
            if (!c.active || c.delay > 0.0f || c.tail_len == 0) continue;
            Vec3 cp = c.world_tail[0];
            float cr = 0.0017f * c.size_mult * g_state.orb_scale;
            float m_ct[16], m_cs[16], m_cm[16], m_cmvp[16];
            mat4_translate(m_ct, cp.x, cp.y, cp.z);
            mat4_scale(m_cs, cr, cr, cr);
            mat4_mul(m_cm, m_ct, m_cs);
            mat4_mul(m_cmvp, vp, m_cm);
            float wcol[3] = {1.0f, 0.98f, 0.90f};
            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_cmvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_cm);
            glUniform1i(uLocBodyId, 0);
            glUniform3fv(uLocBaseCol, 1, c.color);
            glUniform3fv(uLocAccCol, 1, wcol);
            glUniform1f(uLocHighlight, 0.85f);
            glDrawElements(GL_TRIANGLES, g_joint_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
        }
        glFrontFace(GL_CCW);
        glDisable(GL_CULL_FACE);
    }

    // ========================================================================
    // PASS B: Far-Field Hover Target Pearl, Optional Fingertip-Pearl Mode & Pinch Spark
    // ========================================================================
    glUseProgram(g_prog_planet);
    glBindVertexArray(g_joint_sphere_mesh.vao);
    glFrontFace(GL_CW);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glUniform1f(g_launch_u.planet_time, g_state.real_time);
    glUniform3f(g_launch_u.planet_sun_pos, sun_world.x, sun_world.y, sun_world.z);
    glUniform3f(g_launch_u.planet_eye_pos, eye_pos.x, eye_pos.y, eye_pos.z);
    glUniform1i(g_launch_u.planet_perf_lite, g_state.perf_lite_mode ? 1 : 0);
    glUniform1i(uLocHasPlanetTex, 0);
    glUniform1i(uLocHasAuxTex, 0);
    glUniform1i(uLocMoonSkyMode, 0);

    for (int h = 0; h < 2; ++h) {
        const HandData& hd = g_state.hands[h];
        if (!hd.tracked) continue;
        if (in_launch && g_state.launch.launch_authorized && !g_state.spatial_ui_expanded && hd.tracked_hold_sec < 0.24f) continue;

        float jcol[3] = {1.00f, 0.88f, 0.64f};
        float acol[3] = {1.00f, 0.97f, 0.90f};

        // Mode 1: Minimalist 5-Fingertip Warm Starlight Pearls (dimmed in rest deadzone)
        if (g_state.hand_vis_mode == 1 && !hd.in_rest_zone) {
            const int tip_cidx[5] = {4, 8, 12, 16, 20};
            for (int ti = 0; ti < 5; ++ti) {
                Vec3 tp = hd.cjoints[tip_cidx[ti]];
                float jr = (hd.pinching && ti < 2) ? 0.0064f : 0.0044f;
                float m_jt[16], m_js[16], m_jmodel[16], m_jmvp[16];
                mat4_translate(m_jt, tp.x, tp.y, tp.z);
                mat4_scale(m_js, jr, jr, jr);
                mat4_mul(m_jmodel, m_jt, m_js);
                mat4_mul(m_jmvp, vp, m_jmodel);

                glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_jmvp);
                glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_jmodel);
                glUniform1i(uLocBodyId, 0);
                glUniform3fv(uLocBaseCol, 1, jcol);
                glUniform3fv(uLocAccCol, 1, acol);
                glUniform1f(uLocHighlight, hd.pinching ? 0.88f : 0.28f);
                glDrawElements(GL_TRIANGLES, g_joint_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            }
        }

        // Tactile golden starlight contact pearl right at pinch midpoint when actively pinching outside rest zone
        if (hd.pinching && !hd.in_rest_zone && g_state.hand_vis_mode != 2) {
            float pr = 0.0042f;
            float m_pt[16], m_ps[16], m_pmodel[16], m_pmvp[16];
            mat4_translate(m_pt, hd.pinch_pos.x, hd.pinch_pos.y, hd.pinch_pos.z);
            mat4_scale(m_ps, pr, pr, pr);
            mat4_mul(m_pmodel, m_pt, m_ps);
            mat4_mul(m_pmvp, vp, m_pmodel);

            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_pmvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_pmodel);
            glUniform1i(uLocBodyId, 0);
            glUniform3fv(uLocBaseCol, 1, jcol);
            glUniform3fv(uLocAccCol, 1, acol);
            glUniform1f(uLocHighlight, 0.95f);
            glDrawElements(GL_TRIANGLES, g_joint_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
        }

        // Subtle warm starlight pearl on hovered planet / button / ▼ toggle (zero lines / zero rays!)
        if (hd.ray_valid && !hd.in_rest_zone &&
            (hd.ray_hover_toggle || hd.ray_hover_body >= 0 || hd.ray_hover_btn >= 0)) {
            float hr = hd.pinching ? 0.0052f : 0.0036f;
            float m_ht[16], m_hs[16], m_hmodel[16], m_hmvp[16];
            mat4_translate(m_ht, hd.ray_end.x, hd.ray_end.y, hd.ray_end.z);
            mat4_scale(m_hs, hr, hr, hr);
            mat4_mul(m_hmodel, m_ht, m_hs);
            mat4_mul(m_hmvp, vp, m_hmodel);

            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_hmvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_hmodel);
            glUniform1i(uLocBodyId, 0);
            glUniform3fv(uLocBaseCol, 1, jcol);
            glUniform3fv(uLocAccCol, 1, acol);
            glUniform1f(uLocHighlight, 0.78f);
            glDrawElements(GL_TRIANGLES, g_joint_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
        }
    }

    if (g_state.touch_active) {
        float tcol[3] = {1.00f, 0.88f, 0.64f};
        float m_tt[16], m_ts[16], m_tmodel[16], m_tmvp[16];
        mat4_translate(m_tt, g_state.touch_tip_world.x, g_state.touch_tip_world.y, g_state.touch_tip_world.z);
        mat4_scale(m_ts, 0.0065f, 0.0065f, 0.0065f);
        mat4_mul(m_tmodel, m_tt, m_ts);
        mat4_mul(m_tmvp, vp, m_tmodel);
        glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_tmvp);
        glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_tmodel);
        glUniform1i(uLocBodyId, 0);
        glUniform3fv(uLocBaseCol, 1, tcol);
        glUniform3fv(uLocAccCol, 1, tcol);
        glUniform1f(uLocHighlight, 0.80f);
        glDrawElements(GL_TRIANGLES, g_joint_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
    }
    glFrontFace(GL_CCW);
    glDisable(GL_CULL_FACE);

    // ========================================================================
    // PASS C: Asteroid Belt / Rings / Comets + Spacious UI + Hands
    // ========================================================================
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    if (in_solar) {
        float m_fshift[16], m_orb_shifted[16];
        mat4_translate(m_fshift, g_state.focus_offset_local.x, g_state.focus_offset_local.y, g_state.focus_offset_local.z);
        mat4_mul(m_orb_shifted, m_orb, m_fshift);

        float r_scale = 1.0f - 0.72f * g_state.gather_blend;

        // 1. Rocky Main Asteroid Belt (Soft round natural stone dust particles)
        glUseProgram(g_prog_solid);
        {
            glBindVertexArray(g_asteroid_vao);
            float m_as[16], m_arot[16], m_a1[16], m_amodel[16], m_amvp[16];
            float ar = eff_scale * r_scale;
            mat4_scale(m_as, ar, ar, ar);
            mat4_rotate_y(m_arot, g_state.sim_time * 0.14f);
            mat4_mul(m_a1, m_orb_shifted, m_arot);
            mat4_mul(m_amodel, m_a1, m_as);
            mat4_mul(m_amvp, vp, m_amodel);
            glUniformMatrix4fv(glGetUniformLocation(g_prog_solid, "uMVP"), 1, GL_FALSE, m_amvp);
            glUniform1i(glGetUniformLocation(g_prog_solid, "uIsPoint"), 1);
            glUniform1f(glGetUniformLocation(g_prog_solid, "uPointSize"), 3.8f);
            glUniform4f(glGetUniformLocation(g_prog_solid, "uColor"), 0.86f, 0.79f, 0.69f, 0.72f);
            glDrawArrays(GL_POINTS, 0, ASTEROID_COUNT);
        }

        // 2. Fingertip Stardust Trail (Meteor tails use silky continuous 3D plasma ribbons below — ZERO beaded dots!)
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        for (int h = 0; h < 2; ++h) {
            const HandData& hd = g_state.hands[h];
            if (hd.trail_count >= 2 && !hd.in_rest_zone) {
                draw_dust_points(vp, hd.trail_pts, hd.trail_count, 5.0f, 1.0f, 0.88f, 0.58f, 0.58f);
            }
        }
        glUniform1i(glGetUniformLocation(g_prog_solid, "uIsPoint"), 0);

        // 2A. Single-Draw-Call Batched Continuous 3D Volumetric Plasma Ribbons:
        //     - Meteor Storm (`流星风暴`): Joined Aerodynamic Teardrop Coma + Solar-Wind Ion & Incandescent Mach Tails!
        //     - Solar Super-Flare (`耀斑爆发`): 10 Twisting 3D Helical Solar Prominence Arches + 28 CME Streamer Jets!
        if (g_prog_ribbon != 0 && g_ribbon_vao != 0 && g_ribbon_vbo != 0) {
            static thread_local std::vector<float> s_rib;
            s_rib.clear();
            if (s_rib.capacity() < 65536) s_rib.reserve(65536);

            auto emit_rv = [&](Vec3 p, const float* col, float a, float u, float v) {
                s_rib.push_back(p.x);    s_rib.push_back(p.y);    s_rib.push_back(p.z);
                s_rib.push_back(col[0]); s_rib.push_back(col[1]); s_rib.push_back(col[2]); s_rib.push_back(a);
                s_rib.push_back(u);      s_rib.push_back(v);
            };

            auto push_joined_strip = [&](const Vec3* pts, const float* ws, const float (*cols)[3],
                                         const float* as, const float* us, int cnt) {
                if (cnt < 2) return;
                Vec3 prevL = {0, 0, 0}, prevR = {0, 0, 0};
                bool has_prev = false;
                for (int k = 0; k < cnt; ++k) {
                    Vec3 tvec = (k == 0) ? v3_sub(pts[1], pts[0])
                              : (k == cnt - 1) ? v3_sub(pts[cnt - 1], pts[cnt - 2])
                              : v3_sub(pts[k + 1], pts[k - 1]);
                    float tl = v3_len(tvec);
                    Vec3 tang = (tl > 1e-6f) ? v3_scale(tvec, 1.0f / tl) : v3(0.0f, 1.0f, 0.0f);
                    Vec3 to_e = v3_norm(v3_sub(eye_pos, pts[k]));
                    Vec3 side = v3_cross(tang, to_e);
                    float sdl = v3_len(side);
                    side = (sdl > 1e-4f) ? v3_scale(side, 1.0f / sdl) : v3(1.0f, 0.0f, 0.0f);

                    Vec3 curL = v3_sub(pts[k], v3_scale(side, ws[k]));
                    Vec3 curR = v3_add(pts[k], v3_scale(side, ws[k]));
                    if (has_prev) {
                        emit_rv(prevL, cols[k - 1], as[k - 1], us[k - 1], -1.0f);
                        emit_rv(prevR, cols[k - 1], as[k - 1], us[k - 1],  1.0f);
                        emit_rv(curR,  cols[k],     as[k],     us[k],      1.0f);

                        emit_rv(prevL, cols[k - 1], as[k - 1], us[k - 1], -1.0f);
                        emit_rv(curR,  cols[k],     as[k],     us[k],      1.0f);
                        emit_rv(curL,  cols[k],     as[k],     us[k],     -1.0f);
                    }
                    prevL = curL; prevR = curR; has_prev = true;
                }
            };

            Vec3 sun_c = g_state.body_world_pos[0];

            // (i) 44-Bolide Joined Aerodynamic Teardrop Twin-Tail Plasma & Ion Ribbons (ZERO sawtooth, ZERO ping-pong balls!)
            for (int ci = 0; ci < MAX_COMETS; ++ci) {
                const GravityComet& c = g_state.comets[ci];
                if (!c.active || c.delay > 0.0f || c.tail_len < 2) continue;
                float life_fade = 1.0f - smoothstepf(c.max_life * 0.72f, c.max_life, c.life);
                float base_w_ion  = 0.0110f * c.size_mult * g_state.orb_scale;
                float base_w_core = 0.0040f * c.size_mult * g_state.orb_scale;

                Vec3 d0 = v3_sub(c.world_tail[0], c.world_tail[1]);
                float dl0 = v3_len(d0);
                Vec3 fwd = (dl0 > 1e-5f) ? v3_scale(d0, 1.0f / dl0) : v3_norm(c.local_vel);
                Vec3 anti_sun = v3_norm(v3_sub(c.world_tail[0], sun_c));

                Vec3  ion_pts[COMET_TAIL_LEN + 2],  cor_pts[COMET_TAIL_LEN + 2];
                float ion_ws[COMET_TAIL_LEN + 2],   cor_ws[COMET_TAIL_LEN + 2];
                float ion_as[COMET_TAIL_LEN + 2],   cor_as[COMET_TAIL_LEN + 2];
                float rib_us[COMET_TAIL_LEN + 2];
                float ion_cols[COMET_TAIL_LEN + 2][3], cor_cols[COMET_TAIL_LEN + 2][3];

                // 2 aerodynamic nose vertices ahead of world_tail[0] -> sleek pointed bow-shock teardrop head!
                ion_pts[0] = v3_add(c.world_tail[0], v3_scale(fwd, base_w_ion * 1.45f));
                ion_pts[1] = v3_add(c.world_tail[0], v3_scale(fwd, base_w_ion * 0.45f));
                cor_pts[0] = v3_add(c.world_tail[0], v3_scale(fwd, base_w_core * 1.65f));
                cor_pts[1] = v3_add(c.world_tail[0], v3_scale(fwd, base_w_core * 0.48f));

                ion_ws[0] = 0.0f;              ion_ws[1] = base_w_ion * 0.72f;
                cor_ws[0] = 0.0f;              cor_ws[1] = base_w_core * 0.76f;
                ion_as[0] = 0.0f;              ion_as[1] = 0.68f * life_fade;
                cor_as[0] = 0.0f;              cor_as[1] = 0.85f * life_fade;
                rib_us[0] = 0.0f;              rib_us[1] = 0.02f;
                for (int ch = 0; ch < 3; ++ch) {
                    ion_cols[0][ch] = ion_cols[1][ch] = c.ion_color[ch];
                    cor_cols[0][ch] = cor_cols[1][ch] = c.color[ch];
                }

                int tcnt = c.tail_len;
                for (int s = 0; s < tcnt; ++s) {
                    int idx = s + 2;
                    float u = (tcnt > 1) ? ((float)s / (float)(tcnt - 1)) : 0.0f;
                    float t_ion = powf(1.0f - u, 0.78f);
                    float t_cor = powf(1.0f - u, 1.35f);
                    // Subtle solar-wind drift bifurcating the blue/emerald ion tail from the curved dust/Mach spine!
                    ion_pts[idx] = v3_add(c.world_tail[s], v3_scale(anti_sun, u * u * 0.012f * eff_scale));
                    cor_pts[idx] = c.world_tail[s];
                    ion_ws[idx]  = base_w_ion * t_ion;
                    cor_ws[idx]  = base_w_core * t_cor;
                    ion_as[idx]  = 0.72f * t_ion * life_fade;
                    cor_as[idx]  = 0.90f * t_cor * life_fade;
                    rib_us[idx]  = 0.04f + 0.96f * u;
                    for (int ch = 0; ch < 3; ++ch) {
                        ion_cols[idx][ch] = c.ion_color[ch];
                        cor_cols[idx][ch] = c.color[ch];
                    }
                }
                push_joined_strip(ion_pts, ion_ws, ion_cols, ion_as, rib_us, tcnt + 2);
                push_joined_strip(cor_pts, cor_ws, cor_cols, cor_as, rib_us, tcnt + 2);
            }

            if (!s_rib.empty()) {
                glUseProgram(g_prog_ribbon);
                glBindVertexArray(g_ribbon_vao);
                glBindBuffer(GL_ARRAY_BUFFER, g_ribbon_vbo);
                glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(s_rib.size() * sizeof(float)), s_rib.data(), GL_STREAM_DRAW);
                glUniformMatrix4fv(glGetUniformLocation(g_prog_ribbon, "uVP"), 1, GL_FALSE, vp);
                glUniform1f(glGetUniformLocation(g_prog_ribbon, "uTime"), g_state.real_time);
                glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(s_rib.size() / 9));
                glBindVertexArray(0);
            }
        }
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        // 2B. Elevated 3D Cloud Shell on Earth + Outer Volumetric Rayleigh / Super-Corona Halos
        glUseProgram(g_prog_planet);
        glUniform1f(glGetUniformLocation(g_prog_planet, "uTime"), g_state.real_time);
        glUniform3f(glGetUniformLocation(g_prog_planet, "uSunPos"), sun_world.x, sun_world.y, sun_world.z);
        glUniform3f(glGetUniformLocation(g_prog_planet, "uEyePos"), eye_pos.x, eye_pos.y, eye_pos.z);
        for (int i = 0; i < NUM_BODIES; ++i) {
            if (i == 1 || i == 10) continue;
            Vec3 bp = g_state.body_world_pos[i];
            float r = kPlanets[i].radius * eff_scale;
            if (i == 0 && (g_state.flare_progress >= 0.0f || g_state.sun_impact_pulse > 0.01f)) {
                float fp_c = (g_state.flare_progress >= 0.0f) ? (1.0f - smoothstepf(0.0f, 0.85f, g_state.flare_progress)) : 0.0f;
                r *= (1.0f + 0.68f * fp_c + 0.26f * g_state.sun_impact_pulse);
            }
            if (i == g_state.selected_body) {
                r *= 1.16f + 0.05f * sinf(g_state.real_time * 6.0f);
                if (g_state.focus_planet_mode) r *= (i == 10 ? 1.85f : 1.38f);
            } else if (i == hovered_body) {
                r *= 1.14f;
            }
            float m_bt[16], m_bspin[16], m_btilt[16], m_t0[16], m_t1[16], m_t2[16];
            mat4_translate(m_bt, bp.x, bp.y, bp.z);
            mat4_rotate_z(m_btilt, kPlanets[i].tilt_deg * 3.14159265f / 180.0f);
            mat4_rotate_y(m_bspin, g_state.spin_angles[i]);
            mat4_mul(m_t0, m_bt, m_orb_rot);
            mat4_mul(m_t1, m_t0, m_btilt);
            mat4_mul(m_t2, m_t1, m_bspin);
            bool use_hero = (i == g_state.selected_body && g_state.focus_planet_mode);
            draw_planet_shells(i, m_t2, r, use_hero, 0);
        }

        // 2C. Planetary Magnetosphere Aurora & Solar-Wind Bow-Shock Shields (Skipped on Beam Pro Smooth Edition!)
#ifndef BEAM_PRO_EDITION
        glBindVertexArray(g_sphere_mesh.vao);
        glBlendFunc(GL_ONE, GL_ONE);
        glUniform1i(uLocHasPlanetTex, 0);
        glUniform1i(uLocHasAuxTex, 0);
        for (int b = 1; b <= 9; ++b) {
            float sh = g_state.planet_bow_shock[b];
            if (sh < 0.02f) continue;
            Vec3 bp = g_state.body_world_pos[b];
            float sr = fmaxf(kPlanets[b].radius * eff_scale * 1.95f, 0.016f * eff_scale);
            float m_st[16], m_ss[16], m_st0[16], m_smodel[16], m_smvp[16];
            mat4_translate(m_st, bp.x, bp.y, bp.z);
            mat4_scale(m_ss, sr, sr, sr);
            mat4_mul(m_st0, m_st, m_orb_rot);
            mat4_mul(m_smodel, m_st0, m_ss);
            mat4_mul(m_smvp, vp, m_smodel);

            float bcol[3] = {0.15f, 0.96f, 0.72f};
            float acol[3] = {0.20f, 0.58f, 1.00f};
            if (b == 5 || b == 6) {
                bcol[0] = 0.48f; bcol[1] = 0.62f; bcol[2] = 1.00f;
                acol[0] = 0.82f; acol[1] = 0.26f; acol[2] = 1.00f;
            } else if (b == 2 || b == 4) {
                bcol[0] = 1.00f; bcol[1] = 0.76f; bcol[2] = 0.28f;
                acol[0] = 0.24f; acol[1] = 0.82f; acol[2] = 0.96f;
            }
            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_smvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_smodel);
            glUniform1i(uLocBodyId, 109);
            glUniform3fv(uLocBaseCol, 1, bcol);
            glUniform3fv(uLocAccCol, 1, acol);
            glUniform1f(uLocHighlight, clampf(sh, 0.0f, 1.0f));
            glDrawElements(GL_TRIANGLES, g_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
        }
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
#endif

        // 3. Saturn Real Cassini Radial Ring Strip + 3D Planet Shadow & Uranus Rings
        glUseProgram(g_prog_planet);
        glBindVertexArray(g_ring_mesh.vao);
        glUniform1i(uLocHasPlanetTex, 0);
        glUniform1f(uLocHighlight, 0.0f);
        for (int i = 0; i < NUM_BODIES; ++i) {
            if (!kPlanets[i].has_rings) continue;
            Vec3 bp = g_state.body_world_pos[i];
            float rr = kPlanets[i].radius * eff_scale * 2.45f *
                       (i == g_state.selected_body && g_state.focus_planet_mode ? 1.38f : 1.0f);
            float m_rt[16], m_rtilt[16], m_rs[16], m_r0[16], m_r1[16], m_rmodel[16], m_rmvp[16];
            mat4_translate(m_rt, bp.x, bp.y, bp.z);
            mat4_rotate_z(m_rtilt, kPlanets[i].tilt_deg * 3.14159265f / 180.0f);
            mat4_scale(m_rs, rr, rr, rr);
            mat4_mul(m_r0, m_rt, m_orb_rot);
            mat4_mul(m_r1, m_r0, m_rtilt);
            mat4_mul(m_rmodel, m_r1, m_rs);
            mat4_mul(m_rmvp, vp, m_rmodel);

            if (kPlanets[i].shader_id == 6 && g_planet_textures[12] != 0) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, g_planet_textures[12]);
                glUniform1i(uLocHasAuxTex, 1);
            } else {
                glUniform1i(uLocHasAuxTex, 0);
            }

            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_rmvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_rmodel);
            glUniform1i(uLocBodyId, 100);
            glUniform3fv(uLocBaseCol, 1, kPlanets[i].base_color);
            glUniform3fv(uLocAccCol, 1, kPlanets[i].accent_color);
            glDrawElements(GL_TRIANGLES, g_ring_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
        }

        // 4B. Meteor Storm Sungrazer Solar Impacts & Planetary Graze 3D Spherical Shockwave Puffs!
        glBindVertexArray(g_sphere_mesh.vao);
        glBlendFunc(GL_ONE, GL_ONE);
        glUniform1i(uLocHasPlanetTex, 0);
        glUniform1i(uLocHasAuxTex, 0);
        for (int fi = 0; fi < MAX_COSMIC_FLASHES; ++fi) {
            const CosmicFlash& fl = g_state.cosmic_flashes[fi];
            if (!fl.active) continue;
            float prog = clampf(fl.life / fmaxf(0.05f, fl.max_life), 0.0f, 1.0f);
            Vec3 wp = mat4_transform_point(m_orb, v3_add(v3_scale(fl.local_pos, eff_scale), g_state.focus_offset_local));
            float fr = (0.004f + powf(prog, 0.65f) * fl.max_rad) * eff_scale;
            float m_ft[16], m_fs[16], m_0[16], m_fm[16], m_fmvp[16];
            mat4_translate(m_ft, wp.x, wp.y, wp.z);
            mat4_scale(m_fs, fr, fr, fr);
            mat4_mul(m_0, m_ft, m_orb_rot);
            mat4_mul(m_fm, m_0, m_fs);
            mat4_mul(m_fmvp, vp, m_fm);

            float wcol[3] = {1.0f, 0.92f, 0.68f};
            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_fmvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_fm);
            glUniform1i(uLocBodyId, 107);
            glUniform3fv(uLocBaseCol, 1, wcol);
            glUniform3fv(uLocAccCol, 1, fl.color);
            glUniform1f(uLocHighlight, prog);
            glDrawElements(GL_TRIANGLES, g_sphere_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
        }
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    } else if (in_detail) {
        float eb = g_state.globe.enlarge_blend;

        // 1. Elevated 3D Parallax Clouds (Earth) + Volumetric Outer Rayleigh / Corona Shells
        glUseProgram(g_prog_planet);
        glUniform1f(glGetUniformLocation(g_prog_planet, "uTime"), g_state.real_time);
        glUniform3f(glGetUniformLocation(g_prog_planet, "uSunPos"), sun_world.x, sun_world.y, sun_world.z);
        glUniform3f(glGetUniformLocation(g_prog_planet, "uEyePos"), eye_pos.x, eye_pos.y, eye_pos.z);

        for (int s = 0; s < NUM_BODIES; ++s) {
            int b = kCarouselOrder[s];
            if (b == 1 || b == 10) continue;
            Vec3 bp; float r = 0.02f, vis_a = 1.0f;
            get_carousel_planet_pose(s, eb, &bp, &r, &vis_a);
            if (vis_a < 0.06f) continue;
            float eff_r = r * smoothstepf(0.0f, 0.35f, vis_a);
            if (hovered_body == s && s != g_state.globe.active_slot) eff_r *= 1.12f;

            bool is_hero = (s == g_state.globe.active_slot);
            Quat q_loc = is_hero
                ? g_state.globe.globe_rot
                : quat_norm(quat_mul(get_globe_showcase_rot(b),
                                     quat_from_axis_angle({0.0f, 1.0f, 0.0f}, g_state.spin_angles[b] * 0.28f)));
            float m_bt[16], m_q[16], m_rot_w[16], m_tr[16];
            mat4_translate(m_bt, bp.x, bp.y, bp.z);
            quat_to_mat4(m_q, q_loc);
            mat4_mul(m_rot_w, m_anchor_rot, m_q);
            mat4_mul(m_tr, m_bt, m_rot_w);
            draw_planet_shells(b, m_tr, eff_r, is_hero, 0);
        }

        // 2. 3D Shadowed Planetary Rings for Saturn & Uranus in Carousel / Hero Globe!
        glUseProgram(g_prog_planet);
        glBindVertexArray(g_ring_mesh.vao);
        glUniform1i(uLocHasPlanetTex, 0);
        glUniform1f(uLocHighlight, 0.0f);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);

        for (int s = 0; s < NUM_BODIES; ++s) {
            int b = kCarouselOrder[s];
            if (!kPlanets[b].has_rings) continue;
            Vec3 bp; float r = 0.02f, vis_a = 1.0f;
            get_carousel_planet_pose(s, eb, &bp, &r, &vis_a);
            if (vis_a < 0.06f) continue;
            float eff_r = r * smoothstepf(0.0f, 0.35f, vis_a);
            float rr = eff_r * 2.45f;

            bool is_hero = (s == g_state.globe.active_slot);
            Quat q_loc = is_hero
                ? g_state.globe.globe_rot
                : quat_norm(quat_mul(get_globe_showcase_rot(b),
                                     quat_from_axis_angle({0.0f, 1.0f, 0.0f}, g_state.spin_angles[b] * 0.28f)));
            float m_rt[16], m_q[16], m_rot_w[16], m_tr[16], m_rs[16], m_rmodel[16], m_rmvp[16];
            mat4_translate(m_rt, bp.x, bp.y, bp.z);
            quat_to_mat4(m_q, q_loc);
            mat4_mul(m_rot_w, m_anchor_rot, m_q);
            mat4_mul(m_tr, m_rt, m_rot_w);
            mat4_scale(m_rs, rr, rr, rr);
            mat4_mul(m_rmodel, m_tr, m_rs);
            mat4_mul(m_rmvp, vp, m_rmodel);

            if (b == 6 && g_planet_textures[12] != 0) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, g_planet_textures[12]);
                glUniform1i(uLocHasAuxTex, 1);
            } else {
                glUniform1i(uLocHasAuxTex, 0);
            }

            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_rmvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_rmodel);
            glUniform1i(uLocBodyId, 100);
            glUniform3fv(uLocBaseCol, 1, kPlanets[b].base_color);
            glUniform3fv(uLocAccCol, 1, kPlanets[b].accent_color);
            glDrawElements(GL_TRIANGLES, g_ring_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
        }

        // 3. 1.0-Second Sci-Fi Dwell Progress Ring around Centered Carousel Planet (fades out once enlarged!)
        if (!g_state.globe.enlarged && eb < 0.35f && g_state.globe.dwell_sec > 0.008f) {
            Vec3 act_p; float act_r = 0.04f, act_a = 1.0f;
            get_carousel_planet_pose(g_state.globe.active_slot, eb, &act_p, &act_r, &act_a);
            float ring_sz = act_r * 2.75f;
            float fade = 1.0f - smoothstepf(0.02f, 0.32f, eb);
            float m_dm[16], m_dmvp[16];
            mat4_billboard_facing(m_dm, act_p, head_center, g_state.anchor_up, ring_sz, ring_sz);
            mat4_mul(m_dmvp, vp, m_dm);

            glBindVertexArray(g_quad_mesh.vao);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            float dcol[3] = {0.36f * fade, 0.88f * fade, 1.00f * fade};
            glUniformMatrix4fv(uLocMVP, 1, GL_FALSE, m_dmvp);
            glUniformMatrix4fv(uLocModel, 1, GL_FALSE, m_dm);
            glUniform1i(uLocBodyId, 105);
            glUniform3fv(uLocBaseCol, 1, dcol);
            glUniform1f(uLocHighlight, clampf(g_state.globe.dwell_sec, 0.0f, 1.0f));
            glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
    } else if (in_launch) {
        const EarthLaunchState& ls = g_state.launch;
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        // C_Launch_1. Translucent Anti-Reflective Canopy Glass Sheen + Red Burst Reflection
        if (g_prog_cockpit_pbr != 0 && g_cockpit_glass_mesh.vao != 0) {
            glUseProgram(g_prog_cockpit_pbr);
            glUniform1i(g_launch_u.pbr_mode, 2);
            glUniform3f(g_launch_u.pbr_eye_pos,      eye_pos.x, eye_pos.y, eye_pos.z);
            glUniform3f(g_launch_u.pbr_sun_dir,      launch_sun_dir.x, launch_sun_dir.y, launch_sun_dir.z);
            glUniform3f(g_launch_u.pbr_world_zenith, launch_zenith_w.x, launch_zenith_w.y, launch_zenith_w.z);
            glUniform1f(g_launch_u.pbr_day_exp,      ls.day_exposure);
            glUniform1f(g_launch_u.pbr_space_blend,  ls.space_blend);
            glUniform1f(g_launch_u.pbr_red_burst,    ls.red_burst);
            glUniform1f(g_launch_u.pbr_flame_glow,   ls.flame_glow);

            float m_gmvp[16];
            mat4_mul(m_gmvp, vp, m_launch_cockpit);
            glUniformMatrix4fv(g_launch_u.pbr_mvp, 1, GL_FALSE, m_gmvp);
            glUniformMatrix4fv(g_launch_u.pbr_model, 1, GL_FALSE, m_launch_cockpit);
            glBindVertexArray(g_cockpit_glass_mesh.vao);
            glDrawElements(GL_TRIANGLES, g_cockpit_glass_mesh.index_count, GL_UNSIGNED_INT, nullptr);
        }

        // C_Launch_2. Conformal Right-Side Canopy Glass (`贴合右侧玻璃窗`) Live Video + Sci-Fi Cross-Flash Auto-Close!
        if (g_prog_glass_video != 0 && g_right_glass_video_mesh.vao != 0 && ls.video_close_anim < 0.998f) {
            float close_p = clampf(ls.video_close_anim, 0.0f, 1.0f);
            float m_vid_mvp[16];
            mat4_mul(m_vid_mvp, vp, m_launch_cockpit);

            bool show_live_oes = ls.launch_authorized &&
                                 (ls.video_playing || ls.video_completed || ls.raw_video_sec > 0.02f) &&
                                 (g_launch_video_oes_tex != 0);

            if (close_p > 0.10f) {
                glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            }

            glUseProgram(g_prog_glass_video);
            glBindVertexArray(g_right_glass_video_mesh.vao);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_EXTERNAL_OES, g_launch_video_oes_tex);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, g_launch_ui_tex[6]);

            glUniform1i(g_launch_u.vid_active, show_live_oes ? 1 : 0);
            glUniformMatrix4fv(g_launch_u.vid_mvp, 1, GL_FALSE, m_vid_mvp);
            glUniformMatrix4fv(g_launch_u.vid_st_mat, 1, GL_FALSE, ls.video_st_mat);
            glUniform1f(g_launch_u.vid_red_burst, ls.red_burst);
            glUniform1f(g_launch_u.vid_time, g_state.real_time);
            glUniform1f(g_launch_u.vid_close_prog, close_p);
            glUniform1f(g_launch_u.vid_quad_exp, 1.0f);
            glDrawElements(GL_TRIANGLES, g_right_glass_video_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);

            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glBindTexture(GL_TEXTURE_EXTERNAL_OES, 0);
            glActiveTexture(GL_TEXTURE0);
        }

        // C_Launch_3. Pre-Flight Interactive Cockpit Check Buttons (①通信清晰 ②气密正常 ③准备到位) & Master Header
        if (ls.header_fade > 0.01f && !g_state.spatial_ui_expanded && g_prog_tex != 0 && g_quad_mesh.vao != 0) {
            glUseProgram(g_prog_tex);
            glBindVertexArray(g_quad_mesh.vao);
            glActiveTexture(GL_TEXTURE0);
            GLint uLMVP  = glGetUniformLocation(g_prog_tex, "uMVP");
            GLint uLTint = glGetUniformLocation(g_prog_tex, "uTint");
            glUniform1i(glGetUniformLocation(g_prog_tex, "uTex"), 0);
            glUniform1i(glGetUniformLocation(g_prog_tex, "uPremul"), 0);

            Vec3 c_up_w = v3_norm(mat4_transform_dir(m_launch_rot, {0.0f, 1.0f, 0.0f}));
            float fade = ls.header_fade;

            int done_cnt = ((ls.checklist_mask & 1) ? 1 : 0) +
                           ((ls.checklist_mask & 2) ? 1 : 0) +
                           ((ls.checklist_mask & 4) ? 1 : 0);
            GLuint hdr_tex = g_launch_ui_tex[7 + std::clamp(done_cnt, 0, 3)];
            if (hdr_tex != 0) {
                Vec3 hpos = mat4_transform_point(m_launch_cockpit, {0.0f, 0.016f, -0.382f});
                float m_hm[16], m_hmvp[16];
                mat4_billboard_facing(m_hm, hpos, head_center, c_up_w, 0.285f, 0.0395f);
                mat4_mul(m_hmvp, vp, m_hm);
                glBindTexture(GL_TEXTURE_2D, hdr_tex);
                glUniformMatrix4fv(uLMVP, 1, GL_FALSE, m_hmvp);
                glUniform4f(uLTint, 1.0f, 1.0f, 1.0f, 0.96f * fade);
                glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            }

            for (int k = 0; k < 3; ++k) {
                bool checked = ((ls.checklist_mask & (1 << k)) != 0);
                GLuint btex = g_launch_ui_tex[checked ? (k + 3) : k];
                if (btex == 0) continue;
                Vec3 bpos = get_launch_check_btn_world_pos(k, m_launch_cockpit);
                bool hov = (!ls.launch_authorized && ls.hover_check_btn == k);
                float sc = (hov ? 1.10f : 1.0f) * (1.0f - 0.06f * ls.check_press_anim[k]);
                float m_bm[16], m_bmvp[16];
                mat4_billboard_facing(m_bm, bpos, head_center, c_up_w, 0.132f * sc, 0.0485f * sc);
                mat4_mul(m_bmvp, vp, m_bm);
                glBindTexture(GL_TEXTURE_2D, btex);
                glUniformMatrix4fv(uLMVP, 1, GL_FALSE, m_bmvp);
                if (hov) {
                    glUniform4f(uLTint, 1.0f, 0.97f, 0.85f, 1.0f * fade);
                } else {
                    glUniform4f(uLTint, 1.0f, 1.0f, 1.0f, 0.96f * fade);
                }
                glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            }
        }
    }

    // ========================================================================
    // 5. Spacious Honeycomb-Staggered Collapsible 3D UI & Cosmic XR Sci-Fi HUD
    // ========================================================================
    if (in_launch) {
        // Prevent vibrating cockpit canopy frame (±3.4mm @ 25Hz) from Z-fighting with HUD toggle/buttons in front of screen!
        glDisable(GL_DEPTH_TEST);
    } else {
        glEnable(GL_DEPTH_TEST);
    }
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);

    glUseProgram(g_prog_tex);
    glBindVertexArray(g_quad_mesh.vao);
    glActiveTexture(GL_TEXTURE0);
    GLint uTexMVP    = glGetUniformLocation(g_prog_tex, "uMVP");
    GLint uTexTint   = glGetUniformLocation(g_prog_tex, "uTint");
    GLint uTexPremul = glGetUniformLocation(g_prog_tex, "uPremul");
    glUniform1i(glGetUniformLocation(g_prog_tex, "uTex"), 0);

    // 5_Detail. Frameless Cosmic XR Sci-Fi Typography Panel (beside enlarged globe) & Carousel Nameplate
    if (in_detail) {
        int sel_b = (g_state.selected_body >= 0 && g_state.selected_body < NUM_BODIES) ? g_state.selected_body : 3;
        float eb = g_state.globe.enlarge_blend;

        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glUniform1i(uTexPremul, 1);

        // A) Carousel Browsing Nameplate below centered planet (visible during swiping & 1.0s dwell!)
        if (eb < 0.90f && g_carousel_label_textures[sel_b] != 0) {
            Vec3 act_p; float act_r = 0.04f, act_a = 1.0f;
            get_carousel_planet_pose(g_state.globe.active_slot, eb, &act_p, &act_r, &act_a);
            Vec3 lbl_pos = v3_sub(act_p, v3_scale(g_state.anchor_up, act_r + 0.036f));
            float la = (1.0f - smoothstepf(0.15f, 0.85f, eb)) * (1.0f - 0.85f * g_state.ui_open_blend);
            if (la > 0.01f) {
                float m_lm[16], m_lmvp[16];
                mat4_billboard_facing(m_lm, lbl_pos, head_center, g_state.anchor_up, 0.168f, 0.042f);
                mat4_mul(m_lmvp, vp, m_lm);
                glBindTexture(GL_TEXTURE_2D, g_carousel_label_textures[sel_b]);
                glUniformMatrix4fv(uTexMVP, 1, GL_FALSE, m_lmvp);
                glUniform4f(uTexTint, la, la, la, la);
                glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            }
        }

        // B) Tilted Frameless Sci-Fi Typography Panel to the right of the Enlarged Hero Globe!
        if (eb > 0.18f && g_scifi_panel_textures[sel_b] != 0) {
            float pa = smoothstepf(0.20f, 0.96f, eb) * (1.0f - 0.88f * g_state.ui_open_blend);
            if (pa > 0.01f) {
                float slide_rx = 0.118f + (1.0f - pa) * 0.022f;
                Vec3 panel_pos = ui_offset_world(slide_rx, 0.024f, 0.022f);
                float m_pm[16], m_pmvp[16];
                mat4_anchor_tilted_panel(m_pm, panel_pos, -0.21f, 0.236f, 0.177f);
                mat4_mul(m_pmvp, vp, m_pm);
                glBindTexture(GL_TEXTURE_2D, g_scifi_panel_textures[sel_b]);
                glUniformMatrix4fv(uTexMVP, 1, GL_FALSE, m_pmvp);
                glUniform4f(uTexTint, pa, pa, pa, pa);
                glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            }
        }

        glUniform1i(uTexPremul, 0);
    }

    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUniform1i(uTexPremul, 0);

    // 5a. Stationary Upper Champagne-Gold Crystal Triangle Toggle (▼ collapsed / ▲ expanded)
    GLuint tri_tex = g_toggle_textures[g_state.spatial_ui_expanded ? 1 : 0];
    if (tri_tex != 0) {
        Vec3 tri_pos = get_toggle_tri_world_pos();
        bool tri_flash = (g_state.toggle_flash_timer > 0.0f);
        float tri_sc = tri_flash ? 1.28f : (hovered_toggle ? 1.22f : 1.0f);
        float m_tmodel[16], m_tmvp[16];
        mat4_billboard_facing(m_tmodel, tri_pos, head_center, g_state.anchor_up, 0.035f * tri_sc, 0.035f * tri_sc);
        mat4_mul(m_tmvp, vp, m_tmodel);

        glBindTexture(GL_TEXTURE_2D, tri_tex);
        glUniformMatrix4fv(uTexMVP, 1, GL_FALSE, m_tmvp);
        if (tri_flash || hovered_toggle) {
            glUniform4f(uTexTint, 1.0f, 0.96f, 0.80f, 1.0f);
        } else {
            float idle_a = g_state.spatial_ui_expanded ? 0.90f : (on_moon ? 0.54f : 0.64f);
            glUniform4f(uTexTint, 1.0f, 1.0f, 1.0f, idle_a);
        }
        glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
    }

    // 5b. Spacious Curved-Arc Expanded HUD (3 Widely-Spaced Button Rows + Dedicated Bottom Status Slot)
    if (g_state.ui_open_blend > 0.02f) {
        float ub  = g_state.ui_open_blend;
        float usc = 0.88f + 0.12f * ub;

        // Dedicated non-overlapping bottom status slot (uy = -0.172m, well below staggered 🪐详细 & 🌕月球!)
        int bidx = g_state.active_banner_idx;
        if (g_state.banner_hold_timer > 0.0f && bidx > 0 && bidx < NUM_BANNERS && g_banner_textures[bidx] != 0) {
            Vec3 ban_pos = ui_offset_world(0.0f, -0.168f, 0.022f);
            float m_gm[16], m_gmvp[16];
            mat4_billboard_facing(m_gm, ban_pos, head_center, g_state.anchor_up, 0.268f * usc, 0.026f * usc);
            mat4_mul(m_gmvp, vp, m_gm);

            glBindTexture(GL_TEXTURE_2D, g_banner_textures[bidx]);
            glUniformMatrix4fv(uTexMVP, 1, GL_FALSE, m_gmvp);
            glUniform4f(uTexTint, 1.0f, 1.0f, 1.0f, 0.94f * ub);
            glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
        } else if (!in_detail && !in_launch && !in_tokyo) {
            int sel = on_moon ? 10 : g_state.selected_body;
            if (sel >= 0 && sel < NUM_INFO_CARDS && g_info_textures[sel] != 0) {
                Vec3 card_pos = ui_offset_world(0.0f, -0.176f, 0.020f);
                float m_cmodel[16], m_cmvp[16];
                mat4_billboard_facing(m_cmodel, card_pos, head_center, g_state.anchor_up, 0.192f * usc, 0.060f * usc);
                mat4_mul(m_cmvp, vp, m_cmodel);

                glBindTexture(GL_TEXTURE_2D, g_info_textures[sel]);
                glUniformMatrix4fv(uTexMVP, 1, GL_FALSE, m_cmvp);
                glUniform4f(uTexTint, 1.0f, 1.0f, 1.0f, 0.92f * ub);
                glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
            }
        }

        // Staggered Spatial Buttons ([9]=🪐详细, [11]=🌍地球, [10]=🌕月球, [12]=🗼东京)
        for (int btn = 0; btn < NUM_BUTTONS; ++btn) {
            if (!is_button_visible_in_current_mode(btn)) continue;
            int tex_idx = (btn == 11) ? 14 : ((btn == 12) ? 15 : btn); // [11]->🌍地球(14), [12]->🗼东京(15)!
            if (on_moon) {
                if (btn == 10 && g_btn_textures[11] != 0) {
                    tex_idx = 11; // 🌌 返回星系
                } else if (btn == 6) {
                    int want_t = (g_state.lunar_render_mode == 1) ? 13 : 12; // 13=🌕松软高精, 12=⚡初始省电
                    if (g_btn_textures[want_t] != 0) tex_idx = want_t;
                }
            } else if (in_detail) {
                if (btn == 9 && g_btn_textures[11] != 0) {
                    tex_idx = 11; // 🌌 返回星系
                }
            } else if (in_launch) {
                if (btn == 11 && g_btn_textures[11] != 0) {
                    tex_idx = 11; // 🌌 返回星系
                }
            } else if (in_tokyo) {
                if (btn == 12 && g_btn_textures[11] != 0) {
                    tex_idx = 11; // 🌌 返回星系
                }
            }
            if (g_btn_textures[tex_idx] == 0) continue;

            Vec3 bp = get_button_world_pos(btn);
            bool flashing = (g_state.active_button_flash == btn && g_state.button_flash_timer > 0.0f);
            bool hovered  = (hovered_btn == btn);
            float sc = (flashing ? 1.18f : (hovered ? 1.14f : 1.0f)) * usc;
            bool in_special = (on_moon || in_detail || in_launch || in_tokyo);
            float bw = (btn >= 9) ? 0.096f : ((in_special && btn >= 6) ? 0.092f : 0.068f);
            float bh = (btn >= 9) ? 0.0385f : ((in_special && btn >= 6) ? 0.034f : 0.026f);

            float m_bmodel[16], m_bmvp[16];
            mat4_billboard_facing(m_bmodel, bp, head_center, g_state.anchor_up, bw * sc, bh * sc);
            mat4_mul(m_bmvp, vp, m_bmodel);

            glBindTexture(GL_TEXTURE_2D, g_btn_textures[tex_idx]);
            glUniformMatrix4fv(uTexMVP, 1, GL_FALSE, m_bmvp);
            if (flashing || hovered) {
                glUniform4f(uTexTint, 1.0f, 0.95f, 0.78f, 1.0f * ub);
            } else {
                glUniform4f(uTexTint, 1.0f, 1.0f, 1.0f, (btn >= 9 ? 0.97f : 0.92f) * ub);
            }
            glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
        }
    }

    glEnable(GL_DEPTH_TEST);
    // 6. Beautified Full 3D Sculpted Starlight-Pearl Hand & Palm (Mode 0)
    if (g_state.hand_vis_mode == 0 && g_prog_hand != 0 &&
        (g_state.hands[0].tracked || g_state.hands[1].tracked)) {
        glUseProgram(g_prog_hand);
        glUniformMatrix4fv(g_hand_u.vp, 1, GL_FALSE, vp);
        glUniform3f(g_hand_u.eye_pos, eye_pos.x, eye_pos.y, eye_pos.z);
        glUniform3f(g_hand_u.sun_pos, sun_world.x, sun_world.y, sun_world.z);
        glUniform1f(g_hand_u.time, g_state.real_time);

        for (int h = 0; h < 2; ++h) {
            const HandData& hd = g_state.hands[h];
            if (!hd.tracked) continue;
            // Debounce 1..15 frame camera reflection / knee / blanket false-positives while semi-reclined during launch!
            float launch_hand_fade = 1.0f;
            if (in_launch && g_state.launch.launch_authorized && !g_state.spatial_ui_expanded) {
                if (hd.tracked_hold_sec < 0.24f) continue;
                launch_hand_fade = smoothstepf(0.24f, 0.50f, hd.tracked_hold_sec);
            }

            Vec3 forearm_dir = v3_norm(v3_sub(hd.cjoints[0], hd.cjoints[9]));
            float tips_flat[15] = {
                hd.cjoints[4].x,  hd.cjoints[4].y,  hd.cjoints[4].z,
                hd.cjoints[8].x,  hd.cjoints[8].y,  hd.cjoints[8].z,
                hd.cjoints[12].x, hd.cjoints[12].y, hd.cjoints[12].z,
                hd.cjoints[16].x, hd.cjoints[16].y, hd.cjoints[16].z,
                hd.cjoints[20].x, hd.cjoints[20].y, hd.cjoints[20].z
            };
            float rest_dim   = (1.0f - 0.80f * hd.rest_fade) * launch_hand_fade;
            float pinch_glow = hd.in_rest_zone ? 0.0f : clampf((0.056f - hd.pinch_dist) / (0.056f - 0.018f), 0.0f, 1.0f);
            float pose_glow  = (!hd.in_rest_zone && !on_moon &&
                                (hd.pose == GEST_OPEN_PALM || hd.pose == GEST_FIST || hd.pose == GEST_VICTORY_V)) ? 1.0f : 0.0f;

            glUniform3f(g_hand_u.wrist_pos, hd.cjoints[0].x, hd.cjoints[0].y, hd.cjoints[0].z);
            glUniform3f(g_hand_u.forearm_dir, forearm_dir.x, forearm_dir.y, forearm_dir.z);
            glUniform3f(g_hand_u.palm_pos, hd.palm_center.x, hd.palm_center.y, hd.palm_center.z);
            glUniform3f(g_hand_u.palm_normal, hd.palm_normal.x, hd.palm_normal.y, hd.palm_normal.z);
            glUniform3fv(g_hand_u.finger_tips, 5, tips_flat);
            glUniform3f(g_hand_u.pinch_pos, hd.pinch_pos.x, hd.pinch_pos.y, hd.pinch_pos.z);
            glUniform1f(g_hand_u.pinch_glow, pinch_glow);
            glUniform1f(g_hand_u.pose_glow, pose_glow);
            glUniform1f(g_hand_u.rest_dim, rest_dim);

            // Pass 0 (Tokyo Night Only): Subtle Holographic X-Ray Rim for hand segments passing INSIDE 3D skyscrapers!
            if (in_tokyo && !hd.in_rest_zone) {
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                glDepthMask(GL_FALSE);
                glDepthFunc(GL_GREATER);
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                glUniform1i(g_hand_u.depth_only, 0);
                glUniform1i(g_hand_u.xray_pass, 1);
                emit_sculpted_hand_geometry(hd);
            }
            glUniform1i(g_hand_u.xray_pass, 0);

            // Pass 1: Depth envelope pre-pass (occluded cleanly by 3D Tokyo buildings via GL_LESS; emerges out far side!)
            glDisable(GL_BLEND);
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            glDepthMask(GL_TRUE);
            glDepthFunc(GL_LESS);
            glUniform1i(g_hand_u.depth_only, 1);
            emit_sculpted_hand_geometry(hd);

            // Pass 2: Unified subsurface champagne-pearl shading pass
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glDepthMask(GL_FALSE);
            glDepthFunc(GL_EQUAL);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glUniform1i(g_hand_u.depth_only, 0);
            emit_sculpted_hand_geometry(hd);
        }

        glDepthFunc(GL_LESS);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_FALSE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    // 7. Left-Palm Holographic Wrist Menu Pills (Solar System mode)
    if (g_state.wrist_menu_open) {
        glUseProgram(g_prog_tex);
        glBindVertexArray(g_quad_mesh.vao);
        glActiveTexture(GL_TEXTURE0);
        for (int wb = 0; wb < NUM_WRIST_BTNS; ++wb) {
            if (g_wrist_textures[wb] == 0) continue;
            Vec3 wp = g_state.wrist_btn_pos[wb];
            float m_wm[16], m_wmvp[16];
            mat4_billboard_facing(m_wm, wp, head_center, cur_head_up, 0.048f, 0.022f);
            mat4_mul(m_wmvp, vp, m_wm);
            glBindTexture(GL_TEXTURE_2D, g_wrist_textures[wb]);
            glUniformMatrix4fv(uTexMVP, 1, GL_FALSE, m_wmvp);
            glUniform4f(uTexTint, 1.0f, 1.0f, 1.0f, 0.96f);
            glDrawElements(GL_TRIANGLES, g_quad_mesh.index_count, GL_UNSIGNED_SHORT, nullptr);
        }
    }

    // 8. Smooth Cinematic Cross-Fade Curtain
    if (g_state.scene_blackout > 0.004f) {
        draw_fullscreen_quad_tint(0.0f, 0.0f, 0.0f, g_state.scene_blackout, false);
    }

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}

// ============================================================================
// 8. JNI Entry Points for com.xreal.starhandxr.StarHandNative
// ============================================================================
extern "C" {

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeSetNebulaStageDir(
        JNIEnv* env, jclass /*clazz*/, jstring dir) {
    if (!dir) return;
    const char* cstr = env->GetStringUTFChars(dir, nullptr);
    if (cstr && cstr[0] != '\0') {
        snprintf(g_nebula_stage_dir, sizeof(g_nebula_stage_dir), "%s", cstr);
    }
    if (cstr) env->ReleaseStringUTFChars(dir, cstr);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeSetNebulaLibDir(
        JNIEnv* env, jclass /*clazz*/, jstring dir) {
    if (!dir) return;
    const char* cstr = env->GetStringUTFChars(dir, nullptr);
    if (cstr && cstr[0] != '\0') {
        snprintf(g_nebula_lib_dir, sizeof(g_nebula_lib_dir), "%s", cstr);
        populate_nebula_stage_symlinks(g_nebula_lib_dir);
    }
    if (cstr) env->ReleaseStringUTFChars(dir, cstr);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeSetServiceParams(
        JNIEnv* env, jclass /*clazz*/, jstring params) {
    pthread_mutex_lock(&g_state.lock);
    if (params) {
        const char* cstr = env->GetStringUTFChars(params, nullptr);
        if (cstr) {
            snprintf(g_state.service_params, sizeof(g_state.service_params), "%s", cstr);
            env->ReleaseStringUTFChars(params, cstr);
        }
    }
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativePrepareSession(
        JNIEnv* env, jclass /*clazz*/, jstring service_params) {
    g_stop_requested = false;
    g_api_cycle_count = 0;
    g_perc_fail_streak = 0;
    g_session_first_try_ns = now_monotonic_ns();
    pthread_mutex_lock(&g_state.lock);
    ensure_defaults_locked();
    g_state.x1_native_chip_mode = false;
    if (service_params) {
        const char* cstr = env->GetStringUTFChars(service_params, nullptr);
        if (cstr && cstr[0] != '\0') {
            snprintf(g_state.service_params, sizeof(g_state.service_params), "%s", cstr);
        }
        if (cstr) env->ReleaseStringUTFChars(service_params, cstr);
    }
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT jboolean JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeTryStartSessionSync(
        JNIEnv* env, jclass /*clazz*/, jobject context, jstring service_params) {
    if (!context) return JNI_FALSE;
    if (service_params) {
        const char* cstr = env->GetStringUTFChars(service_params, nullptr);
        if (cstr && cstr[0] != '\0') {
            pthread_mutex_lock(&g_state.lock);
            snprintf(g_state.service_params, sizeof(g_state.service_params), "%s", cstr);
            pthread_mutex_unlock(&g_state.lock);
        }
        if (cstr) env->ReleaseStringUTFChars(service_params, cstr);
    }
    bool ok = try_start_nrsdk_session_sync(env, context);
    return ok ? JNI_TRUE : JNI_FALSE;
}

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT     0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif

static GLuint link_glass_video_program() {
    GLuint p = link_program(kGlassVideoVS, kGlassVideoFS_ES3);
    if (p != 0) return p;
    GLuint vs = compile_shader(GL_VERTEX_SHADER, kGlassVideoVS_ES2);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kGlassVideoFS_ES2);
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "aPos");
    glBindAttribLocation(prog, 2, "aUV");
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    return prog;
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeOnSurfaceCreated(
        JNIEnv* env, jclass clazz, jobject context, jstring service_params) {
    g_stop_requested = false;
    pthread_mutex_lock(&g_state.lock);
    ensure_defaults_locked();
    if (service_params) {
        const char* cstr = env->GetStringUTFChars(service_params, nullptr);
        if (cstr && cstr[0] != '\0') {
            snprintf(g_state.service_params, sizeof(g_state.service_params), "%s", cstr);
        }
        if (cstr) env->ReleaseStringUTFChars(service_params, cstr);
    }
    pthread_mutex_unlock(&g_state.lock);

    // Clear stale GL texture & FBO IDs from any previous EGL surface context before re-uploading
    memset(g_info_textures,           0, sizeof(g_info_textures));
    memset(g_btn_textures,            0, sizeof(g_btn_textures));
    memset(g_banner_textures,         0, sizeof(g_banner_textures));
    memset(g_wrist_textures,          0, sizeof(g_wrist_textures));
    memset(g_planet_textures,         0, sizeof(g_planet_textures));
    memset(g_toggle_textures,         0, sizeof(g_toggle_textures));
    memset(g_scifi_panel_textures,    0, sizeof(g_scifi_panel_textures));
    memset(g_carousel_label_textures, 0, sizeof(g_carousel_label_textures));
    memset(g_cockpit_pbr_tex,         0, sizeof(g_cockpit_pbr_tex));
    memset(g_launch_ui_tex,           0, sizeof(g_launch_ui_tex));
    g_cockpit_body_mesh      = MeshGL{};
    g_cockpit_glass_mesh     = MeshGL{};
    g_right_glass_video_mesh = MeshGL{};
    g_tower_upper_mesh       = MeshGL{};
    g_launch_base_mesh       = MeshGL{};
    g_spaceport_terrain_mesh = MeshGL{};
    g_launch_cloud_mesh      = MeshGL{};
    g_tokyo_city_mesh        = MeshGL{};
    g_tokyo_atlas_tex        = 0;
    pthread_mutex_lock(&g_state.lock);
    g_state.cockpit_tex_uploaded = false;
    g_state.tokyo_tex_uploaded   = false;
    pthread_mutex_unlock(&g_state.lock);
    g_launch_video_oes_tex = 0;
    g_launch_cloud_vol_tex = 0;
    g_launch_puff_tex = 0;
    g_ribbon_vao = 0;
    g_ribbon_vbo = 0;
    g_lunar_regolith_albedo_tex = 0;
    g_lunar_regolith_normal_tex = 0;
    g_lunar_shadow_fbo = 0;
    g_lunar_smap_near_tex = 0;
    g_lunar_smap_far_tex = 0;
    g_lunar_shadows_dirty = true;
    g_highres_lunar_gpu_ready = false;
    g_lunar_terrain_mesh = MeshGL{};
    g_lunar_classic_mesh = MeshGL{};
    for (int k = 0; k < NUM_ROCK_ARCHETYPES; ++k) {
        g_lunar_rock_meshes[k] = MeshGL{};
        g_lunar_rock_inst_vbos[k] = 0;
    }
    g_splat_data_tex = 0;
    g_splat_gpu_uploaded_id = 0;
    g_splat_vbo_sort_seq = 0;
    g_hw_aniso_queried = false;
    g_hw_max_anisotropy = 0.0f;
    g_msaa_fbo = g_msaa_color_rbo = g_msaa_depth_rbo = 0;
    g_msaa_w = g_msaa_h = 0;
    g_msaa_ready = false;
    g_scale_fbo = g_scale_color_tex = g_scale_depth_rbo = 0;
    g_scale_w = g_scale_h = 0;
    g_scale_ready = false;

    g_prog_planet           = link_program(kPlanetVS, kPlanetFS);
    g_prog_ribbon           = link_program(kRibbonVS, kRibbonFS);
    g_prog_shell            = link_program(kShellVS, kShellFS);
    g_prog_solid            = link_program(kSolidVS, kSolidFS);
    g_prog_tex              = link_program(kTexVS, kTexFS);
    g_prog_hand             = link_program(kHandVS, kHandFS);
    g_prog_lunar            = link_program(kLunarVS, kLunarFS);
    g_prog_lunar_classic    = link_program(kLunarClassicVS, kLunarClassicFS);
    g_prog_lunar_shadow     = link_program(kLunarShadowVS, kLunarShadowFS);
    g_prog_lunar_sky        = link_program(kLunarSkyVS, kLunarSkyFS);
    g_prog_lunar_vacuum_sky = link_program(kLunarVacuumSkyVS, kLunarVacuumSkyFS);
    g_prog_splat            = link_program(kSplatVS, kSplatFS);
    g_prog_launch_sky       = link_program(kLaunchSkyVS, kLaunchSkyFS);
    g_prog_launch_clouds    = link_program(kLaunchCloudPuffVS, kLaunchCloudPuffFS);
    g_prog_cockpit_pbr      = link_program(kCockpitPbrVS, kCockpitPbrFS);
    g_prog_glass_video      = link_glass_video_program();
    g_prog_tokyo_city       = link_program(kTokyoCityVS, kTokyoCityFS);

    glUseProgram(g_prog_planet);
    glUniform1i(glGetUniformLocation(g_prog_planet, "uPlanetTex"), 0);
    glUniform1i(glGetUniformLocation(g_prog_planet, "uAuxTex"), 1);
    glUniform1i(glGetUniformLocation(g_prog_planet, "uMoonSkyMode"), 0);
    glUniform1f(glGetUniformLocation(g_prog_planet, "uPlanetOpacity"), 1.0f);
    glUseProgram(g_prog_lunar);
    glUniform1i(glGetUniformLocation(g_prog_lunar, "uRegAlbedoTex"), 0);
    glUniform1i(glGetUniformLocation(g_prog_lunar, "uRegNormalTex"), 1);
    glUniform1i(glGetUniformLocation(g_prog_lunar, "uShadowNear"), 2);
    glUniform1i(glGetUniformLocation(g_prog_lunar, "uShadowFar"), 3);
    glUseProgram(g_prog_lunar_classic);
    glUniform1i(glGetUniformLocation(g_prog_lunar_classic, "uMoonTex"), 0);
    glUseProgram(g_prog_lunar_sky);
    glUniform1f(glGetUniformLocation(g_prog_lunar_sky, "uStarGain"), 1.0f);
    glUseProgram(g_prog_splat);
    glUniform1i(glGetUniformLocation(g_prog_splat, "uSplatTex"), 0);
    glUseProgram(0);

    g_hand_u.vp             = glGetUniformLocation(g_prog_hand, "uVP");
    g_hand_u.model          = glGetUniformLocation(g_prog_hand, "uModel");
    g_hand_u.is_bone        = glGetUniformLocation(g_prog_hand, "uIsBone");
    g_hand_u.bone_params    = glGetUniformLocation(g_prog_hand, "uBoneParams");
    g_hand_u.sphere_pos_rad = glGetUniformLocation(g_prog_hand, "uSpherePosRad");
    g_hand_u.depth_only     = glGetUniformLocation(g_prog_hand, "uDepthOnly");
    g_hand_u.eye_pos        = glGetUniformLocation(g_prog_hand, "uEyePos");
    g_hand_u.sun_pos        = glGetUniformLocation(g_prog_hand, "uSunPos");
    g_hand_u.time           = glGetUniformLocation(g_prog_hand, "uTime");
    g_hand_u.wrist_pos      = glGetUniformLocation(g_prog_hand, "uWristPos");
    g_hand_u.forearm_dir    = glGetUniformLocation(g_prog_hand, "uForearmDir");
    g_hand_u.palm_pos       = glGetUniformLocation(g_prog_hand, "uPalmPos");
    g_hand_u.palm_normal    = glGetUniformLocation(g_prog_hand, "uPalmNormal");
    g_hand_u.finger_tips    = glGetUniformLocation(g_prog_hand, "uFingerTips");
    g_hand_u.pinch_pos      = glGetUniformLocation(g_prog_hand, "uPinchPos");
    g_hand_u.pinch_glow     = glGetUniformLocation(g_prog_hand, "uPinchGlow");
    g_hand_u.pose_glow      = glGetUniformLocation(g_prog_hand, "uPoseGlow");
    g_hand_u.rest_dim       = glGetUniformLocation(g_prog_hand, "uRestDim");
    g_hand_u.xray_pass      = glGetUniformLocation(g_prog_hand, "uXrayPass");

    g_tokyo_u.mvp           = glGetUniformLocation(g_prog_tokyo_city, "uMVP");
    g_tokyo_u.model         = glGetUniformLocation(g_prog_tokyo_city, "uModel");
    g_tokyo_u.eye_pos       = glGetUniformLocation(g_prog_tokyo_city, "uEyePos");
    g_tokyo_u.city_up       = glGetUniformLocation(g_prog_tokyo_city, "uCityUp");
    g_tokyo_u.time          = glGetUniformLocation(g_prog_tokyo_city, "uTime");
    g_tokyo_u.atlas_tex     = glGetUniformLocation(g_prog_tokyo_city, "uAtlasTex");
    g_tokyo_u.hand_pts      = glGetUniformLocation(g_prog_tokyo_city, "uHandPts");
    g_tokyo_u.hand_types    = glGetUniformLocation(g_prog_tokyo_city, "uHandTypes");
    g_tokyo_u.hand_count    = glGetUniformLocation(g_prog_tokyo_city, "uHandCount");
    glUseProgram(g_prog_tokyo_city);
    glUniform1i(g_tokyo_u.atlas_tex, 0);
    glUseProgram(0);

    // Cache all Earth Launch & Planet shader uniform locations ONCE at init (zero per-frame string lookups!)
    g_launch_u.planet_mvp           = glGetUniformLocation(g_prog_planet, "uMVP");
    g_launch_u.planet_model         = glGetUniformLocation(g_prog_planet, "uModel");
    g_launch_u.planet_body_id       = glGetUniformLocation(g_prog_planet, "uBodyId");
    g_launch_u.planet_time          = glGetUniformLocation(g_prog_planet, "uTime");
    g_launch_u.planet_sun_pos       = glGetUniformLocation(g_prog_planet, "uSunPos");
    g_launch_u.planet_eye_pos       = glGetUniformLocation(g_prog_planet, "uEyePos");
    g_launch_u.planet_base_col      = glGetUniformLocation(g_prog_planet, "uBaseColor");
    g_launch_u.planet_acc_col       = glGetUniformLocation(g_prog_planet, "uAccentColor");
    g_launch_u.planet_highlight     = glGetUniformLocation(g_prog_planet, "uHighlight");
    g_launch_u.planet_tex           = glGetUniformLocation(g_prog_planet, "uPlanetTex");
    g_launch_u.planet_aux_tex       = glGetUniformLocation(g_prog_planet, "uAuxTex");
    g_launch_u.planet_cloud_vol     = glGetUniformLocation(g_prog_planet, "uCloudVolTex");
    g_launch_u.planet_has_tex       = glGetUniformLocation(g_prog_planet, "uHasPlanetTex");
    g_launch_u.planet_has_aux       = glGetUniformLocation(g_prog_planet, "uHasAuxTex");
    g_launch_u.planet_has_cloud_vol = glGetUniformLocation(g_prog_planet, "uHasCloudVol");
    g_launch_u.planet_moon_sky      = glGetUniformLocation(g_prog_planet, "uMoonSkyMode");
    g_launch_u.planet_opacity       = glGetUniformLocation(g_prog_planet, "uPlanetOpacity");
    g_launch_u.planet_perf_lite     = glGetUniformLocation(g_prog_planet, "uPerfLite");
    glUseProgram(g_prog_planet);
    glUniform1i(g_launch_u.planet_cloud_vol, 2);
    glUniform1i(g_launch_u.planet_has_cloud_vol, 0);
    glUniform1i(g_launch_u.planet_perf_lite, g_state.perf_lite_mode ? 1 : 0);

    g_launch_u.lsky_mvp             = glGetUniformLocation(g_prog_lunar_sky, "uMVP");
    g_launch_u.lsky_twinkle         = glGetUniformLocation(g_prog_lunar_sky, "uTwinkle");
    g_launch_u.lsky_gain            = glGetUniformLocation(g_prog_lunar_sky, "uStarGain");

    g_launch_u.sky_vol_tex      = glGetUniformLocation(g_prog_launch_sky, "uCloudVolTex");
    g_launch_u.sky_cam_right    = glGetUniformLocation(g_prog_launch_sky, "uCamRight");
    g_launch_u.sky_cam_up       = glGetUniformLocation(g_prog_launch_sky, "uCamUp");
    g_launch_u.sky_cam_fwd      = glGetUniformLocation(g_prog_launch_sky, "uCamFwd");
    g_launch_u.sky_fov_tan      = glGetUniformLocation(g_prog_launch_sky, "uFovTan");
    g_launch_u.sky_launch_right = glGetUniformLocation(g_prog_launch_sky, "uLaunchRight");
    g_launch_u.sky_world_zenith = glGetUniformLocation(g_prog_launch_sky, "uWorldZenith");
    g_launch_u.sky_launch_ahead = glGetUniformLocation(g_prog_launch_sky, "uLaunchAhead");
    g_launch_u.sky_sun_dir      = glGetUniformLocation(g_prog_launch_sky, "uSunDir");
    g_launch_u.sky_time         = glGetUniformLocation(g_prog_launch_sky, "uTime");
    g_launch_u.sky_ship_alt     = glGetUniformLocation(g_prog_launch_sky, "uShipAltM");
    g_launch_u.sky_day_exp      = glGetUniformLocation(g_prog_launch_sky, "uDayExposure");
    g_launch_u.sky_space_blend  = glGetUniformLocation(g_prog_launch_sky, "uSpaceBlend");
    g_launch_u.sky_red_burst    = glGetUniformLocation(g_prog_launch_sky, "uRedBurst");
    g_launch_u.sky_flame_glow   = glGetUniformLocation(g_prog_launch_sky, "uFlameGlow");
    g_launch_u.sky_steam        = glGetUniformLocation(g_prog_launch_sky, "uSteamDensity");
    g_launch_u.sky_smoke_phase  = glGetUniformLocation(g_prog_launch_sky, "uSmokePhase");
    g_launch_u.sky_oms          = glGetUniformLocation(g_prog_launch_sky, "uOmsBluePulse");
    glUseProgram(g_prog_launch_sky);
    glUniform1i(g_launch_u.sky_vol_tex, 0);

    g_launch_u.cld_puff_tex     = glGetUniformLocation(g_prog_launch_clouds, "uPuffTex");
    g_launch_u.cld_vp           = glGetUniformLocation(g_prog_launch_clouds, "uVP");
    g_launch_u.cld_eye_orig     = glGetUniformLocation(g_prog_launch_clouds, "uEyeOrigin");
    g_launch_u.cld_eye_pos      = glGetUniformLocation(g_prog_launch_clouds, "uEyePos");
    g_launch_u.cld_launch_right = glGetUniformLocation(g_prog_launch_clouds, "uLaunchRight");
    g_launch_u.cld_world_zenith = glGetUniformLocation(g_prog_launch_clouds, "uWorldZenith");
    g_launch_u.cld_launch_ahead = glGetUniformLocation(g_prog_launch_clouds, "uLaunchAhead");
    g_launch_u.cld_cam_right    = glGetUniformLocation(g_prog_launch_clouds, "uCamRight");
    g_launch_u.cld_cam_up       = glGetUniformLocation(g_prog_launch_clouds, "uCamUp");
    g_launch_u.cld_cam_fwd      = glGetUniformLocation(g_prog_launch_clouds, "uCamFwd");
    g_launch_u.cld_sun_dir      = glGetUniformLocation(g_prog_launch_clouds, "uSunDir");
    g_launch_u.cld_ship_alt     = glGetUniformLocation(g_prog_launch_clouds, "uShipAltM");
    g_launch_u.cld_time         = glGetUniformLocation(g_prog_launch_clouds, "uTime");
    g_launch_u.cld_day_exp      = glGetUniformLocation(g_prog_launch_clouds, "uDayExposure");
    g_launch_u.cld_space_blend  = glGetUniformLocation(g_prog_launch_clouds, "uSpaceBlend");
    g_launch_u.cld_red_burst    = glGetUniformLocation(g_prog_launch_clouds, "uRedBurst");
    g_launch_u.cld_flame_glow   = glGetUniformLocation(g_prog_launch_clouds, "uFlameGlow");
    g_launch_u.cld_steam        = glGetUniformLocation(g_prog_launch_clouds, "uSteamDensity");
    g_launch_u.cld_smoke_phase  = glGetUniformLocation(g_prog_launch_clouds, "uSmokePhase");
    glUseProgram(g_prog_launch_clouds);
    glUniform1i(g_launch_u.cld_puff_tex, 0);

    g_launch_u.pbr_mvp          = glGetUniformLocation(g_prog_cockpit_pbr, "uMVP");
    g_launch_u.pbr_model        = glGetUniformLocation(g_prog_cockpit_pbr, "uModel");
    g_launch_u.pbr_mode         = glGetUniformLocation(g_prog_cockpit_pbr, "uMode");
    g_launch_u.pbr_eye_pos      = glGetUniformLocation(g_prog_cockpit_pbr, "uEyePos");
    g_launch_u.pbr_sun_dir      = glGetUniformLocation(g_prog_cockpit_pbr, "uSunDir");
    g_launch_u.pbr_world_zenith = glGetUniformLocation(g_prog_cockpit_pbr, "uWorldZenith");
    g_launch_u.pbr_time         = glGetUniformLocation(g_prog_cockpit_pbr, "uTime");
    g_launch_u.pbr_day_exp      = glGetUniformLocation(g_prog_cockpit_pbr, "uDayExposure");
    g_launch_u.pbr_space_blend  = glGetUniformLocation(g_prog_cockpit_pbr, "uSpaceBlend");
    g_launch_u.pbr_red_burst    = glGetUniformLocation(g_prog_cockpit_pbr, "uRedBurst");
    g_launch_u.pbr_flame_glow   = glGetUniformLocation(g_prog_cockpit_pbr, "uFlameGlow");
    g_launch_u.pbr_steam        = glGetUniformLocation(g_prog_cockpit_pbr, "uSteamDensity");
    g_launch_u.pbr_smoke_phase  = glGetUniformLocation(g_prog_cockpit_pbr, "uSmokePhase");
    g_launch_u.pbr_ship_alt     = glGetUniformLocation(g_prog_cockpit_pbr, "uShipAltM");
    g_launch_u.pbr_check_ratio  = glGetUniformLocation(g_prog_cockpit_pbr, "uCheckReadyRatio");
    g_launch_u.pbr_base_tex     = glGetUniformLocation(g_prog_cockpit_pbr, "uBaseTex");
    g_launch_u.pbr_mr_tex       = glGetUniformLocation(g_prog_cockpit_pbr, "uMRTex");
    g_launch_u.pbr_emis_tex     = glGetUniformLocation(g_prog_cockpit_pbr, "uEmissiveTex");
    glUseProgram(g_prog_cockpit_pbr);
    glUniform1i(g_launch_u.pbr_base_tex, 0);
    glUniform1i(g_launch_u.pbr_mr_tex,   1);
    glUniform1i(g_launch_u.pbr_emis_tex, 2);

    g_launch_u.vid_tex          = glGetUniformLocation(g_prog_glass_video, "uVideoTex");
    g_launch_u.vid_standby_tex  = glGetUniformLocation(g_prog_glass_video, "uStandbyTex");
    g_launch_u.vid_active       = glGetUniformLocation(g_prog_glass_video, "uVideoActive");
    g_launch_u.vid_mvp          = glGetUniformLocation(g_prog_glass_video, "uMVP");
    g_launch_u.vid_st_mat       = glGetUniformLocation(g_prog_glass_video, "uStMat");
    g_launch_u.vid_red_burst    = glGetUniformLocation(g_prog_glass_video, "uRedBurst");
    g_launch_u.vid_time         = glGetUniformLocation(g_prog_glass_video, "uTime");
    g_launch_u.vid_close_prog   = glGetUniformLocation(g_prog_glass_video, "uCloseProgress");
    g_launch_u.vid_quad_exp     = glGetUniformLocation(g_prog_glass_video, "uQuadExpand");
    glUseProgram(g_prog_glass_video);
    glUniform1i(g_launch_u.vid_tex, 0);
    glUniform1i(g_launch_u.vid_standby_tex, 1);
    glUseProgram(0);

    // Adaptive mesh tessellation: streamlined smooth LOD on Beam Pro (perf_lite_mode), ultra-dense on flagship!
    if (g_state.perf_lite_mode) {
        build_sphere_mesh(&g_sphere_mesh, 40, 60);
        build_sphere_mesh_u32(&g_hero_sphere_mesh, 64, 96);
        build_sphere_mesh(&g_joint_sphere_mesh, 10, 12);
        build_cylinder_mesh(&g_cyl_mesh, 12);
        build_ring_mesh(&g_ring_mesh, 0.48f, 1.0f, 128);
    } else {
        build_sphere_mesh(&g_sphere_mesh, 64, 96);
        build_sphere_mesh_u32(&g_hero_sphere_mesh, 128, 192);
        build_sphere_mesh(&g_joint_sphere_mesh, 16, 20);
        build_cylinder_mesh(&g_cyl_mesh, 20);
        build_ring_mesh(&g_ring_mesh, 0.48f, 1.0f, 192);
    }
    build_quad_mesh(&g_quad_mesh);
    build_orbit_and_asteroids();
    {
        glGenVertexArrays(1, &g_ribbon_vao);
        glGenBuffers(1, &g_ribbon_vbo);
        glBindVertexArray(g_ribbon_vao);
        glBindBuffer(GL_ARRAY_BUFFER, g_ribbon_vbo);
        glBufferData(GL_ARRAY_BUFFER, 49152 * sizeof(float), nullptr, GL_STREAM_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(7 * sizeof(float)));
        glBindVertexArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    build_lunar_terrain_and_stars();
    build_cockpit_glass_mesh(&g_cockpit_glass_mesh);
    build_right_glass_conformal_video_mesh(&g_right_glass_video_mesh);
    build_launch_base_complex_mesh(&g_launch_base_mesh);
    build_spaceport_terrain_mesh(&g_spaceport_terrain_mesh);
    build_launch_cloud_field(&g_launch_cloud_mesh);
    build_launch_cloud_textures();

    // Load baked Earth Launch 3D models (Spacecraft Cockpit + Control Tower Upper Half) & init OES Video Surface!
    if (env && context) {
        jclass ctx_cls = env->GetObjectClass(context);
        if (ctx_cls) {
            jmethodID get_assets_mid = env->GetMethodID(ctx_cls, "getAssets", "()Landroid/content/res/AssetManager;");
            if (get_assets_mid) {
                jobject j_asset_mgr = env->CallObjectMethod(context, get_assets_mid);
                if (!env->ExceptionCheck() && j_asset_mgr) {
                    AAssetManager* amgr = AAssetManager_fromJava(env, j_asset_mgr);
                    if (amgr) {
                        load_smsh_mesh_from_assets(amgr, "earth_launch/cockpit_body.bin", &g_cockpit_body_mesh);
                        load_smsh_mesh_from_assets(amgr, "earth_launch/tower_upper.bin",  &g_tower_upper_mesh);
                        load_smsh_mesh_from_assets(amgr, "tokyo_night/tokyo_city.bin",    &g_tokyo_city_mesh);
                    }
                    env->DeleteLocalRef(j_asset_mgr);
                } else {
                    env->ExceptionClear();
                }
            }
            env->DeleteLocalRef(ctx_cls);
        }

        glGenTextures(1, &g_launch_video_oes_tex);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, g_launch_video_oes_tex);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, 0);
        while (glGetError() != GL_NO_ERROR) {}

        if (clazz) {
            jmethodID init_vid_mid = env->GetStaticMethodID(
                    clazz, "initLaunchVideoSurfaceOnGlThread", "(Landroid/content/Context;I)V");
            if (init_vid_mid) {
                env->CallStaticVoidMethod(clazz, init_vid_mid, context, (jint)g_launch_video_oes_tex);
                if (env->ExceptionCheck()) env->ExceptionClear();
            } else {
                env->ExceptionClear();
            }
        }
    }

    g_msaa_ready = false;
    g_msaa_fbo = 0;

    LOGI("Surface initialized: planet=%u lunar=%u launchSky=%u cockpitPbr=%u glassVid=%u oesTex=%u",
         g_prog_planet, g_prog_lunar, g_prog_launch_sky, g_prog_cockpit_pbr, g_prog_glass_video, g_launch_video_oes_tex);
    g_last_frame_ns = now_monotonic_ns();
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeUploadTexture(
        JNIEnv* env, jclass /*clazz*/, jint category, jint index, jobject bitmap) {
    if (!bitmap) return;
    AndroidBitmapInfo info;
    if (AndroidBitmap_getInfo(env, bitmap, &info) < 0) return;
    void* pixels = nullptr;
    if (AndroidBitmap_lockPixels(env, bitmap, &pixels) < 0 || !pixels) return;

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    // Chunked streaming upload (256-row strips) for >= 2K/4K textures to prevent GPU driver staging OOM!
    const uint32_t w = info.width;
    const uint32_t h = info.height;
    const uint32_t stride = (info.stride >= w * 4u) ? info.stride : (w * 4u);
    if ((uint64_t)w * (uint64_t)h >= (uint64_t)(2048u * 1024u) && stride == w * 4u) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)w, (GLsizei)h,
                     0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        constexpr uint32_t kStripRows = 256u;
        const uint8_t* base = static_cast<const uint8_t*>(pixels);
        for (uint32_t y = 0; y < h; y += kStripRows) {
            uint32_t rows = ((y + kStripRows) <= h) ? kStripRows : (h - y);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, (GLint)y, (GLsizei)w, (GLsizei)rows,
                            GL_RGBA, GL_UNSIGNED_BYTE, base + (size_t)y * (size_t)stride);
        }
    } else {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)w, (GLsizei)h,
                     0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    }

    // Full Trilinear Mipmapping + Sticky-Error-Safe Hardware Max Anisotropic Filtering (>= 8x/16x)
    bool wrap_s = (category == 4 && index >= 0 && index <= 11) || (category == 9);
    bool wrap_t = (category == 9);
    const char* log_tag = (category == 4 && index == 4) ? "planets/mars.jpg (4K upload)" : nullptr;
    apply_trilinear_aniso_2d(tex, wrap_s ? GL_REPEAT : GL_CLAMP_TO_EDGE, wrap_t ? GL_REPEAT : GL_CLAMP_TO_EDGE, log_tag);

    glBindTexture(GL_TEXTURE_2D, 0);
    AndroidBitmap_unlockPixels(env, bitmap);

    if (category == 0 && index >= 0 && index < NUM_INFO_CARDS) {
        if (g_info_textures[index]) glDeleteTextures(1, &g_info_textures[index]);
        g_info_textures[index] = tex;
    } else if (category == 1 && index >= 0 && index < NUM_BTN_TEX) {
        if (g_btn_textures[index]) glDeleteTextures(1, &g_btn_textures[index]);
        g_btn_textures[index] = tex;
    } else if (category == 2 && index >= 0 && index < NUM_BANNERS) {
        if (g_banner_textures[index]) glDeleteTextures(1, &g_banner_textures[index]);
        g_banner_textures[index] = tex;
    } else if (category == 3 && index >= 0 && index < NUM_WRIST_BTNS) {
        if (g_wrist_textures[index]) glDeleteTextures(1, &g_wrist_textures[index]);
        g_wrist_textures[index] = tex;
    } else if (category == 4 && index >= 0 && index < NUM_PLANET_TEX) {
        if (g_planet_textures[index]) glDeleteTextures(1, &g_planet_textures[index]);
        g_planet_textures[index] = tex;
    } else if (category == 5 && index >= 0 && index < 2) {
        if (g_toggle_textures[index]) glDeleteTextures(1, &g_toggle_textures[index]);
        g_toggle_textures[index] = tex;
    } else if (category == 6 && index >= 0 && index < NUM_BODIES) {
        if (g_scifi_panel_textures[index]) glDeleteTextures(1, &g_scifi_panel_textures[index]);
        g_scifi_panel_textures[index] = tex;
    } else if (category == 7 && index >= 0 && index < NUM_BODIES) {
        if (g_carousel_label_textures[index]) glDeleteTextures(1, &g_carousel_label_textures[index]);
        g_carousel_label_textures[index] = tex;
    } else if (category == 8 && index >= 0 && index < NUM_LAUNCH_UI_TEX) {
        if (g_launch_ui_tex[index]) glDeleteTextures(1, &g_launch_ui_tex[index]);
        g_launch_ui_tex[index] = tex;
    } else if (category == 9 && index >= 0 && index < 3) {
        if (g_cockpit_pbr_tex[index]) glDeleteTextures(1, &g_cockpit_pbr_tex[index]);
        g_cockpit_pbr_tex[index] = tex;
        pthread_mutex_lock(&g_state.lock);
        g_state.cockpit_tex_uploaded = true;
        pthread_mutex_unlock(&g_state.lock);
    } else if (category == 10 && index == 0) {
        if (g_tokyo_atlas_tex) glDeleteTextures(1, &g_tokyo_atlas_tex);
        g_tokyo_atlas_tex = tex;
        pthread_mutex_lock(&g_state.lock);
        g_state.tokyo_tex_uploaded = true;
        pthread_mutex_unlock(&g_state.lock);
    } else {
        glDeleteTextures(1, &tex);
    }
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeRenderStereoFrame(
        JNIEnv* env, jclass clazz, jint width, jint height) {
    // On-demand lazy loading of scene-specific heavy 2K/4K textures (saves ~95MB peak startup RAM!)
    int lazy_scene_req = 0;
    pthread_mutex_lock(&g_state.lock);
    if ((g_state.scene_mode == SCENE_EARTH_LAUNCH || g_state.target_scene_mode == SCENE_EARTH_LAUNCH) &&
        !g_state.cockpit_tex_uploaded) {
        g_state.cockpit_tex_uploaded = true;
        lazy_scene_req = 3;
    } else if ((g_state.scene_mode == SCENE_TOKYO_NIGHT || g_state.target_scene_mode == SCENE_TOKYO_NIGHT) &&
               !g_state.tokyo_tex_uploaded) {
        g_state.tokyo_tex_uploaded = true;
        lazy_scene_req = 4;
    }
    pthread_mutex_unlock(&g_state.lock);
    if (lazy_scene_req != 0 && env && clazz) {
        static jmethodID s_lazy_tex_mid = nullptr;
        if (!s_lazy_tex_mid) {
            s_lazy_tex_mid = env->GetStaticMethodID(clazz, "ensureSceneHeavyTexturesOnGlThread", "(I)V");
            if (env->ExceptionCheck()) { env->ExceptionClear(); s_lazy_tex_mid = nullptr; }
        }
        if (s_lazy_tex_mid) {
            env->CallStaticVoidMethod(clazz, s_lazy_tex_mid, (jint)lazy_scene_req);
            if (env->ExceptionCheck()) env->ExceptionClear();
        }
    }

    bool need_launch_vid = (g_state.scene_mode == SCENE_EARTH_LAUNCH) ||
                           (g_state.target_scene_mode == SCENE_EARTH_LAUNCH) ||
                           (g_state.launch.pending_video_cmd != 0);
    if (need_launch_vid && env && clazz) {
        static jmethodID s_upd_vid_mid = nullptr;
        if (!s_upd_vid_mid) {
            s_upd_vid_mid = env->GetStaticMethodID(clazz, "updateLaunchVideoOnGlThread", "()V");
            if (env->ExceptionCheck()) { env->ExceptionClear(); s_upd_vid_mid = nullptr; }
        }
        if (s_upd_vid_mid) {
            env->CallStaticVoidMethod(clazz, s_upd_vid_mid);
            if (env->ExceptionCheck()) env->ExceptionClear();
        }
    }

    uint64_t now_ns = now_monotonic_ns();
    float raw_dt = (g_last_frame_ns > 0) ? (float)(now_ns - g_last_frame_ns) * 1e-9f : (1.0f / 72.0f);
    float dt = (raw_dt <= 0.0f || raw_dt > 0.1f) ? (1.0f / 72.0f) : raw_dt;
    g_last_frame_ns = now_ns;

    // Periodic lightweight FPS & frame-time monitor during Earth Launch (logs once per 2s)
    if (g_state.scene_mode == SCENE_EARTH_LAUNCH && raw_dt > 0.0f && raw_dt < 0.5f) {
        static float s_acc_sec = 0.0f;
        static int   s_acc_frames = 0;
        s_acc_sec += raw_dt;
        s_acc_frames += 1;
        if (s_acc_sec >= 2.0f) {
            float fps = (float)s_acc_frames / s_acc_sec;
            LOGI("[EarthLaunchPerf] FPS=%.1f avgFrameMs=%.2f alt=%.1fm sync=%.1fs",
                 fps, (s_acc_sec * 1000.0f) / (float)s_acc_frames,
                 g_state.launch.ship_alt_m, g_state.launch.sync_sec);
            s_acc_sec = 0.0f;
            s_acc_frames = 0;
        }
    }

    update_scene_and_interactions(dt);

    if (g_state.scene_mode == SCENE_MOON_SURFACE) {
        if (g_state.lunar_render_mode == 2) {
            prepare_splats_for_stereo_frame();
        } else if (g_state.lunar_render_mode == 0) {
            ensure_highres_lunar_gpu_built();
            ensure_lunar_shadow_maps_baked();
        }
    }

    int disp_mode = 0;
    pthread_mutex_lock(&g_state.lock);
    disp_mode = g_state.stereo_display_mode;
    pthread_mutex_unlock(&g_state.lock);

#ifdef BEAM_PRO_EDITION
    // Dedicated Beam Pro Smooth Edition:
    //  - Zero 4x MSAA everywhere; Moon renders at crisp native 1.0x 3840x1080 with 100% original shaders!
    //  - Earth Launch renders into a 0.66x FBO and hardware-linear upscales for smooth launch frame rates.
    const bool want_scale_fbo = (g_state.scene_mode == SCENE_EARTH_LAUNCH);
    int render_w = width;
    int render_h = height;
    if (want_scale_fbo) {
        int sw = ((int)(width * 0.66f) + 3) & ~3;
        int sh = ((int)(height * 0.66f) + 1) & ~1;
        if (sw >= 640 && sh >= 360) {
            ensure_lite_scale_fbo(sw, sh);
            if (g_scale_ready) {
                render_w = sw;
                render_h = sh;
            }
        }
    }
    const bool bind_scale = (want_scale_fbo && g_scale_ready && render_w != width);
    const bool bind_msaa = false;
    glBindFramebuffer(GL_FRAMEBUFFER, bind_scale ? g_scale_fbo : 0);
#else
    const bool use_msaa = !g_state.perf_lite_mode && (g_state.scene_mode != SCENE_EARTH_LAUNCH);
    if (use_msaa) {
        ensure_msaa_fbo(width, height);
    }
    const bool bind_msaa = (use_msaa && g_msaa_ready);
    const bool bind_scale = false;
    int render_w = width;
    int render_h = height;
    glBindFramebuffer(GL_FRAMEBUFFER, bind_msaa ? g_msaa_fbo : 0);
#endif

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    int r_eye_w = render_w / 2;
    int r_eye_h = render_h;

    if (disp_mode == 2) {
        // Mode 2: 1920x1080 2D Spatial Single-Screen (no left/right split, XREAL One plug-and-play!)
        render_eye_scene(2, 0, 0, render_w, render_h);
    } else {
        // Mode 0 (3840x1080 Full SBS) & Mode 1 (1920x1080 Half SBS)
        render_eye_scene(0, 0,       0, r_eye_w, r_eye_h);
        render_eye_scene(1, r_eye_w, 0, r_eye_w, r_eye_h);
    }

    if (bind_scale) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, g_scale_fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, render_w, render_h, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        const GLenum kDiscardScale[2] = {GL_COLOR_ATTACHMENT0, GL_DEPTH_STENCIL_ATTACHMENT};
        glInvalidateFramebuffer(GL_READ_FRAMEBUFFER, 2, kDiscardScale);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    } else if (bind_msaa) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, g_msaa_fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        const GLenum kDiscard[2] = {GL_COLOR_ATTACHMENT0, GL_DEPTH_ATTACHMENT};
        glInvalidateFramebuffer(GL_READ_FRAMEBUFFER, 2, kDiscard);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    capture_left_eye_screenshot_if_requested(width, height);

    if (!bind_msaa && !bind_scale) {
        // Discard transient FBO 0 Depth/Stencil in Adreno GMEM (saves 1.2 GB/s LPDDR5 writeback!)
        const GLenum kDiscardDS[2] = {GL_DEPTH, GL_STENCIL};
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 2, kDiscardDS);
    }
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeTriggerAction(
        JNIEnv* /*env*/, jclass /*clazz*/, jint action_id) {
    pthread_mutex_lock(&g_state.lock);
    trigger_action_locked(action_id);
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeSelectBodyDelta(
        JNIEnv* /*env*/, jclass /*clazz*/, jint delta) {
    pthread_mutex_lock(&g_state.lock);
    select_body_delta_locked(delta);
    set_banner_locked(8, "切换目标星球", 1.5f);
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeAdjustOrbScale(
        JNIEnv* /*env*/, jclass /*clazz*/, jfloat delta_scale) {
    pthread_mutex_lock(&g_state.lock);
    if (g_state.scene_mode == SCENE_MOON_SURFACE && g_state.lunar_render_mode == 2) {
        g_state.splat_user_scale = clampf(g_state.splat_user_scale * delta_scale, 0.12f, 12.0f);
    } else if (g_state.scene_mode == SCENE_GLOBE_DETAIL) {
        g_state.globe.globe_scale = clampf(g_state.globe.globe_scale * delta_scale, 0.65f, 1.65f);
    } else if (g_state.scene_mode == SCENE_TOKYO_NIGHT) {
        g_state.tokyo.scale = clampf(g_state.tokyo.scale * delta_scale, 0.55f, 2.40f);
    } else {
        g_state.orb_scale = clampf(g_state.orb_scale * delta_scale, 0.30f, 5.00f);
    }
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT jint JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeLoadGaussianSplatFile(
        JNIEnv* env, jclass /*clazz*/, jstring file_path) {
    if (!file_path) return -1;
    const char* cstr = env->GetStringUTFChars(file_path, nullptr);
    int loaded = -1;
    if (cstr && cstr[0] != '\0') {
        loaded = load_gaussian_splat_file_native(cstr);
    }
    if (cstr) env->ReleaseStringUTFChars(file_path, cstr);
    return loaded;
}

JNIEXPORT jint JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeGetLunarRenderMode(
        JNIEnv* /*env*/, jclass /*clazz*/) {
    pthread_mutex_lock(&g_state.lock);
    int m = g_state.lunar_render_mode;
    pthread_mutex_unlock(&g_state.lock);
    return m;
}

JNIEXPORT jstring JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeGetSplatInfoText(
        JNIEnv* env, jclass /*clazz*/) {
    char buf[128] = "未导入外部3DGS";
    pthread_mutex_lock(&g_splat_mutex);
    if (g_splat_scene) {
        snprintf(buf, sizeof(buf), "%s", g_splat_scene->label);
    }
    pthread_mutex_unlock(&g_splat_mutex);
    return env->NewStringUTF(buf);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeSetRayGestureEnabled(
        JNIEnv* /*env*/, jclass /*clazz*/, jboolean enabled) {
    pthread_mutex_lock(&g_state.lock);
    g_state.ray_gesture_enabled = (enabled == JNI_TRUE);
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeSetHandVisMode(
        JNIEnv* /*env*/, jclass /*clazz*/, jint mode) {
    pthread_mutex_lock(&g_state.lock);
    g_state.hand_vis_mode = (mode >= 0 && mode <= 2) ? (int)mode : 0;
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeOnSensorQuaternion(
        JNIEnv* /*env*/, jclass /*clazz*/, jfloat qx, jfloat qy, jfloat qz, jfloat qw) {
    pthread_mutex_lock(&g_state.lock);
    // Strictly block phone gyroscope fallback whenever physical external glasses are connected!
    if (!g_state.ext_glasses_connected) {
        g_state.sensor_quat = {qx, qy, qz, qw};
        g_state.has_sensor_quat = true;
    }
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeOnTouchpad(
        JNIEnv* /*env*/, jclass /*clazz*/, jint action, jfloat norm_x, jfloat norm_y, jfloat dx, jfloat dy) {
    pthread_mutex_lock(&g_state.lock);
    if (action == 0 || action == 2) {
        g_state.touch_active = true;
        g_state.touch_norm_x = norm_x;
        g_state.touch_norm_y = norm_y;
        if (g_state.scene_mode == SCENE_MOON_SURFACE) {
            g_state.lunar_yaw_offset -= dx * 2.0f;
        } else if (g_state.scene_mode == SCENE_EARTH_LAUNCH) {
            g_state.launch.target_yaw_offset = clampf(g_state.launch.target_yaw_offset + dx * 1.8f, -0.85f, 0.95f);
            g_state.launch.pitch_offset = clampf(g_state.launch.pitch_offset - dy * 1.35f, -0.65f, 1.42f);
        } else if (g_state.scene_mode == SCENE_TOKYO_NIGHT) {
            g_state.tokyo.yaw   += dx * 2.4f;
            g_state.tokyo.pitch  = clampf(g_state.tokyo.pitch + dy * 1.4f, -0.45f, 0.95f);
        } else if (g_state.scene_mode == SCENE_GLOBE_DETAIL) {
            if (action == 2 && (fabsf(dx) > 1e-4f || fabsf(dy) > 1e-4f)) {
                if (!g_state.globe.enlarged || norm_y < -0.48f) {
                    g_state.globe.enlarged = false;
                    g_state.globe.dwell_sec = 0.0f;
                    g_state.globe.carousel_pos = clampf(g_state.globe.carousel_pos - dx * 5.2f, -0.35f, (float)(NUM_BODIES - 1) + 0.35f);
                    g_state.globe.carousel_vel = clampf(-dx * 36.0f, -8.5f, 8.5f);
                } else {
                    Quat qy = quat_from_axis_angle({0.0f, 1.0f, 0.0f}, dx * 3.2f);
                    Quat qx = quat_from_axis_angle({1.0f, 0.0f, 0.0f}, dy * 2.8f);
                    g_state.globe.globe_rot = quat_norm(quat_mul(qx, quat_mul(qy, g_state.globe.globe_rot)));
                    g_state.globe.globe_ang_vel = {clampf(dy * 22.0f, -6.5f, 6.5f), clampf(dx * 26.0f, -6.5f, 6.5f), 0.0f};
                    g_state.globe.touch_glow = 0.9f;
                }
            }
        } else {
            g_state.orb_yaw   += dx * 2.4f;
            g_state.orb_pitch = clampf(g_state.orb_pitch + dy * 1.8f, -1.15f, 1.15f);
            g_state.vel_yaw   = dx * 8.0f;
            g_state.vel_pitch = dy * 6.0f;
        }
    } else {
        g_state.touch_active = false;
    }
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT jint JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativePollPendingEvent(
        JNIEnv* /*env*/, jclass /*clazz*/) {
    pthread_mutex_lock(&g_state.lock);
    int ev = 0;
    if (g_state.pending_event_type != 0) {
        ev = (g_state.pending_event_type << 8) | (g_state.pending_event_arg & 0xFF);
        g_state.pending_event_type = 0;
        g_state.pending_event_arg = 0;
    }
    pthread_mutex_unlock(&g_state.lock);
    return ev;
}

JNIEXPORT jint JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativePollMoonAudioCommand(
        JNIEnv* /*env*/, jclass /*clazz*/) {
    pthread_mutex_lock(&g_state.lock);
    int cmd = g_state.pending_moon_audio_cmd;
    g_state.pending_moon_audio_cmd = 0;
    pthread_mutex_unlock(&g_state.lock);
    return cmd;
}

JNIEXPORT jint JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeGetMoonAudioState(
        JNIEnv* /*env*/, jclass /*clazz*/) {
    pthread_mutex_lock(&g_state.lock);
    int want_moon = (g_state.target_scene_mode == SCENE_MOON_SURFACE) ? 1 : 0;
    int packed = ((g_state.moon_visit_seq & 0x1FFFFFFF) << 1) | want_moon;
    pthread_mutex_unlock(&g_state.lock);
    return packed;
}

JNIEXPORT jint JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeGetSceneMode(
        JNIEnv* /*env*/, jclass /*clazz*/) {
    pthread_mutex_lock(&g_state.lock);
    int mode = 0;
    if (g_state.target_scene_mode == SCENE_MOON_SURFACE) mode = 1;
    else if (g_state.target_scene_mode == SCENE_GLOBE_DETAIL) mode = 2;
    else if (g_state.target_scene_mode == SCENE_EARTH_LAUNCH) mode = 3;
    else if (g_state.target_scene_mode == SCENE_TOKYO_NIGHT) mode = 4;
    pthread_mutex_unlock(&g_state.lock);
    return mode;
}

JNIEXPORT jstring JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeGetStatusText(
        JNIEnv* env, jclass /*clazz*/) {
    char buf[256];
    pthread_mutex_lock(&g_state.lock);
    snprintf(buf, sizeof(buf), "%s", g_state.status_line);
    pthread_mutex_unlock(&g_state.lock);
    return env->NewStringUTF(buf);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeRequestScreenshot(
        JNIEnv* /*env*/, jclass /*clazz*/) {
    g_screenshot_requested.store(true);
}

JNIEXPORT jbyteArray JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeConsumeScreenshotRgba(
        JNIEnv* env, jclass /*clazz*/, jintArray out_wh) {
    pthread_mutex_lock(&g_screenshot_mutex);
    if (g_screenshot_rgba.empty() || g_screenshot_w <= 0 || g_screenshot_h <= 0) {
        pthread_mutex_unlock(&g_screenshot_mutex);
        return nullptr;
    }
    int w = g_screenshot_w;
    int h = g_screenshot_h;
    std::vector<uint8_t> local_buf;
    local_buf.swap(g_screenshot_rgba);
    g_screenshot_w = 0;
    g_screenshot_h = 0;
    pthread_mutex_unlock(&g_screenshot_mutex);

    if (out_wh && env->GetArrayLength(out_wh) >= 2) {
        jint dims[2] = {w, h};
        env->SetIntArrayRegion(out_wh, 0, 2, dims);
    }
    jbyteArray arr = env->NewByteArray((jsize)local_buf.size());
    if (arr) {
        env->SetByteArrayRegion(arr, 0, (jsize)local_buf.size(),
                                reinterpret_cast<const jbyte*>(local_buf.data()));
    }
    return arr;
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeStopSession(
        JNIEnv* env, jclass /*clazz*/) {
    stop_nrsdk_session(env);
}

JNIEXPORT jint JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativePollLaunchVideoCommand(
        JNIEnv* /*env*/, jclass /*clazz*/) {
    pthread_mutex_lock(&g_state.lock);
    int cmd = g_state.launch.pending_video_cmd;
    g_state.launch.pending_video_cmd = 0;
    pthread_mutex_unlock(&g_state.lock);
    return cmd;
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeUpdateLaunchVideoState(
        JNIEnv* env, jclass /*clazz*/, jboolean playing, jboolean completed, jfloat pos_sec, jfloatArray st_matrix) {
    float local_st[16];
    bool has_st = false;
    if (env && st_matrix && env->GetArrayLength(st_matrix) >= 16) {
        env->GetFloatArrayRegion(st_matrix, 0, 16, local_st);
        has_st = true;
    }
    pthread_mutex_lock(&g_state.lock);
    g_state.launch.video_playing = (playing == JNI_TRUE);
    g_state.launch.video_completed = (completed == JNI_TRUE);
    g_state.launch.raw_video_sec = (float)pos_sec;
    if (has_st) {
        memcpy(g_state.launch.video_st_mat, local_st, sizeof(local_st));
    }
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeSetExternalGlassesConnected(
        JNIEnv* /*env*/, jclass /*clazz*/, jboolean connected) {
    pthread_mutex_lock(&g_state.lock);
    g_state.ext_glasses_connected = (connected == JNI_TRUE);
    if (g_state.ext_glasses_connected) {
        g_state.has_sensor_quat = false;
    }
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeSetStereoDisplayMode(
        JNIEnv* /*env*/, jclass /*clazz*/, jint mode) {
    pthread_mutex_lock(&g_state.lock);
    g_state.stereo_display_mode = (mode >= 0 && mode <= 2) ? (int)mode : 0;
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeSetPerfLiteMode(
        JNIEnv* /*env*/, jclass /*clazz*/, jboolean enabled) {
    pthread_mutex_lock(&g_state.lock);
#ifdef BEAM_PRO_EDITION
    (void)enabled;
    g_state.perf_lite_mode = true;
#else
    g_state.perf_lite_mode = (enabled == JNI_TRUE);
#endif
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeAbortNrsdkForX1Chip(
        JNIEnv* env, jclass /*clazz*/) {
    abort_nrsdk_for_x1_chip(env);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeOnGamepadAxes(
        JNIEnv* /*env*/, jclass /*clazz*/,
        jfloat lx, jfloat ly, jfloat rx, jfloat ry, jfloat lt, jfloat rt) {
    pthread_mutex_lock(&g_state.lock);
    g_state.pad_lx = lx;
    g_state.pad_ly = ly;
    g_state.pad_rx = rx;
    g_state.pad_ry = ry;
    g_state.pad_lt = lt;
    g_state.pad_rt = rt;
    pthread_mutex_unlock(&g_state.lock);
}

JNIEXPORT void JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeComputeSpatialAudioGainPan(
        JNIEnv* env, jclass /*clazz*/,
        jfloat wx, jfloat wy, jfloat wz, jfloatArray out_lr) {
    float left_gain = 0.0f;
    float right_gain = 0.0f;
    pthread_mutex_lock(&g_state.lock);
    Vec3 head_p    = {g_state.head_pose.m[12], g_state.head_pose.m[13], g_state.head_pose.m[14]};
    Vec3 ear_right = v3_norm({g_state.head_pose.m[0], g_state.head_pose.m[1], g_state.head_pose.m[2]});
    pthread_mutex_unlock(&g_state.lock);

    Vec3 rel = v3_sub({wx, wy, wz}, head_p);
    float dist = v3_len(rel);
    const float kMaxRadius = 18.0f;
    if (dist < kMaxRadius) {
        // Pure 3D inverse-distance rolloff + smooth zero fade at kMaxRadius
        float ref_d = 0.65f;
        float inv_atten = ref_d / (ref_d + fmaxf(0.0f, dist - ref_d) * 1.35f);
        float edge_fade = clampf(1.0f - (dist / kMaxRadius), 0.0f, 1.0f);
        float base_gain = inv_atten * edge_fade;
        float pan = (dist > 1e-4f) ? clampf(v3_dot(v3_scale(rel, 1.0f / dist), ear_right), -1.0f, 1.0f) : 0.0f;
        // Equal-power stereo panning
        float angle = (pan + 1.0f) * (0.25f * 3.14159265f);
        left_gain  = base_gain * cosf(angle);
        right_gain = base_gain * sinf(angle);
    }
    if (env && out_lr && env->GetArrayLength(out_lr) >= 2) {
        jfloat lr[2] = {left_gain, right_gain};
        env->SetFloatArrayRegion(out_lr, 0, 2, lr);
    }
}

JNIEXPORT jstring JNICALL
Java_com_xreal_starhandxr_StarHandNative_nativeGetDiagnosticSummary(
        JNIEnv* env, jclass /*clazz*/) {
    char buf[2304];
    pthread_mutex_lock(&g_state.lock);
    snprintf(buf, sizeof(buf),
             "  NRSDK Loaded=%d | SessionActive=%d | PerceptionActive=%d | HandTrackEnabled=%d | HmdCalibrated=%d\n"
             "  ActivePid=%d (\"%s\") | 6DoFTrans=%d | 6DoFPose=%d (frames=%u) | HandFrames=%u\n"
             "  PercGroups(total=%d, 6DoFTier=%d, untried6DoF=%d) | X1NativeChipMode=%d\n"
             "  PercTable: %s\n"
             "  ExtGlassesConnected=%d (PhoneIMUBlocked=%d) | StereoDisplayMode=%d | PerfLiteMode=%d\n"
             "  SceneMode=%d (target=%d, lunarQual=%d) | HandL(tracked=%d,layout=%d) HandR(tracked=%d,layout=%d)\n"
             "  HeadPos=(%.3f, %.3f, %.3f) | HeadFwd=(%.3f, %.3f, %.3f) | Eye0Fov=(L%.3f R%.3f T%.3f B%.3f)\n"
             "  LazyTex(cockpitPbr=%d, tokyo4K=%d) | Status=\"%s\"",
             g_nr.loaded ? 1 : 0,
             g_nr.session_active ? 1 : 0,
             g_nr.perception_active ? 1 : 0,
             g_nr.hand_tracking_enabled ? 1 : 0,
             g_nr.hmd_calibrated ? 1 : 0,
             g_active_perc_pid,
             g_active_perc_desc[0] ? g_active_perc_desc : "-",
             g_state.has_6dof_translation ? 1 : 0,
             g_state.has_6dof_pose ? 1 : 0,
             g_state.head_pose_frames,
             g_state.hand_frames,
             g_last_perc_total,
             g_last_6dof_candidates,
             g_untried_6dof_candidates,
             g_state.x1_native_chip_mode ? 1 : 0,
             g_perc_group_diag[0] ? g_perc_group_diag : "(none)",
             g_state.ext_glasses_connected ? 1 : 0,
             g_state.ext_glasses_connected ? 1 : 0,
             g_state.stereo_display_mode,
             g_state.perf_lite_mode ? 1 : 0,
             g_state.scene_mode,
             g_state.target_scene_mode,
             g_state.lunar_render_mode,
             g_state.hands[0].tracked ? 1 : 0, g_state.hands[0].detected_layout,
             g_state.hands[1].tracked ? 1 : 0, g_state.hands[1].detected_layout,
             g_state.head_pose.m[12], g_state.head_pose.m[13], g_state.head_pose.m[14],
             -g_state.head_pose.m[8], -g_state.head_pose.m[9], -g_state.head_pose.m[10],
             g_state.eye_fov[0].left_tan, g_state.eye_fov[0].right_tan,
             g_state.eye_fov[0].top_tan, g_state.eye_fov[0].bottom_tan,
             g_state.cockpit_tex_uploaded ? 1 : 0,
             g_state.tokyo_tex_uploaded ? 1 : 0,
             g_state.status_line);
    pthread_mutex_unlock(&g_state.lock);
    return env->NewStringUTF(buf);
}

} // extern "C"
