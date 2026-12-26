#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber::SongEndSpot {
constexpr float kStayLeft = 10.0f;
constexpr float kStayNear = 1.8f;
constexpr float kMinAngle = 62.0f, kNear = 0.5f, kFar = 1.6f;

inline float AngleFrom(M::V3 her, M::V3 yourHead) { return std::atan2(her.x - yourHead.x, her.z - yourHead.z) * 57.29578f; }

inline bool Clear(M::V3 her, M::V3 yourHead) {
  float dx = her.x - yourHead.x, dz = her.z - yourHead.z, d = std::sqrt(dx * dx + dz * dz);
  return std::abs(AngleFrom(her, yourHead)) >= kMinAngle && d >= kNear && d <= kFar;
}

inline M::V3 Nearest(M::V3 her, M::V3 yourHead, float margin = 0) {
  float ang = AngleFrom(her, yourHead), side = ang < 0 ? -1.0f : 1.0f;
  ang = side * std::clamp(std::abs(ang), kMinAngle + margin, 150.0f);
  float dx = her.x - yourHead.x, dz = her.z - yourHead.z, d = std::clamp(std::sqrt(dx * dx + dz * dz), kNear, kFar);
  float r = ang / 57.29578f;
  return M::v3(yourHead.x + std::sin(r) * d, 0, yourHead.z + std::cos(r) * d);
}
}
