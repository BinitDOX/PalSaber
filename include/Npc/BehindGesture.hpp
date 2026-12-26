#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber {
class BehindGesture {
 public:
  struct Hand {
    bool found = false;
    M::V3 pos{0, 0, 0}, blade{0, 0, 1};
  };
  struct Input {
    M::V3 head{0, 1.6f, 0}, forward{0, 0, 1};
    M::V3 her{0, 1.4f, 3};
    Hand hands[2];
  };
  static constexpr float kLook = 20, kLookSweep = 32;
  static constexpr float kLookFor = 0.35f;
  static constexpr float kPointing = 25;
  static constexpr float kPointFor = 0.12f;
  static constexpr float kStraight = 0.38f;
  static constexpr float kStretched = 0.30f;
  static constexpr float kQuarter = 75;
  static constexpr float kLongest = 1.6f;

  bool Update(Input const& in, float dt) {
    using namespace M;
    note = nullptr;
    if (dt <= 0) return false;
    V3 toHer = sub(in.her, in.head);
    float off = Angle(in.forward, toHer);
    looked = off <= kLook ? looked + dt : 0;
    bool done = false;
    for (int i = 0; i < 2; i++) done = One(i, in, off, flat(toHer), dt) || done;
    if (done) *this = BehindGesture{};
    return done;
  }
  char const* Note() const { return note; }
  float Reached() const { return reached; }

 private:
  struct Track {
    float pointed = 0, sweep = -1, turned = 0, last = 0, most = 0;
  };
  static float Angle(M::V3 a, M::V3 b) {
    return std::acos(M::clamp(M::dot(M::norm(a), M::norm(b)), -1.0f, 1.0f)) * M::RAD;
  }
  static float Round(M::V3 a, M::V3 b) {
    return std::remainder(std::atan2(a.x, a.z) - std::atan2(b.x, b.z), 2 * 3.14159265f) * M::RAD;
  }

  bool One(int i, Input const& in, float off, M::V3 toHer, float dt) {
    using namespace M;
    Track& t = tracks[i];
    Hand const& h = in.hands[i];
    auto stop = [&](char const* why) {
      if (t.sweep >= 0 && t.most > 35 && why) note = why, reached = t.most;
      t = Track{};
      return false;
    };
    if (!h.found) return stop(nullptr);
    V3 fwd = norm(toHer), right = v3(fwd.z, 0, -fwd.x);
    V3 shoulder = add(in.head, add(mul(right, i ? 0.17f : -0.17f), v3(0, -0.24f, 0)));
    V3 arm = sub(h.pos, shoulder), level = flat(arm);
    float reach = len(arm);
    V3 her = add(in.her, v3(0, -0.25f, 0));
    bool atHer = std::min(Angle(h.blade, sub(her, h.pos)), Angle(h.blade, sub(in.her, h.pos))) <= kPointing &&
                 Angle(level, toHer) <= kPointing + 8 && reach >= kStraight;
    if (t.sweep < 0) {
      if (looked >= kLookFor && atHer) {
        t.pointed += dt;
        t.last = Round(level, toHer);
        return false;
      }
      if (t.pointed < kPointFor || off > kLookSweep) return stop(nullptr);
      t.sweep = 0, t.turned = t.last;
    }
    t.sweep += dt;
    float now = Round(level, toHer);
    t.turned += std::remainder(now - t.last, 360.0f);
    t.last = now;
    if (atHer) {
      if (std::abs(t.turned) < 15) t.sweep = 0, t.most = 0;
      return false;
    }
    float far = std::abs(t.turned);
    if (off > kLookSweep) return stop("looked away");
    if (reach < kStretched) return stop("arm not stretched");
    if (std::abs(arm.y) > 0.75f * reach) return stop("arm raised or lowered");
    if (far < t.most - 20) return stop("turned back before reaching behind");
    if (t.sweep > kLongest) return stop("too slow");
    if (far > 30 && Angle(flat(h.blade), level) > 70) return stop("saber not following arm");
    t.most = std::max(t.most, far);
    return far >= kQuarter && h.pos.z < in.head.z + 0.1f;
  }

  Track tracks[2];
  float looked = 0, reached = 0;
  char const* note = nullptr;
};
}
