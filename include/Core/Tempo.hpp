#pragma once
#include <cmath>

namespace PalSaber::Tempo {
constexpr float kSlowest = 20, kFastest = 1000;
inline float Known(float bpm) { return std::isfinite(bpm) && bpm >= kSlowest && bpm <= kFastest ? bpm : 0; }

inline float Octave(float v, float lo, float hi) {
  if (!std::isfinite(v) || v <= 0) return 1;
  float f = 1;
  for (int i = 0; i < 64 && v * f > hi; i++) f /= 2;
  for (int i = 0; i < 64 && v * f < lo; i++) f *= 2;
  return f;
}
constexpr float kLongest = 36000;
inline bool SaneTime(float t) { return std::isfinite(t) && std::fabs(t) <= kLongest; }
}
