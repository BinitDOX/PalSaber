#pragma once
#include <algorithm>
#include <cmath>

#include "Npc/SaberPlay/SpMath.hpp"

namespace PalSaber::SP {
class MakeRoom {
 public:
  static constexpr int kPoses = 7;
  struct Look {
    V shoulder[2], middle;
    V right, fwd;
    float halfWidth = 0.1f;
    float reach = 0.45f;
    struct {
      V palm, blade;
      bool right;
    } pose[2 * kPoses];
    int poses = 0;
    void Add(V palm, V blade, bool right) {
      if (poses < 2 * kPoses) pose[poses++] = {palm, blade, right};
    }
  };
  static constexpr float kFrom = 0.02f, kTo = 0.22f;
  static constexpr float kMost = 0.26f;
  static constexpr float kSkin = 0.05f;

  V Now() const { return now; }
  V Hips() const { return hips; }
  void Reset() { want = now = vel = hips = hipsVel = V{}; }
  void Step(Look const& look, float dt) {
    if (dt <= 0) return;
    if (look.poses == 0) {
      want = want * std::exp(-6 * dt);
    } else {
      float const step = std::min(0.02f, 2.0f * dt);
      float best = Cost(look, want);
      V const from = want;
      for (V d : {look.right, look.right * -1.0f, look.fwd, look.fwd * -1.0f}) {
        V to = from + V{d.x, 0, d.z} * step;
        if (float l = len(to); l > kMost) to = to * (kMost / l);
        if (float c = Cost(look, to); c < best) best = c, want = to;
      }
    }
    for (float left = dt; left > 1e-5f; left -= 0.012f) {
      float h = std::min(left, 0.012f);
      vel = vel + ((want - now) * (kFollow * kFollow) - vel * (2 * kFollow)) * h;
      now = now + vel * h;
      hipsVel = hipsVel + ((now - hips) * (kHips * kHips) - hipsVel * (2 * kHips)) * h;
      hips = hips + hipsVel * h;
    }
  }

  static float Inside(Look const& look, V palm, bool right, V off) {
    V S = look.shoulder[right] + off, M = look.middle + off, to = palm - S;
    float upper = look.reach * 0.46f, fore = look.reach - upper, d = clampf(len(to), std::fabs(upper - fore) + 0.01f, look.reach * 0.998f);
    V dir = norm(to), hint = look.right * (right ? 0.7f : -0.7f) + V{0, -1, 0} - look.fwd * 0.15f, pole = hint - dir * dot(hint, dir);
    pole = norm(pole);
    float c = clampf((upper * upper + d * d - fore * fore) / (2 * upper * d), -1, 1);
    V elbow = S + dir * (upper * c) + pole * (upper * std::sqrt(1 - c * c));
    float deep = -1;
    for (float u : {0.55f, 0.8f, 1.0f}) deep = std::max(deep, Depth(look, S + (elbow - S) * u - M));
    for (float u : {0.25f, 0.5f, 0.75f, 1.0f}) deep = std::max(deep, Depth(look, elbow + (palm - elbow) * u - M));
    return deep;
  }

  static float BladeInside(Look const& look, V palm, V blade, V off) {
    float deep = -1;
    for (float u : {0.12f, 0.3f, 0.5f, 0.75f, 1.0f}) deep = std::max(deep, Depth(look, palm + blade * u - look.middle - off));
    return deep - 0.03f;
  }

 private:
  static float Ease(float x) {
    x = clampf(x, 0, 1);
    return x * x * (3 - 2 * x);
  }
  static constexpr float kFollow = 13, kHips = 5;

  static float Depth(Look const& look, V p) {
    float y = p.y;
    if (y > 0.03f || y < -0.50f) return -1;
    float waist = Ease((-0.18f - y) / 0.2f);
    float w = lerpf(look.halfWidth + 0.005f, 0.155f, waist) * lerpf(1, 0.75f, Ease((y + 0.05f) / 0.08f)) + kSkin;
    float front = lerpf(0.132f, 0.135f, waist) * lerpf(1, 0.5f, Ease((y + 0.05f) / 0.08f)) + kSkin, back = lerpf(-0.045f, -0.08f, waist) - kSkin;
    float mid = (front + back) / 2, depth = (front - back) / 2, x = dot(p, look.right) / w, z = (dot(p, look.fwd) - mid) / depth;
    return (1 - std::sqrt(x * x + z * z)) * std::min(w, depth);
  }
  static float Cost(Look const& look, V off) {
    float sum = 0;
    for (int i = 0; i < look.poses; i++) {
      auto const& p = look.pose[i];
      V to = p.palm - look.shoulder[p.right];
      float in = std::max(0.0f, Inside(look, p.palm, p.right, off)), cut = std::max(0.0f, BladeInside(look, p.palm, p.blade, off));
      float over = std::max(0.0f, len(to - off) - 0.97f * std::max(look.reach, len(to)));
      sum += in * in + kBlade * cut * cut + 6 * over * over;
    }
    return sum / look.poses + kStay * dot(off, off);
  }
  static constexpr float kBlade = 20.0f;
  static constexpr float kStay = 0.004f;

  V want, now, vel, hips, hipsVel;
};
}
