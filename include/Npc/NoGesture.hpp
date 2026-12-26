#pragma once
#include <algorithm>
#include <cmath>

namespace PalSaber::NoGesture {
enum class Style { Wave, Finger, Push, Head };
enum class Mood { Sorry, Playful, Tired };
constexpr int kStyles = 4;
inline char const* Name(Style s) { return s == Style::Wave ? "a hand wave" : s == Style::Finger ? "a finger wag" : s == Style::Push ? "a palm push" : "head"; }

inline Style Pick(Mood m, float roll, int last, bool hand) {
  if (!hand) return Style::Head;
  float w[kStyles] = {0.5f, 0.05f, 0.25f, 0.2f};
  if (m == Mood::Playful) w[0] = 0.4f, w[1] = 0.35f, w[2] = 0.15f, w[3] = 0.1f;
  if (m == Mood::Tired) w[0] = 0.3f, w[1] = 0, w[2] = 0.4f, w[3] = 0.3f;
  if (last >= 0 && last < kStyles) w[last] = 0;
  float r = std::clamp(roll, 0.0f, 0.9999f) * (w[0] + w[1] + w[2] + w[3]);
  int pick = 0;
  for (int i = 0; i < kStyles; i++)
    if (w[i] > 0) {
      pick = i;
      if ((r -= w[i]) < 0) break;
    }
  return (Style)pick;
}

struct Pose {
  float arm = 0;
  float across = 0;
  float tip = 0;
  float lift = 0;
  float push = 0;
  float back = 0;
  float turn = 0;
  float roll = 0;
  float shoulder = 0;
};
struct Key {
  float t, v;
};
template <int N>
float Along(Key const (&k)[N], float t) {
  if (t <= k[0].t) return k[0].v;
  for (int i = 1; i < N; i++)
    if (t < k[i].t) {
      float x = (t - k[i - 1].t) / (k[i].t - k[i - 1].t);
      return k[i - 1].v + (k[i].v - k[i - 1].v) * x * x * (3 - 2 * x);
    }
  return k[N - 1].v;
}
inline float Length(Style s) { return s == Style::Push || s == Style::Head ? 1.45f : s == Style::Finger ? 1.75f : 1.6f; }

inline Pose At(Style s, float t, float size) {
  Pose p;
  static constexpr Key lean[] = {{0, 0}, {0.26f, 1.15f}, {0.5f, 0.8f}, {0.95f, 0.85f}, {1.4f, 0}};
  float body = Along(lean, t) * size;
  if (s == Style::Wave) {
    static constexpr Key arm[] = {{0.05f, 0}, {0.27f, 1}, {1.12f, 1}, {1.6f, 0}};
    static constexpr Key wag[] = {{0.05f, 0}, {0.24f, -0.7f}, {0.38f, 1}, {0.54f, -0.85f}, {0.72f, 0.7f}, {0.94f, -0.4f}, {1.16f, 0}};
    static constexpr Key lift[] = {{0.05f, -0.05f}, {0.3f, 0.025f}, {0.5f, 0}, {1.1f, -0.01f}, {1.6f, -0.08f}};
    p.arm = Along(arm, t), p.across = Along(wag, t) * size, p.tip = Along(wag, t - 0.045f) * size, p.lift = Along(lift, t);
    p.push = 0.03f * Along(arm, t + 0.05f);
    p.back = 4.5f * body, p.turn = 5 * body + 1.5f * p.across, p.roll = 5 * body, p.shoulder = 4 * p.arm;
  } else if (s == Style::Finger) {
    static constexpr Key arm[] = {{0.05f, 0}, {0.3f, 1}, {1.3f, 1}, {1.75f, 0}};
    static constexpr Key wag[] = {{0.38f, 0}, {0.5f, -0.9f}, {0.58f, -0.9f}, {0.72f, 1}, {0.82f, 1}, {0.98f, -0.8f}, {1.08f, -0.8f}, {1.26f, 0}};
    static constexpr Key lift[] = {{0.05f, -0.06f}, {0.28f, 0.03f}, {0.42f, 0}, {1.3f, 0}, {1.75f, -0.08f}};
    p.arm = Along(arm, t), p.across = 0.45f * Along(wag, t) * size, p.tip = Along(wag, t - 0.03f) * size, p.lift = Along(lift, t);
    p.back = 2 * body, p.turn = 3 * body, p.roll = 7 * body - 3 * Along(wag, t - 0.06f), p.shoulder = 3 * p.arm;
  } else if (s == Style::Push) {
    static constexpr Key arm[] = {{0.05f, 0}, {0.28f, 1}, {0.95f, 1}, {1.4f, 0}};
    static constexpr Key push[] = {{0.05f, -0.4f}, {0.27f, -0.55f}, {0.4f, 1.1f}, {0.6f, 0.2f}, {0.74f, 0.8f}, {0.95f, 0.45f}, {1.4f, -0.3f}};
    static constexpr Key wag[] = {{0.3f, -0.35f}, {0.45f, 0.3f}, {0.65f, -0.1f}, {0.8f, 0.2f}, {1.2f, 0}};
    static constexpr Key lift[] = {{0.05f, -0.06f}, {0.3f, 0}, {0.4f, 0.02f}, {0.95f, 0}, {1.4f, -0.08f}};
    float out = Along(push, t);
    p.arm = Along(arm, t), p.across = Along(wag, t) * size, p.tip = Along(wag, t - 0.05f) * size, p.lift = Along(lift, t), p.push = 0.07f * size * out;
    p.back = 4 * body + 2 * out * p.arm, p.turn = 9 * body, p.roll = 6 * body, p.shoulder = 5 * p.arm;
  } else {
    p.back = 6 * body, p.turn = 8 * body, p.roll = 8 * body, p.shoulder = 7 * body;
  }
  return p;
}
}
