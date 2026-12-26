#pragma once
#include <algorithm>

#include "Core/Tempo.hpp"

namespace PalSaber {
struct DanceClip {
  char const* state;
  float bpm, energy;
};
constexpr DanceClip kClips[] = {
    {"Dance_Loop", 120, 0.5f},
    {"Dance_Samba_Loop", 105.5f, 0.9f},
    {"Dance_House_Loop", 110.0f, 0.8f},
};

inline float RawSpeed(float songBpm, float clipBpm) {
  if (Tempo::Known(songBpm) <= 0 || clipBpm <= 0) return 1;
  float s = songBpm / clipBpm;
  return s * Tempo::Octave(s, 0.707f, 1.414f);
}
inline float SpeedFor(float songBpm, float clipBpm) { return std::clamp(RawSpeed(songBpm, clipBpm), 0.8f, 1.25f); }
inline bool Fits(float songBpm, float clipBpm) {
  float s = RawSpeed(songBpm, clipBpm);
  return s >= 0.8f && s <= 1.25f;
}
}
