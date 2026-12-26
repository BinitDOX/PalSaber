#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace PalSaber::VoiceWords {
constexpr float kFrame = 0.01f, kLoud = 0.12f, kInside = 0.12f, kShortest = 0.08f;

inline std::vector<float> Starts(float const* data, int count, int channels, int frequency) {
  std::vector<float> out;
  if (!data || count <= 0 || channels <= 0 || frequency <= 0) return out;
  int perFrame = std::max(1, (int)(kFrame * frequency)), frames = count / channels / perFrame;
  if (frames <= 0) return out;
  std::vector<float> rms(frames);
  float peak = 0;
  for (int f = 0; f < frames; f++) {
    double sum = 0;
    for (int i = f * perFrame; i < (f + 1) * perFrame; i++) {
      double m = 0;
      for (int c = 0; c < channels; c++) m += data[i * channels + c];
      m /= channels;
      sum += m * m;
    }
    rms[f] = (float)std::sqrt(sum / perFrame);
    peak = std::max(peak, rms[f]);
  }
  if (peak <= 1e-5f) return out;
  float frame = (float)perFrame / frequency;
  int inside = (int)std::lround(kInside / frame), shortest = (int)std::lround(kShortest / frame);
  struct Bit {
    int from, to;
  };
  std::vector<Bit> bits;
  for (int f = 0; f < frames;) {
    if (rms[f] <= kLoud * peak) {
      f++;
      continue;
    }
    int g = f;
    while (g < frames && rms[g] > kLoud * peak) g++;
    if (!bits.empty() && f - bits.back().to < inside) bits.back().to = g;
    else bits.push_back({f, g});
    f = g;
  }
  for (auto const& b : bits)
    if (b.to - b.from >= shortest) out.push_back(b.from * frame);
  return out;
}
}
