#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber::PhotoUpright {
constexpr float kTilt = 15;
constexpr float kSwitch = 10;
constexpr float kNoGravity = 0.34f;

struct Way {
  M::V3 up{0, 1, 0};
  bool wide = false;
  int quarter = 0;
};
inline Way For(M::V3 fwd, M::V3 phoneUp, bool wasWide = false) {
  using namespace M;
  Way w;
  fwd = norm(fwd);
  V3 g = sub(v3(0, 1, 0), mul(fwd, fwd.y));
  V3 u = sub(phoneUp, mul(fwd, dot(phoneUp, fwd)));
  if (len(u) < 1e-4f) u = g;
  u = norm(u);
  if (len(g) < kNoGravity) return w.up = u, w;
  g = norm(g);
  V3 side = v3(fwd.y * g.z - fwd.z * g.y, fwd.z * g.x - fwd.x * g.z, fwd.x * g.y - fwd.y * g.x);
  float roll = std::atan2(dot(u, side), dot(u, g)) * RAD;
  float q = roll / 90;
  int k = (int)std::lround(q);
  float frac = q - std::floor(q);
  if (std::abs(frac - 0.5f) < kSwitch / 90) {
    int lo = (int)std::floor(q), hi = lo + 1;
    bool loWide = (lo & 1) != 0;
    k = loWide == wasWide ? lo : hi;
  }
  if (k > 2) k -= 4;
  if (k <= -2) k += 4;
  float keep = std::clamp(std::remainder(roll - 90.0f * k, 360.0f), -kTilt, kTilt);
  float c = std::cos(keep * DEG), s = std::sin(keep * DEG);
  w.up = norm(add(mul(g, c), mul(side, s)));
  w.wide = (k & 1) != 0;
  w.quarter = k;
  return w;
}

constexpr float kSelfieFov = 74, kBackFov = 58;
inline float Fov(bool selfie, bool wide) {
  if (selfie) return kSelfieFov;
  return wide ? 2 * std::atan(std::tan(kBackFov * 0.5f * M::DEG) * 256.0f / 384.0f) * M::RAD : kBackFov;
}

inline float ScreenTurn(M::V3 localUp, bool wide) {
  float a = std::atan2(-localUp.x, localUp.y) * M::RAD;
  float t0 = wide ? 90 : 0, t1 = t0 - 180;
  return std::abs(std::remainder(a - t0, 360.0f)) <= std::abs(std::remainder(a - t1, 360.0f)) ? t0 : t1;
}
}
