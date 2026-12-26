#pragma once
#include <algorithm>
#include <string>

namespace PalSaber::StretchWish {
constexpr float kMinGap = 1500;
constexpr float kWishLasts = 90;
inline float FromPlay(float yourSeconds, float herSeconds) { return yourSeconds / 1200 + herSeconds / 540; }
inline float Eased(float stiff, float dt, bool resting) { return std::max(0.0f, stiff - dt * (resting ? 1 / 300.0f : 1 / 2400.0f)); }
inline float Chance(float stiff, float energy, float fatigue) {
  float s = std::clamp((stiff - 0.5f) / 1.0f, 0.0f, 1.0f);
  if (s <= 0) return 0;
  float tired = energy < 0.15f ? 0.4f : 0.7f + 0.6f * (1 - energy);
  return std::min(0.5f, (0.03f + 0.22f * s) * tired * (0.85f + 0.3f * std::clamp(fatigue, 0.0f, 1.0f)));
}
inline float PerMinuteIdle(float stiff, float energy, float fatigue) { return stiff < 0.8f ? 0 : 0.2f * Chance(stiff, energy, fatigue); }
inline float InviteChance(float affection) { return std::clamp(0.2f + 0.5f * affection, 0.2f, 0.65f); }
void Along();
}
