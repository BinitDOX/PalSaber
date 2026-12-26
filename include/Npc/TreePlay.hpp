#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

#include "Npc/TreeShape.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::TreePlay {
using namespace M;

struct Swing {
  float out = 0, side = 0, vOut = 0, vSide = 0;
  float rest = 0;
  static constexpr float kSpeed = 8.5f, kDamp = 1.7f, kIn = -0.22f, kOut = 0.95f;
  bool Still() const { return std::abs(out) + std::abs(side - rest) < 0.003f && std::abs(vOut) + std::abs(vSide) < 0.02f; }
  void Step(float dt) {
    for (float left = std::min(dt, 0.1f); left > 0; left -= 0.012f) {
      float h = std::min(left, 0.012f), slow = std::exp(-kDamp * h);
      vOut = (vOut - kSpeed * kSpeed * std::sin(out) * h) * slow;
      vSide = (vSide - kSpeed * kSpeed * std::sin(side - rest) * h) * slow;
      out += vOut * h, side += vSide * h;
      if (out < kIn) out = kIn, vOut = std::abs(vOut) * 0.35f;
      if (out > kOut) out = kOut, vOut = -std::abs(vOut) * 0.4f;
      if (std::abs(side) > kOut) side = std::copysign(kOut, side), vSide *= -0.4f;
    }
    if (Still()) out = 0, side = rest, vOut = vSide = 0;
  }
  void Push(float o, float s) { vOut = clamp(vOut + o, -9, 9), vSide = clamp(vSide + s, -9, 9); }
};
inline V3 Out(V3 hang) { return norm(flat(hang)); }
inline V3 Side(V3 hang) {
  V3 o = Out(hang);
  return v3(o.z, 0, -o.x);
}
inline Q Turn(V3 hang, Swing const& s) {
  V3 o = Out(hang), w = add(mul(v3(-o.z, 0, o.x), s.out), mul(o, s.side));
  float a = len(w);
  if (a < 1e-5f) return Q(0, 0, 0, 1);
  V3 k = mul(w, std::sin(a / 2) / a);
  return Q(k.x, k.y, k.z, std::cos(a / 2));
}
inline V3 Ball(V3 hang, Swing const& s) { return add(hang, rot(Turn(hang, s), v3(0, -TreeShape::kBaubleDrop, 0))); }

constexpr float kTouch = 0.045f, kLeave = 0.085f;
constexpr float kStarTouch = 0.14f, kStarLeave = 0.24f;
inline float Strength(float speed) { return clamp01((speed - 0.05f) / 1.4f); }
inline void Hit(Swing& s, V3 hang, V3 ball, V3 from, V3 v) {
  V3 way = len(flat(v)) > 0.15f ? norm(flat(v)) : len(flat(sub(ball, from))) > 0.005f ? norm(flat(sub(ball, from))) : Side(hang);
  float k = 1.8f + 5.0f * Strength(len(v));
  s.Push(k * dot(way, Out(hang)), k * dot(way, Side(hang)));
}

constexpr float kBout = 6, kAnswerIn = 5;
inline bool NewBout(float now, float lastTouch) { return now - lastTouch > kBout; }

constexpr int kNothing = -1, kStar = -2;
constexpr float kAimWide = 0.033f;
inline int Aimed(V3 o, V3 d, std::vector<V3> const& balls, float* away = nullptr) {
  int best = kNothing;
  float bestT = 6, bestMiss = 1;
  auto look = [&](V3 c, float r, int id) {
    V3 to = sub(c, o);
    float t = dot(to, d);
    if (t < 0.25f || t >= 6) return;
    float miss = len(sub(to, mul(d, t))) / std::max(r, t * kAimWide);
    if (miss >= bestMiss) return;
    best = id, bestT = t, bestMiss = miss;
  };
  for (size_t i = 0; i < balls.size(); i++)
    if (dot(flat(balls[i]), flat(sub(o, balls[i]))) > 0) look(balls[i], 0.07f, (int)i);
  look(v3(0, TreeShape::kStarY, 0), 0.14f, kStar);
  if (away) *away = bestT;
  return best;
}

inline float ToSofa(V3 o, V3 d, V3 sofa, float yaw) {
  Q back = inv(euler(0, yaw, 0));
  V3 from = rot(back, sub(o, sofa)), way = rot(back, norm(d));
  auto box = [&](V3 lo, V3 hi) {
    float in = 0, out = 99;
    for (auto [f, w, l, h] : {std::array{from.x, way.x, lo.x, hi.x}, std::array{from.y, way.y, lo.y, hi.y}, std::array{from.z, way.z, lo.z, hi.z}}) {
      if (std::abs(w) < 1e-6f) {
        if (f < l || f > h) return 99.0f;
        continue;
      }
      float a = (l - f) / w, b = (h - f) / w;
      in = std::max(in, std::min(a, b)), out = std::min(out, std::max(a, b));
    }
    return in <= out ? in : 99.0f;
  };
  return std::min(box(v3(-0.90f, 0, -0.57f), v3(0.90f, 0.86f, -0.37f)), box(v3(-0.915f, 0, -0.57f), v3(0.915f, 0.475f, 0.25f)));
}

enum Lights { kWarm, kColours, kTwinkle, kOff, kModes };
constexpr char const* kModeName[] = {"warm white", "colourful", "twinkling", "off"};
struct Rgb {
  float r, g, b, glow;
};
inline Rgb Light(int mode, int group, float t) {
  constexpr Rgb colour[4] = {{1.0f, 0.36f, 0.34f, 1}, {0.45f, 1.0f, 0.50f, 1}, {0.42f, 0.70f, 1.0f, 1}, {1.0f, 0.84f, 0.32f, 1}};
  constexpr Rgb dark{0.30f, 0.33f, 0.31f, 0};
  if (mode == kWarm) return {1.0f, 0.90f, 0.62f, 1};
  if (mode == kColours) return colour[group & 3];
  if (mode != kTwinkle) return dark;
  float k = 0.12f + 0.88f * smoothstep(0.5f + 0.5f * std::sin(t * 2.4f + (group / 2) * PI));
  Rgb c = colour[group & 3];
  return {dark.r + (c.r - dark.r) * k, dark.g + (c.g - dark.g) * k, dark.b + (c.b - dark.b) * k, c.glow * k};
}
inline int NextMode(int mode) { return mode < 0 || mode >= kModes - 1 ? 0 : mode + 1; }

constexpr float kFixFor = 2.5f, kFixedAt = 1.62f;
inline V3 FixAt(float t, V3 ball, V3 toHer, float& weight, float& turning) {
  float u = clamp01((t - 0.35f) / 0.55f);
  weight = smoothstep(1 - (1 - u) * (1 - u)) * smoothstep((2.35f - t) / 0.45f);
  turning = t > 1.0f && t < 1.75f ? std::sin((t - 1.0f) / 0.75f * PI) : 0;
  V3 s = v3(toHer.z, 0, -toHer.x);
  return add(ball, add(mul(toHer, 0.045f), add(mul(s, 0.035f * turning), v3(0, -0.01f + 0.02f * turning, 0))));
}
inline V3 FixNear(V3 tree, V3 stand) {
  V3 p = add(stand, mul(norm(flat(sub(tree, stand))), 0.45f));
  return v3(p.x, 1.08f, p.z);
}

constexpr float kStandOff = 0.80f, kStandAngle = 35;
inline V3 StandAt(V3 tree) {
  V3 you = norm(mul(flat(tree), -1)), s = v3(-you.z, 0, you.x);
  if (s.z < 0) s = mul(s, -1);
  return add(flat(tree), mul(add(mul(you, std::cos(kStandAngle * DEG)), mul(s, std::sin(kStandAngle * DEG))), kStandOff));
}
}
