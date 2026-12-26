#pragma once
#include <algorithm>

namespace PalSaber::Hunger {
struct State {
  float level = 0.3f;
  float lastEnergy = -1;
  float lastAt = -1;

  void Tick(float now, float energy) {
    if (lastAt >= 0) {
      float dt = std::clamp(now - lastAt, 0.0f, 600.0f);
      level += dt / kRiseSeconds;
      if (lastEnergy >= 0 && energy < lastEnergy) level += (lastEnergy - energy) * kPerEnergy;
    }
    level = std::clamp(level, 0.0f, 1.0f);
    lastAt = now, lastEnergy = energy;
  }
  void Ate(float howMuch) { level = std::clamp(level - howMuch, 0.0f, 1.0f); }
  float Wish() const { return std::clamp((level - 0.6f) / 0.4f, 0.0f, 1.0f); }

  static constexpr float kRiseSeconds = 5400;
  static constexpr float kPerEnergy = 0.6f;
};
float Level();
}
