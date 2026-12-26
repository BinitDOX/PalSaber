#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber::Invites {
class ArmsUp {
 public:
  static constexpr float kStart = 0.12f, kKeep = 0.02f;
  static constexpr float kSlip = 0.3f;
  void Reset() { *this = {}; }
  void Update(bool found, float upL, float upR, float dt) {
    float low = std::min(upL, upR);
    if (held <= 0) {
      if (found && low > kStart) held = dt, slip = 0;
      return;
    }
    slip = found && low > kKeep ? 0 : slip + dt;
    if (slip > kSlip) Reset();
    else held += dt;
  }
  float Held() const { return held; }

 private:
  float held = 0, slip = 0;
};

class FloorTap {
 public:
  struct Hand {
    bool found = false;
    M::V3 grip{0, 0, 0}, forward{0, 0, 1};
  };
  enum class Heard { None, One, Two };
  static constexpr float kBlade = 1.0f;
  static constexpr float kApart = 1.3f, kSpot = 0.3f;
  static constexpr float kTipApart = 0.85f;

  static constexpr float kAway = 45;

  void Reset() { hands[0] = hands[1] = {}; }
  Heard Update(Hand const in[2], float floorY, M::V3 her, float dt, int& hand, M::V3& at) {
    Heard heard = Heard::None;
    miss = nullptr;
    if (dt <= 0) return heard;
    for (int h : {0, 1}) {
      auto& s = hands[h];
      s.since += dt;
      if (!in[h].found) {
        s.grip.on = s.tip.on = false;
        s.count = 0;
        continue;
      }
      M::V3 g = in[h].grip, t = M::add(g, M::mul(M::norm(in[h].forward), kBlade));
      char const *grip = nullptr, *tip = nullptr;
      bool byGrip = s.grip.Step(g, g, floorY, dt, kGrip, grip);
      bool byTip = s.tip.Step(t, g, floorY, dt, kTip, tip) && g.y - floorY > 0.3f;
      if (grip) miss = grip, missLow = s.grip.low;
      if (byTip && !byGrip && (AtHer(s.tip.from, s.tip.start, her) || AtHer(g, s.tip.lowAt, her))) {
        miss = "blade aimed at the companion: beckon, not a tap", missLow = s.tip.low;
        continue;
      }
      if (!byGrip && !byTip) continue;
      M::V3 spot = byGrip ? s.grip.lowAt : s.tip.lowAt;
      spot.y = floorY;
      if (s.since < 0.15f) continue;
      bool second = s.count == 1 && s.since < (byGrip ? kApart : kTipApart) && M::len(M::sub(spot, s.spot)) < kSpot;
      s.count = second ? 0 : 1, s.since = 0, s.spot = spot;
      if (!second && !byGrip) continue;
      heard = second ? Heard::Two : Heard::One, hand = h, at = spot;
    }
    return heard;
  }
  char const* Miss(float& low) const { return low = missLow, miss; }

 private:
  static bool AtHer(M::V3 hand, M::V3 point, M::V3 her) {
    M::V3 a = M::sub(point, hand), b = M::sub(her, hand);
    a.y = b.y = 0;
    if (M::len(a) < 0.1f || M::len(b) < 0.2f) return true;
    return M::dot(M::norm(a), M::norm(b)) > std::cos(kAway * M::DEG);
  }
  struct Rule {
    float contact, drop, speed;
    float travel, sink;
    float steep;
  };
  static constexpr Rule kGrip{0.20f, 0.10f, 0.5f, 0.35f, 9, 9}, kTip{0.10f, 0.25f, 1.5f, 0.12f, 0.15f, 0.7f};
  static constexpr float kBack = 0.05f, kStay = 0.35f;
  struct Track {
    bool on = false, falling = false;
    float last = 0, top = 0, low = 0, peak = 0, stay = 0;
    M::V3 lowAt{0, 0, 0}, from{0, 0, 0}, start{0, 0, 0}, lastHand{0, 0, 0};
    bool Step(M::V3 p, M::V3 hand, float floorY, float dt, Rule const& r, char const*& miss) {
      float h = p.y - floorY, v = on ? (h - last) / dt : 0;
      M::V3 was = on ? lastHand : hand;
      last = h, lastHand = hand;
      if (!on || std::abs(v) > 12) return on = true, falling = false;
      if (!falling) {
        if (v < -0.2f) falling = true, top = h - v * dt, low = h, lowAt = p, peak = -v, stay = 0, from = was, start = p;
        return false;
      }
      peak = std::max(peak, -v);
      if (h < low) low = h, lowAt = p, stay = 0;
      else stay += dt;
      if (h < low + kBack) {
        if (stay > kStay) falling = false;
        return false;
      }
      falling = false;
      M::V3 went = M::sub(hand, from);
      float sunk = -went.y;
      went.y = 0;
      bool knock = top - low >= r.drop && peak >= r.speed && M::len(went) <= r.travel && sunk <= r.sink && from.y - floorY - top <= r.steep;
      if (knock && low > r.contact && low < r.contact + 0.15f) miss = "not close enough to floor";
      return knock && low <= r.contact;
    }
  };
  struct State {
    Track grip, tip;
    int count = 0;
    float since = 9;
    M::V3 spot{0, 0, 0};
  };
  State hands[2];
  char const* miss = nullptr;
  float missLow = 0;
};
}
