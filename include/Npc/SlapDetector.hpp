#pragma once
#include <algorithm>
#include <cmath>

namespace PalSaber {
class SlapDetector {
 public:
  struct P { float x, y, z; };
  static constexpr float kReach = 0.15f;
  static constexpr float kMinSpeed = 0.6f;
  static constexpr float kMaxSpeed = 12.0f;
  static constexpr float kMemory = 0.12f;

  struct Result {
    bool hit = false;
    float speed = 0;
    float dist = 9;
  };
  void Reset() { *this = SlapDetector{}; }
  Result Update(P palm, P hand, float dt, float reach = kReach, float minSpeed = kMinSpeed) {
    Result r;
    if (dt <= 0) return r;
    P prev = n > 0 ? at[0] : hand;
    float dtSpan = dt;
    for (int i = 0; i + 1 < n; i++) dtSpan += step[i];
    P old = n > 0 ? at[n - 1] : hand;
    r.dist = SegmentDistance(palm, prev, hand);
    float towards = 0;
    if (n == kFrames) {
      P v{(hand.x - old.x) / dtSpan, (hand.y - old.y) / dtSpan, (hand.z - old.z) / dtSpan};
      P d{palm.x - old.x, palm.y - old.y, palm.z - old.z};
      float l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
      if (l > 1e-3f) towards = (v.x * d.x + v.y * d.y + v.z * d.z) / l;
      if (Len(v) > kMaxSpeed) { Reset(); return r; }
    }
    age += dt;
    if (towards >= best || age > kMemory) best = towards, age = 0;
    r.speed = best;
    for (int i = kFrames - 1; i > 0; i--) at[i] = at[i - 1], step[i] = step[i - 1];
    at[0] = hand, step[0] = dt;
    n = std::min(n + 1, kFrames);
    r.hit = r.dist < reach && best >= minSpeed;
    return r;
  }

 private:
  static constexpr int kFrames = 3;
  static float Len(P a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
  static float SegmentDistance(P c, P a, P b) {
    P ab{b.x - a.x, b.y - a.y, b.z - a.z}, ac{c.x - a.x, c.y - a.y, c.z - a.z};
    float q = ab.x * ab.x + ab.y * ab.y + ab.z * ab.z;
    float t = q > 1e-9f ? std::min(1.0f, std::max(0.0f, (ac.x * ab.x + ac.y * ab.y + ac.z * ab.z) / q)) : 0;
    return Len({ac.x - ab.x * t, ac.y - ab.y * t, ac.z - ab.z * t});
  }
  P at[kFrames]{};
  float step[kFrames]{};
  int n = 0;
  float best = 0, age = 0;
};
}
