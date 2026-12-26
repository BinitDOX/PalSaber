#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber::HoldOut {
using namespace M;
constexpr float kClear = 0.35f;
constexpr float kHalf = 0.14f;
constexpr float kDrop = 0.44f, kAhead = 0.30f;
constexpr float kAside = 0.20f;
constexpr float kFront = 0.10f;

struct Spot {
  V3 at{0, 0, 0};
  bool ok = false;
};
inline Spot Place(V3 shoulder, V3 eyes, V3 const* hand, float reach) {
  V3 toHer = flat(sub(shoulder, eyes));
  float d = len(toHer), far = 0.9f * reach, least = kClear + kHalf;
  if (d < 0.05f || reach < 0.1f) return {};
  toHer = mul(toHer, 1 / d);
  V3 side = v3(toHer.z, 0, -toHer.x);
  float aside = 0, down = kDrop;
  if (hand && len(sub(*hand, eyes)) < 1.0f) {
    V3 h = sub(*hand, eyes);
    aside = std::clamp(0.7f * dot(h, side), -kAside, kAside);
    down = std::clamp(kDrop + 0.35f * (-h.y - kDrop), kDrop - 0.04f, kDrop + 0.14f);
  }
  V3 at = add(eyes, add(add(mul(toHer, std::max(kAhead, d - far)), mul(side, aside)), v3(0, -down, 0)));
  for (int i = 0; i < 4; i++) {
    V3 a = sub(at, shoulder);
    if (len(a) > far) at = add(shoulder, mul(norm(a), far));
    V3 e = sub(at, eyes);
    if (len(e) < least) at = add(eyes, mul(norm(e), least));
  }
  V3 a = sub(at, shoulder);
  return {at, len(sub(at, eyes)) > least - 0.01f && at.y < eyes.y - 0.21f && len(a) < far + 0.02f && -dot(a, toHer) > kFront};
}

struct Held {
  V3 at{0, 0, 0};
  bool on = false, moving = false;
  float bad = 0;
  bool Step(V3 shoulder, V3 eyes, V3 const* hand, float reach, float dt) {
    Spot s = Place(shoulder, eyes, hand, reach);
    bad = s.ok ? 0 : bad + dt;
    if (!on) on = true, at = s.at;
    float off = len(sub(s.at, at));
    if (off > 0.15f || len(sub(at, eyes)) < kClear + kHalf - 0.02f) moving = true;
    if (moving) at = lerp(at, s.at, damp(9, dt)), moving = off > 0.02f;
    return bad < 0.25f;
  }
};

inline V3 PastEyes(V3 at, V3 from, V3 to, V3 eyes) {
  float r = std::min(kClear + kHalf, std::min(len(sub(from, eyes)), len(sub(to, eyes))));
  V3 e = sub(at, eyes);
  float l = len(e);
  return l >= r ? at : add(eyes, l > 0.01f ? mul(e, r / l) : v3(0, -r, 0));
}
}
