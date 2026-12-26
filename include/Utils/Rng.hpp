#pragma once
#include <chrono>
#include <cstdlib>
#include <random>

namespace PalSaber::Rng {
inline uint32_t Seed() {
#ifndef __ANDROID__
  if (char const* s = std::getenv("PALSABER_SEED"); s && *s) return (uint32_t)std::strtoul(s, nullptr, 10);
#endif
  return (uint32_t)std::chrono::steady_clock::now().time_since_epoch().count();
}
inline std::mt19937& Engine() {
  static std::mt19937 e(Seed());
  return e;
}
inline float Range(float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(Engine()); }
inline int RangeInt(int lo, int hiInclusive) { return std::uniform_int_distribution<int>(lo, hiInclusive)(Engine()); }
inline bool Chance(float p) { return Range(0.0f, 1.0f) < p; }
inline float Jitter(float scale) { return (Range(-1, 1) + Range(-1, 1) + Range(-1, 1)) / 3.0f * scale; }
}
