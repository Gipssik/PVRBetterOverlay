#pragma once

// Minimal vector/quaternion math. Conventions match PVR (and OpenXR/Oculus):
// right-handed, +Y up, -Z forward, quaternions are (x, y, z, w).

#include <cmath>

namespace pd {

struct Vec3 {
    float x = 0, y = 0, z = 0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};

inline Quat operator*(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat conjugate(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }

// Normalized linear interpolation; fine for the small steps used in smoothing.
inline Quat nlerp(Quat a, Quat b, float t) {
    const float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    const float s = d < 0 ? -1.0f : 1.0f;  // take the short way around
    Quat q{a.x + (b.x * s - a.x) * t, a.y + (b.y * s - a.y) * t, a.z + (b.z * s - a.z) * t, a.w + (b.w * s - a.w) * t};
    const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return {q.x / len, q.y / len, q.z / len, q.w / len};
}

inline Vec3 rotate(Quat q, Vec3 v) {
    const Vec3 u{q.x, q.y, q.z};
    const Vec3 t = cross(u, v) * 2.0f;
    return v + t * q.w + cross(u, t);
}

inline Quat quatFromAxisAngle(Vec3 axis, float radians) {
    const float s = std::sin(radians * 0.5f);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(radians * 0.5f)};
}
// Rotation about +Y. Positive yaw turns -Z (forward) towards -X (left).
inline Quat quatFromYaw(float radians) { return quatFromAxisAngle({0, 1, 0}, radians); }

// Heading of the forward (-Z) axis around +Y, ignoring pitch and roll.
inline float yawOf(Quat q) {
    const Vec3 f = rotate(q, {0, 0, -1});
    return std::atan2(-f.x, -f.z);
}

struct Pose {
    Quat orientation;
    Vec3 position;
};

inline Pose inverse(const Pose& p) {
    const Quat q = conjugate(p.orientation);
    return {q, rotate(q, p.position * -1.0f)};
}

// Express a pose given in `parent`'s local space in parent's space.
inline Pose compose(const Pose& parent, const Pose& local) {
    return {parent.orientation * local.orientation, parent.position + rotate(parent.orientation, local.position)};
}

// Intersects a ray with the plane of a quad that faces +Z in its local space. Returns false if the ray
// misses the plane or hits it from behind. u, v span [0, 1] across the quad (v down) when inside it,
// and keep going outside it, which is handy for dragging.
inline bool rayQuad(Vec3 origin, Vec3 dir, const Pose& quad, float widthM, float heightM, float& t, float& u, float& v) {
    const Vec3 normal = rotate(quad.orientation, {0, 0, 1});
    const float denom = dot(dir, normal);
    if (denom > -1e-4f) return false;
    t = dot(quad.position - origin, normal) / denom;
    if (t <= 0) return false;
    const Vec3 local = rotate(conjugate(quad.orientation), origin + dir * t - quad.position);
    u = local.x / widthM + 0.5f;
    v = 0.5f - local.y / heightM;
    return true;
}

// 4x4 row-major matrix for HLSL row_major + mul(float4(p, 1), M): rows 0-2 hold the rotated basis
// vectors, row 3 the translation.
inline void poseToRowMajor(const Pose& p, float out[16]) {
    const Vec3 x = rotate(p.orientation, {1, 0, 0});
    const Vec3 y = rotate(p.orientation, {0, 1, 0});
    const Vec3 z = rotate(p.orientation, {0, 0, 1});
    const float m[16] = {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, p.position.x, p.position.y, p.position.z, 1};
    for (int i = 0; i < 16; ++i) out[i] = m[i];
}

struct Clip {
    float x = 0, y = 0, z = 0, w = 0;
};

// Off-axis perspective projection of an eye-space point (-Z forward) for an asymmetric FOV given as
// tangents of the half-angles. A point on the left edge maps to NDC x = -1, the top edge to y = +1.
// Depth is constant at NDC 0.5 (no depth testing); points behind the eye get w < 0 and are clipped.
inline Clip projectToClip(Vec3 p, float leftTan, float rightTan, float upTan, float downTan) {
    const float w = -p.z;
    return {(2 * p.x + (rightTan - leftTan) * p.z) / (leftTan + rightTan),
            (2 * p.y + (upTan - downTan) * p.z) / (upTan + downTan), 0.5f * w, w};
}

constexpr float kPi = 3.14159265358979f;
inline float degToRad(float d) { return d * kPi / 180.0f; }

}  // namespace pd
