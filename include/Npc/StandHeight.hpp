#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace PalSaber::FloorSitMath {
class StandHeight {
 public:
  static constexpr int kBins = 260;
  static constexpr float kForget = 300;
  static constexpr float kPercentile = 0.9f;
  static constexpr float kEnough = 20;
  static constexpr float kSitShare = 0.6f;
  static constexpr float kSitDrop = 0.56f;
  static constexpr float kUpDrop = 0.35f;
  static constexpr float kUpShare = 0.78f;

  void Sample(float h, float dt) {
    if (dt <= 0 || h < 0.3f || h > 2.55f) return;
    if (have && h < SitLine()) return;
    bins[std::clamp((int)(h * 100), 0, kBins - 1)] += dt;
    total += dt, seen += dt;
    if ((sinceRead += dt) >= 1 || !have) {
      float keep = std::exp(-sinceRead / kForget);
      for (auto& b : bins) b *= keep;
      total *= keep;
      Read();
    }
  }
  bool Have() const { return have; }
  float Standing() const { return stand; }
  float SitLine() const { return std::max(stand * kSitShare, stand - kSitDrop); }
  float UpLine() const { return std::min(stand - kUpDrop, stand * kUpShare); }

 private:
  void Read() {
    sinceRead = 0;
    if (seen < kEnough || total <= 0) return;
    float want = kPercentile * total, acc = 0;
    for (int i = 0; i < kBins; i++)
      if ((acc += bins[i]) >= want) {
        stand = (i + 0.5f) / 100;
        have = true;
        return;
      }
  }
  std::array<float, kBins> bins{};
  float total = 0, seen = 0, sinceRead = 0, stand = 0;
  bool have = false;
};
}
