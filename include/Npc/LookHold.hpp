#pragma once
#include <algorithm>

namespace PalSaber {
struct LookHold {
  static constexpr float kSongDegrees = 18;
  static constexpr float kSongSeconds = 0.5f;
  float held = 0, away = 9;
  void Update(float degrees, float dt) {
    if (degrees <= kSongDegrees) held += dt, away = 0;
    else if ((away += std::max(0.0f, dt)) > 0.15f) held = 0;
  }
  bool Really() const { return held >= kSongSeconds && away <= 0.15f; }
};
}
