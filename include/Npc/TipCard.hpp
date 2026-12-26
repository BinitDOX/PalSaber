#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber::TipCard {
using namespace M;
constexpr float kWidth = 92, kHeight = 38, kPad = 3;
constexpr float kPicW = 34, kPicH = 34 * 104.0f / 128;
constexpr float kButtonH = 6.5f, kLaterW = 18, kSkipW = 23;
constexpr float kPicX = -kWidth / 2 + kPad + kPicW / 2, kPicY = kHeight / 2 - kPad - kPicH / 2 - 0.5f;
constexpr float kTextL = -kWidth / 2 + kPad + kPicW + 4, kTextW = kWidth / 2 - kPad - kTextL, kTextX = kTextL + kTextW / 2;
constexpr float kTitleH = 7, kTitleY = kHeight / 2 - kPad - kTitleH / 2;
constexpr float kButtonY = -kHeight / 2 + kPad + kButtonH / 2;
constexpr float kLineTop = kTitleY - kTitleH / 2 - 0.6f, kLineBottom = kButtonY + kButtonH / 2 + 1.2f;
constexpr float kLaterX = kTextL + kLaterW / 2, kSkipX = kTextL + kLaterW + 3 + kSkipW / 2;
constexpr float kButtonX[2] = {kLaterX, kSkipX}, kButtonW[2] = {kLaterW, kSkipW};

inline void Axes(V3 fwd, V3& right, V3& up) {
  V3 u = v3(0, 1, 0);
  right = norm(v3(u.y * fwd.z - u.z * fwd.y, u.z * fwd.x - u.x * fwd.z, u.x * fwd.y - u.y * fwd.x));
  up = v3(fwd.y * right.z - fwd.z * right.y, fwd.z * right.x - fwd.x * right.z, fwd.x * right.y - fwd.y * right.x);
}
inline V3 Drawn(V3 at, V3 fwd, float metresPerUnit, float x, float y) {
  V3 right, up;
  Axes(fwd, right, up);
  return add(at, add(mul(right, x * metresPerUnit), mul(up, y * metresPerUnit)));
}
constexpr float kRound = 4;
struct Hit {
  bool onCard = false;
  int button = -1;
  float x = 0, y = 0;
};
inline Hit Test(V3 o, V3 d, V3 at, V3 fwd, float metresPerUnit) {
  Hit h;
  float den = dot(d, fwd);
  if (std::abs(den) < 1e-3f || metresPerUnit <= 0) return h;
  float s = dot(sub(at, o), fwd) / den;
  if (s <= 0 || s > 6) return h;
  V3 right, up, p = sub(add(o, mul(d, s)), at);
  Axes(fwd, right, up);
  h.x = dot(p, right) / metresPerUnit, h.y = dot(p, up) / metresPerUnit;
  h.onCard = std::abs(h.x) < kWidth / 2 + kRound && std::abs(h.y) < kHeight / 2 + kRound;
  for (int b : {0, 1})
    if (std::abs(h.x - kButtonX[b]) < kButtonW[b] / 2 + 0.6f && std::abs(h.y - kButtonY) < kButtonH / 2 + 0.6f) h.button = b;
  return h;
}
constexpr float kClear = 1.5f, kLowestDown = 45;
inline float DownBelow(float want, float lowest, float metresPerUnit, float dist) {
  float half = std::atan((kHeight / 2 + kRound) * metresPerUnit / dist) * RAD;
  return std::max(want, std::min(lowest + half + kClear, kLowestDown));
}
}
