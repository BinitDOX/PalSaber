#pragma once
#include <algorithm>
#include <cmath>

#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Vector3.hpp"

namespace PalSaber::M {
using V3 = UnityEngine::Vector3;
using Q = UnityEngine::Quaternion;

constexpr float PI = 3.14159265358979f;
constexpr float DEG = PI / 180.0f;
constexpr float RAD = 180.0f / PI;

inline V3 v3(float x, float y, float z) { return V3(x, y, z); }
inline V3 add(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 sub(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 mul(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float len(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 norm(V3 a) {
  float l = len(a);
  return l > 1e-6f ? mul(a, 1.0f / l) : V3(0, 0, 1);
}
inline V3 flat(V3 a) { return {a.x, 0, a.z}; }
inline V3 lerp(V3 a, V3 b, float t) { return add(a, mul(sub(b, a), t)); }

inline Q euler(float x, float y, float z) { return Q::Euler(x, y, z); }
inline Q qmul(Q a, Q b) {
  return Q(a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
           a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z);
}
inline V3 rot(Q q, V3 v) {
  float x2 = q.x * 2, y2 = q.y * 2, z2 = q.z * 2;
  float xx = q.x * x2, yy = q.y * y2, zz = q.z * z2, xy = q.x * y2, xz = q.x * z2, yz = q.y * z2;
  float wx = q.w * x2, wy = q.w * y2, wz = q.w * z2;
  return V3((1 - (yy + zz)) * v.x + (xy - wz) * v.y + (xz + wy) * v.z,
            (xy + wz) * v.x + (1 - (xx + zz)) * v.y + (yz - wx) * v.z,
            (xz - wy) * v.x + (yz + wx) * v.y + (1 - (xx + yy)) * v.z);
}
inline Q inv(Q q) {
  float n = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
  if (n < 1e-12f) return Q(0, 0, 0, 1);
  float s = 1.0f / n;
  return Q(-q.x * s, -q.y * s, -q.z * s, q.w * s);
}
inline Q slerp(Q a, Q b, float t) { return Q::Slerp(a, b, t); }
inline Q look(V3 fwd) { return Q::LookRotation(fwd, V3(0, 1, 0)); }

inline float clamp(float v, float lo, float hi) { return std::min(hi, std::max(lo, v)); }
inline float clamp01(float v) { return clamp(v, 0.0f, 1.0f); }
inline float damp(float sharpness, float dt) { return 1.0f - std::exp(-sharpness * dt); }
inline float smoothstep(float t) {
  t = clamp01(t);
  return t * t * (3 - 2 * t);
}
}
