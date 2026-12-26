#pragma once
#include <cmath>
#include <cstdint>

#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Vector3.hpp"

namespace PalSaber::SP {
constexpr float PI = 3.14159265358979f;
constexpr float DEG = PI / 180.0f;

struct V {
  float x = 0, y = 0, z = 0;
};
inline V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V operator-(V a) { return {-a.x, -a.y, -a.z}; }
inline V operator*(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline V operator*(float s, V a) { return a * s; }
inline float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float len(V a) { return std::sqrt(dot(a, a)); }
inline V norm(V a, V fallback = {0, 0, 1}) {
  float l = len(a);
  return l > 1e-6f ? a * (1.0f / l) : fallback;
}
inline V lerp(V a, V b, float t) { return a + (b - a) * t; }
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float angleBetween(V a, V b) { return std::acos(clampf(dot(norm(a), norm(b)), -1.0f, 1.0f)); }

struct Q {
  float x = 0, y = 0, z = 0, w = 1;
};
inline Q qmul(Q a, Q b) {
  return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
          a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Q qinv(Q q) { return {-q.x, -q.y, -q.z, q.w}; }
inline Q qnorm(Q q) {
  float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  if (l < 1e-8f) return {};
  float s = 1.0f / l;
  return {q.x * s, q.y * s, q.z * s, q.w * s};
}
inline V rot(Q q, V v) {
  V u{q.x, q.y, q.z};
  V t = cross(u, v) * 2.0f;
  return v + t * q.w + cross(u, t);
}
inline Q axisAngle(V axis, float angle) {
  V a = norm(axis);
  float s = std::sin(angle * 0.5f);
  return {a.x * s, a.y * s, a.z * s, std::cos(angle * 0.5f)};
}
inline Q qexp(V r) {
  float th = len(r);
  if (th < 1e-6f) return qnorm({r.x * 0.5f, r.y * 0.5f, r.z * 0.5f, 1});
  float s = std::sin(th * 0.5f) / th;
  return {r.x * s, r.y * s, r.z * s, std::cos(th * 0.5f)};
}
inline V qlog(Q q) {
  if (q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
  V u{q.x, q.y, q.z};
  float s = len(u);
  if (s < 1e-7f) return u * 2.0f;
  float th = 2.0f * std::atan2(s, q.w);
  return u * (th / s);
}
inline Q qslerp(Q a, Q b, float t) { return qmul(qexp(qlog(qmul(b, qinv(a))) * t), a); }
inline Q lookRot(V fwd, V up) {
  V z = norm(fwd);
  V x = cross(up, z);
  if (len(x) < 1e-4f) x = cross(V{0, 0, 1}, z);
  if (len(x) < 1e-4f) x = cross(V{1, 0, 0}, z);
  x = norm(x);
  V y = cross(z, x);
  float m00 = x.x, m01 = y.x, m02 = z.x, m10 = x.y, m11 = y.y, m12 = z.y, m20 = x.z, m21 = y.z, m22 = z.z;
  float tr = m00 + m11 + m22;
  Q q;
  if (tr > 0) {
    float s = std::sqrt(tr + 1.0f) * 2;
    q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s};
  } else if (m00 > m11 && m00 > m22) {
    float s = std::sqrt(1.0f + m00 - m11 - m22) * 2;
    q = {0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
  } else if (m11 > m22) {
    float s = std::sqrt(1.0f + m11 - m00 - m22) * 2;
    q = {(m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s};
  } else {
    float s = std::sqrt(1.0f + m22 - m00 - m11) * 2;
    q = {(m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s};
  }
  return qnorm(q);
}
inline V fwdOf(Q q) { return rot(q, V{0, 0, 1}); }

inline V fromU(UnityEngine::Vector3 const& v) { return {v.x, v.y, v.z}; }
inline Q fromU(UnityEngine::Quaternion const& q) { return qnorm({q.x, q.y, q.z, q.w}); }
inline UnityEngine::Vector3 toU(V v) { return UnityEngine::Vector3(v.x, v.y, v.z); }
inline UnityEngine::Quaternion toU(Q q) { return UnityEngine::Quaternion(q.x, q.y, q.z, q.w); }

struct Hermite5 {
  float h00, h10, h01, h11;
  explicit Hermite5(float s) {
    float s2 = s * s, s3 = s2 * s, s4 = s3 * s, s5 = s4 * s;
    h00 = 1 - 10 * s3 + 15 * s4 - 6 * s5;
    h10 = s - 6 * s3 + 8 * s4 - 3 * s5;
    h01 = 10 * s3 - 15 * s4 + 6 * s5;
    h11 = -4 * s3 + 7 * s4 - 3 * s5;
  }
};

inline uint64_t mix64(uint64_t z) {
  z += 0x9E3779B97F4A7C15ull;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}
struct Rand {
  uint64_t s;
  explicit Rand(uint64_t seed) : s(mix64(seed)) {}
  uint64_t next() { return s = mix64(s); }
  float uniform() { return (float)(next() >> 40) * (1.0f / 16777216.0f); }
  float range(float lo, float hi) { return lo + (hi - lo) * uniform(); }
  float gauss() { return range(-1, 1) + range(-1, 1) + range(-1, 1); }
  float sign() { return uniform() < 0.5f ? -1.0f : 1.0f; }
};
inline float driftNoise(float t, uint64_t seed, float scale) {
  float x = t / scale;
  float fl = std::floor(x);
  float f = x - fl;
  auto h = [&](int64_t i) { return (float)(mix64(seed ^ ((uint64_t)i * 0x2545F4914F6CDD1Dull)) >> 40) / 8388608.0f - 1.0f; };
  float a = h((int64_t)fl), b = h((int64_t)fl + 1);
  float u = f * f * (3 - 2 * f);
  return a + (b - a) * u;
}
}
