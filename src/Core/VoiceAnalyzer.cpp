#include "Core/VoiceAnalyzer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace PalSaber {
namespace {
#include "VoiceModel.inc"

constexpr float kPi = 3.14159265f;

template <int In, int Out>
struct Layer {
  int8_t const (&w)[In * Out];
  float const (&scale)[Out], (&bias)[Out];
  void operator()(float const* x, float* y) const {
    for (int o = 0; o < Out; o++) {
      float s = 0;
      int8_t const* row = w + o * In;
      for (int i = 0; i < In; i++) s += x[i] * row[i];
      y[o] = s * scale[o] + bias[o];
    }
  }
};
template <int N>
void Relu(float (&x)[N]) {
  for (float& v : x) v = std::max(v, 0.0f);
}
}

VoiceAnalyzer::VoiceAnalyzer(float rate) : window(kSize), cosT(kSize / 2), sinT(kSize / 2), re(kSize), im(kSize), reversed(kSize) {
  for (int i = 0; i < kSize; i++) window[i] = 0.5f - 0.5f * std::cos(2 * kPi * i / (kSize - 1));
  for (int i = 0; i < kSize / 2; i++) cosT[i] = std::cos(2 * kPi * i / kSize), sinT[i] = -std::sin(2 * kPi * i / kSize);
  for (int i = 1, j = 0; i < kSize; i++) {
    int bit = kSize >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    reversed[i] = j;
  }
  auto mel = [](double f) { return std::log10(1 + f / 700); };
  double lo = mel(100), step = (mel(9000) - lo) / (kBands + 1), hz = rate / (double)kSize;
  auto edge = [&](int i) { return 700 * (std::pow(10, lo + step * i) - 1); };
  int bins = kSize / 2;
  for (int b = 0; b < kBands; b++) {
    double x = edge(b), y = edge(b + 1), z = edge(b + 2), sum = 0;
    Band& band = bands[b];
    band.at = (int)weights.size();
    for (int k = 0; k <= bins; k++) {
      double w = std::min((k * hz - x) / (y - x), (z - k * hz) / (z - y));
      if (w <= 0) continue;
      if (!band.count) band.first = k;
      band.count++;
      weights.push_back((float)w);
      sum += w;
    }
    if (!band.count) {
      band.first = (int)std::lround(y / hz), band.count = 1;
      weights.push_back(1);
      sum = 1;
    }
    for (int i = 0; i < band.count; i++) weights[band.at + i] /= (float)sum;
    lastBin = std::max(lastBin, band.first + band.count);
  }
  Reset();
}

void VoiceAnalyzer::Reset() {
  frames = decisions = 0;
  score = now = -4;
  high = 0.5f;
  highSum = highN = mouth = bright = brightUsual = loud = 0;
}

void VoiceAnalyzer::Fft() {
  for (int size = 2; size <= kSize; size <<= 1) {
    int half = size / 2, step = kSize / size;
    if (half == 1) {
      for (int i = 0; i < kSize; i += 2) {
        float a = re[i + 1], b = im[i + 1];
        re[i + 1] = re[i] - a, im[i + 1] = im[i] - b;
        re[i] += a, im[i] += b;
      }
      continue;
    }
    for (int k = 0; k < half; k++) {
      float c = cosT[k * step], s = sinT[k * step];
      for (int i = k; i < kSize; i += size) {
        int j = i + half;
        float a = re[j] * c - im[j] * s, b = re[j] * s + im[j] * c;
        re[j] = re[i] - a, im[j] = im[i] - b;
        re[i] += a, im[i] += b;
      }
    }
  }
}

void VoiceAnalyzer::Feed(float const* left, float const* right) {
  for (int i = 0; i < kSize; i++) {
    int j = reversed[i];
    float w = 0.5f * window[i];
    re[j] = (left[i] + right[i]) * w;
    im[j] = (left[i] - right[i]) * w;
  }
  Fft();
  Frame& f = ring[frames % kFrames];
  for (int b = 0; b < kBands; b++) {
    float mid = 0, side = 0;
    Band const& band = bands[b];
    for (int i = 0; i < band.count; i++) {
      int k = band.first + i, n = (kSize - k) & (kSize - 1);
      float a = re[k] + re[n], c = im[k] - im[n], d = im[k] + im[n], e = re[n] - re[k];
      mid += (a * a + c * c) * weights[band.at + i];
      side += (d * d + e * e) * weights[band.at + i];
    }
    f[b] = std::log(0.25f * mid + 1e-7f);
    f[kBands + b] = std::log(0.25f * side + 1e-7f);
  }
  frames++;

  if (frames >= 3) {
    float x[kMouthIn], h[kMouthHidden], y[1], top = -99;
    for (int q = 0; q < 3; q++) {
      Frame const& g = ring[(frames - 3 + q) % kFrames];
      std::copy(g.begin(), g.end(), x + q * 2 * kBands);
      for (int b = 0; b < kBands; b++) top = std::max(top, g[b]);
    }
    loud = frames == 3 ? top : std::max(top, loud - 0.05f);
    for (int i = 0; i < kMouthIn; i++) x[i] = std::clamp((x[i] - loud - kMouthMean[i]) * kMouthDev[i], -5.0f, 5.0f);
    Layer<kMouthIn, kMouthHidden>{kMouthW0, kMouthS0, kMouthB0}(x, h);
    Relu(h);
    Layer<kMouthHidden, 1>{kMouthW1, kMouthS1, kMouthB1}(h, y);
    mouth = std::clamp((y[0] - 0.30f) * 2, 0.0f, 1.0f);
    float low = 0, up = 0;
    for (int b = 8; b < 20; b++) low += f[b] / 12;
    for (int b = 28; b < 40; b++) up += f[b] / 12;
    brightUsual += (up - low - brightUsual) * (frames < 15 ? 0.3f : 0.03f);
    bright = up - low - brightUsual;
  }
  if (frames >= kFrames && frames % kEvery == 0) Decide();
}

void VoiceAnalyzer::Decide() {
  float x[kInputs], sum = 0;
  float *mean = x, *dev = x + kBands, *move = x + 2 * kBands, *side = x + 3 * kBands, *last = x + 4 * kBands;
  std::fill(x, x + kInputs, 0.0f);
  auto frame = [&](int i) -> Frame const& { return ring[(frames - kFrames + i) % kFrames]; };
  for (int i = 0; i < kFrames; i++) {
    Frame const& f = frame(i);
    for (int b = 0; b < kBands; b++) {
      mean[b] += f[b];
      side[b] += std::clamp(f[kBands + b] - f[b], -8.0f, 4.0f);
      sum += std::exp(f[b]);
    }
    if (i >= kFrames - 4)
      for (int b = 0; b < kBands; b++) last[b] += f[b] / 4;
    if (i > 0) {
      Frame const& p = frame(i - 1);
      for (int b = 0; b < kBands; b++) move[b] += std::abs(f[b] - p[b]) / (kFrames - 1);
    }
  }
  float level = std::log(sum / (kFrames * kBands) + 1e-7f);
  for (int b = 0; b < kBands; b++) mean[b] /= kFrames, side[b] /= kFrames;
  for (int i = 0; i < kFrames; i++) {
    Frame const& f = frame(i);
    for (int b = 0; b < kBands; b++) dev[b] += (f[b] - mean[b]) * (f[b] - mean[b]);
  }
  for (int b = 0; b < kBands; b++) dev[b] = std::sqrt(dev[b] / kFrames), mean[b] -= level, last[b] -= level;
  for (int i = 0; i < kInputs; i++) x[i] = std::clamp((x[i] - kMean[i]) * kDev[i], -5.0f, 5.0f);

  float a[kHidden0], b[kHidden1], y[1], h[kHighHidden], z[1];
  Layer<kInputs, kHidden0>{kVoiceW0, kVoiceS0, kVoiceB0}(x, a);
  Relu(a);
  Layer<kHidden0, kHidden1>{kVoiceW1, kVoiceS1, kVoiceB1}(a, b);
  Relu(b);
  Layer<kHidden1, 1>{kVoiceW2, kVoiceS2, kVoiceB2}(b, y);
  now = level < -13 ? -4 : std::clamp(y[0], -4.0f, 4.0f);
  past[decisions++ % kScore] = now;
  score = -4;
  if (decisions >= kScore) {
    score = 0;
    for (float p : past) score += p / kScore;
  }
  if (now > 1) {
    Layer<kInputs, kHighHidden>{kHighW0, kHighS0, kHighB0}(x, h);
    Relu(h);
    Layer<kHighHidden, 1>{kHighW1, kHighS1, kHighB1}(h, z);
    highSum = highSum * 0.99f + 1 / (1 + std::exp(-z[0]));
    highN = highN * 0.99f + 1;
    high = (highSum + 0.5f * 5) / (highN + 5);
  }
}
}
