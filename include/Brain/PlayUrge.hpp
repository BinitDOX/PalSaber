#pragma once
#include <algorithm>

namespace PalSaber::PlayUrge {
constexpr float kNone = 0.25f;
constexpr float kShows = 0.6f;
constexpr float kMust = 0.92f;
constexpr float kSongs = 1000;
constexpr float kMenu = 3000;
constexpr float kPlaying = 55;
constexpr float kGotOne = 0.2f;
constexpr float kNotNow = 0.12f;

inline float Tick(float urge, float dt, bool song, bool playing, float like, float energy, float night) {
  if (playing) return std::max(0.0f, urge - dt / kPlaying);
  float rate = like * (0.5f + 0.7f * energy) * (1 - 0.4f * night) / (song ? kSongs : kMenu);
  return std::min(1.0f, urge + dt * rate);
}
inline float Pull(float urge) { return urge < kNone ? 0.0f : 0.25f + 4 * std::max(0.0f, urge - kNone); }
}
