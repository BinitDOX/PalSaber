#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace PalSaber::Voice {
constexpr float kNormalAt = 0.6f;
inline float Slider(float value) { return std::clamp(value, 0.0f, 1.0f) / kNormalAt; }
constexpr float kLevelTarget = 0.178f / kNormalAt;
constexpr float kMostGain = 12.0f / kNormalAt, kLeastGain = 0.5f;
constexpr float kPeakLimit = 0.95f;

inline float LoudPart(float const* x, int n, int perSecond) {
  int step = std::max(1, perSecond * 3 / 100);
  std::vector<float> power;
  for (int i = 0; i < n; i += step) {
    int end = std::min(n, i + step);
    if (end - i < step / 2 && !power.empty()) break;
    float sum = 0;
    for (int k = i; k < end; k++) sum += x[k] * x[k];
    power.push_back(sum / (float)(end - i));
  }
  if (power.empty()) return 0;
  size_t half = (power.size() + 1) / 2;
  std::partial_sort(power.begin(), power.begin() + half, power.end(), [](float a, float b) { return a > b; });
  float sum = 0;
  for (size_t i = 0; i < half; i++) sum += power[i];
  return std::sqrt(sum / (float)half);
}

inline void EasePeaks(float* x, int n, int perSecond) {
  int ahead = std::max(1, perSecond * 5 / 1000);
  std::vector<float> want((size_t)n, 1.0f), least((size_t)n);
  bool any = false;
  for (int i = 0; i < n; i++) {
    float a = std::abs(x[i]);
    if (a > kPeakLimit) want[i] = kPeakLimit / a, any = true;
  }
  if (!any) return;
  std::vector<int> line((size_t)n);
  int head = 0, tail = 0, next = 0;
  for (int i = 0; i < n; i++) {
    for (; next < n && next <= i + ahead; next++) {
      while (tail > head && want[line[tail - 1]] >= want[next]) tail--;
      line[tail++] = next;
    }
    while (line[head] < i - ahead) head++;
    least[i] = want[line[head]];
  }
  double sum = 0;
  int from = 0, to = 0;
  for (int i = 0; i < n; i++) {
    for (; to < n && to <= i + ahead; to++) sum += least[to];
    for (; from < i - ahead; from++) sum -= least[from];
    x[i] *= (float)(sum / (to - from));
  }
}

inline float Level(float* x, int n, int perSecond) {
  float loud = LoudPart(x, n, perSecond);
  if (!(loud > 1e-4f)) return 1;
  float gain = std::max(kLeastGain, std::min(kMostGain, kLevelTarget / loud));
  for (int i = 0; i < n; i++) x[i] *= gain;
  EasePeaks(x, n, perSecond);
  return gain;
}
}
