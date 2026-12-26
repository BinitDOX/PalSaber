#pragma once
#include <algorithm>
#include <cmath>

namespace PalSaber {
class TrickFollow {
 public:
  static constexpr float kForgets = 45;
  static constexpr float kTogether = 0.5f;
  static constexpr float kEarly = 0.35f;
  void Did(float now) {
    if (now - last < kTogether) return void(last = now);
    if (Level(now) < 0.05f) first = now;
    level = Level(now) + 1, last = at = now;
  }
  float PerMinute(float now) const {
    float known = std::clamp(1 - std::exp(-(now - first) / kForgets), kEarly, 1.0f);
    return Level(now) * 60 / kForgets / known;
  }

 private:
  float Level(float now) const { return level * std::exp(-std::max(0.0f, now - at) / kForgets); }
  float level = 0, at = -1e6f, last = -1e6f, first = -1e6f;
};
float YourTricksPerMinute();
void YouDidATrick();
}
