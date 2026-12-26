#pragma once
#include <array>
#include <vector>

namespace PalSaber {
class VoiceAnalyzer {
 public:
  static constexpr int kSize = 4096, kBands = 56, kFrames = 23, kEvery = 3, kPerSecond = 15;
  static constexpr int kScore = 25;
  static constexpr float kSure = 2.8f;
  explicit VoiceAnalyzer(float sampleRate);
  void Reset();
  void Feed(float const* left, float const* right);

  float Score() const { return score; }
  float Now() const { return now; }
  float High() const { return high; }
  float Mouth() const { return mouth; }
  float Bright() const { return bright; }

 private:
  void Fft();
  void Decide();
  struct Band {
    int first = 0, count = 0, at = 0;
  };
  std::vector<float> window, cosT, sinT, re, im, weights;
  std::vector<int> reversed;
  std::array<Band, kBands> bands;
  using Frame = std::array<float, 2 * kBands>;
  std::array<Frame, kFrames> ring;
  std::array<float, kScore> past;
  int frames = 0, decisions = 0, lastBin = 0;
  float score = -4, now = -4, high = 0.5f, highSum = 0, highN = 0, mouth = 0, bright = 0, brightUsual = 0, loud = 0;
};
}
