#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace PalSaber {
inline std::vector<float> SlapWave(int rate, float hard, uint32_t seed) {
  uint32_t x = seed * 2654435761u + 1u;
  auto noise = [&] {
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    return (float)(x % 20001) / 10000.0f - 1.0f;
  };
  auto some = [&](float lo, float hi) { return lo + (hi - lo) * (noise() * 0.5f + 0.5f); };
  float const body = some(420, 620), hollow = some(1000, 1500), crack = 1800 + 2600 * hard;
  float const fingers = some(0.005f, 0.010f), length = 0.16f;
  auto pole = [&](float hz) { return 1 - std::exp(-2 * 3.14159265f * hz / (float)rate); };
  float const kBody = pole(body), kHollow = pole(hollow), kLow = pole(hollow * 0.5f), kCrack = pole(crack), kTop = pole(6000 + 6000 * hard);
  float b1 = 0, b2 = 0, h1 = 0, h2 = 0, c1 = 0, top = 0;
  std::vector<float> out((size_t)(length * (float)rate));
  for (size_t i = 0; i < out.size(); i++) {
    float t = (float)i / (float)rate, n = noise();
    b1 += kBody * (n - b1), b2 += kBody * (b1 - b2);
    h1 += kHollow * (n - h1), h2 += kLow * (h1 - h2);
    c1 += kCrack * (n - c1);
    auto hit = [&](float at, float decay) { return t < at ? 0.0f : std::min(1.0f, (t - at) / 0.0006f) * std::exp(-(t - at) / decay); };
    float v = (n - c1) * (0.25f + 0.75f * hard) * (hit(0, 0.004f) + 0.5f * hit(fingers, 0.004f)) +
              (h1 - h2) * 2.2f * (hit(0, 0.014f) + 0.4f * hit(fingers, 0.012f)) + b2 * 3.0f * hit(0, 0.030f);
    top += kTop * (v - top);
    out[i] = top * std::min(1.0f, (length - t) / 0.02f);
  }
  float peak = 0;
  for (float v : out) peak = std::max(peak, std::abs(v));
  if (peak > 0)
    for (float& v : out) v *= 0.9f / peak;
  return out;
}
}
