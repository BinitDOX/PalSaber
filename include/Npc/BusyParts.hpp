#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace PalSaber {
class BusyParts {
 public:
  static constexpr float kAfterNote = 0.06f;
  template <class F>
  void Plan(F density, float length) {
    notes.clear();
    for (float t = 0; t < length; t += 1) notes.push_back(density(std::max(0.0f, t - 1), t + 2));
    auto sorted = notes;
    std::sort(sorted.begin(), sorted.end());
    bar = sorted.empty() ? 1e9f : std::max(1.5f, sorted[sorted.size() * 2 / 3]);
  }
  bool Busy(float t) const {
    int i = (int)std::floor(t);
    return i >= 0 && i < (int)notes.size() && notes[i] >= bar;
  }
  bool BusyWithin(float t0, float t1) const {
    for (float t = t0; t <= t1; t += 0.5f)
      if (Busy(t)) return true;
    return false;
  }
  float Bar() const { return bar; }
  static float Gap(float waited) { return std::clamp(0.40f - 0.10f * (waited - 1.0f), 0.08f, 0.40f); }

 private:
  std::vector<float> notes;
  float bar = 1e9f;
};
}
