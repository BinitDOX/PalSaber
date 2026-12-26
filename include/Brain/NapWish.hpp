#pragma once
#include <algorithm>

namespace PalSaber::NapWish {
constexpr float kWornOut = 0.2f;
constexpr float kLeftAlone = 180;
constexpr float kNotLooking = 45;
constexpr float kAfterSong = 180;

inline float Of(float energy, float sinceYouDid, float sinceYouLooked, float sinceSong) {
  if (energy >= kWornOut || sinceYouDid < kLeftAlone || sinceYouLooked < kNotLooking || sinceSong < kAfterSong) return 0;
  return 0.2f + 0.4f * std::clamp((kWornOut - energy) / kWornOut, 0.0f, 1.0f);
}
}
