#pragma once
#include <algorithm>
#include <cmath>

namespace PalSaber {
struct HopSkip {
  static constexpr float kStep = 0.35f;
  static constexpr float kHeight = 0.03f;
  static constexpr float kEase = 0.15f;
  static constexpr float kLand = 0.27f;
  float on = 0, phase = 0;
  float Step(bool dashing, float moved, float dt) {
    if (dt <= 0) return Lift();
    if (!(moved >= 0) || moved > 0.5f) moved = 0;
    on = std::clamp(on + (dashing ? dt : -dt) / kEase, 0.0f, 1.0f);
    if (dashing) phase = std::fmod(phase + moved / kStep, 1.0f);
    else if (phase > 0 && (phase += dt / kLand) >= 1) phase = 0;
    if (on <= 0) phase = 0;
    return Lift();
  }
  float Lift() const {
    return on * on * (3 - 2 * on) * kHeight * std::sin(3.14159265f * phase);
  }
};
}
