#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber::SoloFeet {
struct Spring {
  M::V3 now{0, 0, 0}, vel{0, 0, 0};
  void To(M::V3 want, float k, float dt) {
    using namespace M;
    for (float left = dt; left > 1e-5f; left -= 0.012f) {
      float h = std::min(left, 0.012f);
      vel = add(vel, mul(sub(mul(sub(want, now), k * k), mul(vel, 2 * k)), h));
      now = add(now, mul(vel, h));
    }
  }
};

constexpr float kShiftK = 7.5f;
constexpr float kSoon = 0.3f;
constexpr float kReach = 0.20f;
constexpr float kLeanMost = 0.30f;

inline M::V3 SoonShift(Spring s, M::V3 want, float ahead = kSoon) {
  s.To(want, kShiftK, ahead);
  return s.now;
}

inline void ClampToFeet(M::V3& wantShift, M::V3& wantLean, M::V3 feetMid, float most = kReach, float leanMost = kLeanMost) {
  using namespace M;
  V3 rel = flat(sub(wantShift, flat(feetMid)));
  float l = len(rel);
  if (l <= most) return;
  V3 trimmed = mul(rel, 1 - most / l);
  wantShift = sub(wantShift, trimmed);
  wantLean = add(wantLean, trimmed);
  if (float ll = len(wantLean); ll > leanMost) wantLean = mul(wantLean, leanMost / ll);
}
}
