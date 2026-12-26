#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber::Shadow {
constexpr float kLeast = 4, kMost = 15;
constexpr float kWindow = 2;
constexpr float kNear = 1.4f;
constexpr float kClear = 1.0f;
constexpr float kLaneAhead = 0.3f, kLaneHalf = 0.9f;
constexpr float kWall = 6.5f;
constexpr float kMargin = 0.15f;

inline float Flow(float const* d, int n) {
  if (!d || n < 2) return 0;
  float lo = 1e9f, hi = 0, sum = 0;
  for (int i = 0; i < n; i++) lo = std::min(lo, d[i]), hi = std::max(hi, d[i]), sum += d[i];
  float mean = sum / n;
  if (hi > kWall || lo < 0.5f) return 0;
  float band = std::clamp((mean - 1.0f) / 0.8f, 0.0f, 1.0f) * std::clamp((6.0f - mean) / 1.5f, 0.0f, 1.0f);
  float steady = std::clamp(1 - ((hi - lo) / mean - 0.35f) / 0.6f, 0.0f, 1.0f);
  return band * steady;
}

inline float Keen(float valence, float arousal, float energy, float mischief, float boredom) {
  if (energy < 0.3f) return 0;
  float k = 0.2f + 0.55f * mischief + 0.4f * std::max(0.0f, valence - 0.4f) + 0.3f * arousal - 0.5f * std::max(0.0f, boredom - 0.6f);
  return std::clamp(k * std::clamp((energy - 0.3f) / 0.25f, 0.0f, 1.0f), 0.0f, 1.2f);
}

inline float Length(float arousal, float roll) {
  return std::clamp(kLeast + std::clamp(roll, 0.0f, 1.0f) * (5 + 6 * std::clamp(arousal, 0.0f, 1.0f)), kLeast, kMost);
}

inline M::V3 Clear(M::V3 hand, M::V3 shoulders, float yawDeg, M::V3 yourHead, M::V3 ahead, float* pulled = nullptr) {
  using namespace M;
  float c = std::cos(yawDeg * DEG), s = std::sin(yawDeg * DEG);
  V3 right = v3(c, 0, -s), fwd = v3(s, 0, c);
  V3 side = v3(ahead.z, 0, -ahead.x);
  auto ok = [&](float t) {
    V3 h = mul(hand, t);
    V3 w = add(shoulders, add(add(mul(right, h.x), v3(0, h.y, 0)), mul(fwd, h.z)));
    V3 d = flat(sub(w, yourHead));
    if (len(d) < kClear + kMargin) return false;
    return !(dot(d, ahead) > kLaneAhead - kMargin && std::abs(dot(d, side)) < kLaneHalf + kMargin);
  };
  float t = 1;
  if (!ok(1)) {
    float lo = 0, hi = 1;
    for (int i = 0; i < 10; i++) {
      float m = 0.5f * (lo + hi);
      (ok(m) ? lo : hi) = m;
    }
    t = lo;
  }
  if (pulled) *pulled = 1 - t;
  return mul(hand, t);
}
inline bool Room(M::V3 herFeet, M::V3 yourHead, M::V3 ahead) {
  using namespace M;
  V3 d = flat(sub(herFeet, yourHead)), side = v3(ahead.z, 0, -ahead.x);
  if (len(d) < kNear) return false;
  return !(dot(d, ahead) > 0 && std::abs(dot(d, side)) < kLaneHalf + 0.3f);
}
}
