#pragma once
#include <algorithm>
#include <cmath>

namespace PalSaber {
class HandUpDetector {
 public:
  struct P { float x, y, z; };
  static constexpr float kLow = -0.42f, kHigh = 0.40f;
  static constexpr float kReach = 0.06f;
  static constexpr float kUpright = 0.25f;
  static constexpr float kStill = 0.5f;
  static constexpr float kHold = 0.22f;
  static constexpr float kNear = 1.9f;
  static constexpr float kHerHead = 0.18f;
  static constexpr float kRise = 0.15f, kRiseTime = 0.05f;

  struct Seen {
    char const* why = "not seen yet";
    float up = 0, reach = 0, tilt = 0, speed = 0, apart = 0, toHead = 0, held = 0, rise = 0;
  };

  void Reset() { *this = HandUpDetector{}; }
  bool Update(P hand, P pointing, P yourHead, P herHead, float dt) {
    if (dt <= 0) return !now.why;
    P v = seen ? P{(hand.x - last.x) / dt, (hand.y - last.y) / dt, (hand.z - last.z) / dt} : P{0, 0, 0};
    last = hand;
    float k = seen ? 1 - std::exp(-dt / 0.06f) : 1.0f;
    speed += (Len(v) - speed) * k;
    P to{herHead.x - yourHead.x, 0, herHead.z - yourHead.z};
    float height = hand.y - yourHead.y;
    low = !seen || height < low ? height : low + (height - low) * (1 - std::exp(-1.5f * dt));
    seen = true;
    now.rise = height - low;
    now.apart = Len(to), now.up = hand.y - yourHead.y, now.tilt = pointing.y, now.speed = speed;
    now.reach = now.apart > 0.05f ? ((hand.x - yourHead.x) * to.x + (hand.z - yourHead.z) * to.z) / now.apart : 0;
    now.toHead = Len({hand.x - herHead.x, hand.y - herHead.y, hand.z - herHead.z});
    now.why = now.apart >= kNear       ? "companion too far"
              : now.up <= kLow         ? "hand too low"
              : now.up >= kHigh        ? "hand too high"
              : now.toHead <= kHerHead ? "hand at companion's head"
              : now.reach <= kReach    ? "hand not towards companion"
              : now.tilt <= kUpright   ? "controller not upright"
              : speed >= kStill        ? "hand still moving"
                                       : nullptr;
    held = now.why ? 0 : held + dt;
    now.held = held;
    if (!now.why && held < kHold) now.why = "not held long enough";
    bool going = now.apart < kNear && now.up > kLow && now.up < kHigh && now.reach > -0.05f && now.toHead > kHerHead && now.rise >= kRise;
    risen = going ? risen + dt : 0;
    return !now.why;
  }
  Seen const& Last() const { return now; }
  bool Quick() const { return risen >= kRiseTime; }
  bool Tried() const { return seen && now.why && now.up > kLow - 0.1f && now.up < kHigh && now.tilt > 0 && now.apart < kNear + 0.5f; }

 private:
  static float Len(P a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
  P last{0, 0, 0};
  Seen now;
  float speed = 0, held = 0, low = 0, risen = 0;
  bool seen = false;
};
}
