#pragma once
#include <algorithm>

#include "Utils/Math.hpp"

namespace PalSaber {
struct PointGesture {
  static constexpr float kFor = 2.0f, kNotice = 0.9f, kGrace = 0.3f;
  static constexpr float kRadius = 0.38f, kRange = 8.0f;

  static float RayMiss(M::V3 pos, M::V3 fwdIn, M::V3 feet, M::V3 head) {
    using namespace M;
    V3 fwd = norm(fwdIn);
    V3 a = add(feet, v3(0, 0.45f, 0)), b = add(head, v3(0, 0.15f, 0));
    float best = 1e9f;
    for (int i = 0; i <= 20; i++) {
      V3 q = lerp(a, b, i / 20.0f);
      float t = dot(sub(q, pos), fwd);
      if (t < 0.3f || t > kRange) continue;
      best = std::min(best, len(sub(add(pos, mul(fwd, t)), q)));
    }
    return best;
  }

  float held[2] = {0, 0}, off[2] = {0, 0};
  bool fired[2] = {false, false};

  void Reset() { *this = PointGesture{}; }
  int Feed(bool const on[2], M::V3 const rayPos[2], M::V3 const rayFwd[2], M::V3 feet, M::V3 head, float dt) {
    int fire = -1;
    for (int i : {0, 1}) {
      bool at = on[i] && RayMiss(rayPos[i], rayFwd[i], feet, head) < kRadius;
      if (at) off[i] = 0, held[i] += dt;
      else if ((off[i] += dt) > kGrace) held[i] = 0, fired[i] = false;
      if (held[i] >= kFor && !fired[i] && fire < 0) fired[i] = true, fire = i;
    }
    return fire;
  }
  int Leading(float& s) const {
    int i = held[1] > held[0] ? 1 : 0;
    s = fired[i] ? 0 : held[i];
    return i;
  }
};
}
