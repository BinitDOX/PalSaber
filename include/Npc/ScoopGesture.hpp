#pragma once
#include <algorithm>
#include <cmath>
#include <deque>

namespace PalSaber {
class ScoopGesture {
 public:
  enum class Kind { None, Beckon, Shoo };
  struct Input {
    float pitch = 0;
    float off = 180;
    float near = 99;
    float ahead = 0;
    float height = 0;
    bool trigger = false;
  };
  static constexpr float kMaxOff = 25, kSteep = 55;
  static constexpr float kNearAside = 0.35f, kMaxOffNear = 35;
  static float AimLimit(float near) {
    return std::clamp(near > 0.01f ? std::atan2(kNearAside, near) * 57.29578f : kMaxOffNear, kMaxOff, kMaxOffNear);
  }
  static constexpr float kRev = 8;
  static constexpr float kFast = 150;
  static constexpr float kSlowShare = 0.75f;
  static constexpr float kMinFlick = 25;
  static constexpr float kBackShare = 0.35f, kMinBack = 12;
  static constexpr float kLow = -35, kUpEnd = -50, kDownStart = -45, kDownEnd = -50;
  static constexpr float kMaxSpan = 3.0f;
  static constexpr float kMinAhead = 0.15f;
  static constexpr float kSmallMove = 0.12f, kMaxHandMove = 0.35f, kTurnPerCm = 1.4f;
  static constexpr float kConfirm = 0.25f, kCooldown = 3;
  struct Miss {
    char const* why = nullptr;
    float sweep = 0, speed = 0, slow = 0, move = 0, off = 0;
    float over = 0;
  };

  Kind Update(Input in, float dt, Miss* miss = nullptr) {
    if (miss) *miss = {};
    clock += dt, cool -= dt;
    if (in.trigger) clickAt = clock;
    if (!samples.empty()) {
      float last = samples.back().pitch;
      while (in.pitch - last > 180) in.pitch -= 360;
      while (in.pitch - last < -180) in.pitch += 360;
    }
    bool steep = std::abs(in.pitch) >= kSteep;
    if (pending != Kind::None) {
      if (clock - clickAt < 0.05f) {
        if (miss) *miss = pendingMiss, miss->why = "trigger click after it";
        Restart();
        return Kind::None;
      }
      if (clock - pendingAt >= kConfirm) {
        Kind k = pending;
        taken = pendingMiss;
        Restart(), cool = kCooldown;
        return k;
      }
      return Kind::None;
    }
    float limit = AimLimit(in.near);
    if (in.ahead <= kMinAhead || (!steep && in.off > 2 * limit) || clock - clickAt < 0.3f) {
      ReportLone(miss, true);
      Restart();
      return Kind::None;
    }
    float speed = 0;
    for (auto it = samples.rbegin(); it != samples.rend(); ++it)
      if (clock - it->t >= 0.04f) {
        speed = (in.pitch - it->pitch) / (clock - it->t);
        break;
      }
    samples.push_back({clock, in.pitch, in.height, steep ? 999.0f : in.off, steep ? 999.0f : in.off - limit, speed});
    while (!samples.empty() && clock - samples.front().t > kMaxSpan + 0.5f) samples.pop_front();
    if (samples.size() == 1) {
      startP = in.pitch, startT = clock, dir = 0;
    } else if (dir == 0) {
      if (std::abs(in.pitch - startP) >= kRev) dir = in.pitch > startP ? 1 : -1, extP = in.pitch, extT = clock;
    } else if ((in.pitch - extP) * dir > 0) {
      extP = in.pitch, extT = clock;
    } else if ((extP - in.pitch) * dir >= kRev) {
      strokes.push_back(Measure(startT, extT, dir));
      while (strokes.size() > 3) strokes.pop_front();
      startP = extP, startT = extT, dir = -dir, extP = in.pitch, extT = clock;
      if (cool <= 0 && Flick(strokes.back()) != 0) {
        flickSeen = true;
        if (lone < 0) lone = clock, loneFlick = strokes.back();
      }
    }
    if (cool > 0) {
      if (strokes.size() > 1) strokes.pop_front();
      return Kind::None;
    }
    if (dir != 0 && strokes.size() >= 2) {
      Stroke cur = Measure(startT, extT, dir);
      bool done = (std::abs(speed) < 0.25f * cur.peak || (in.pitch - extP) * dir < 0) && clock - cur.t1 < 0.3f;
      if (done) {
        Kind k = Match(strokes[strokes.size() - 2], strokes.back(), cur, miss);
        if (k != Kind::None) {
          pending = k, pendingAt = clock, lone = -1;
          return Kind::None;
        }
      }
    }
    ReportLone(miss, false);
    return Kind::None;
  }
  bool Pending() const { return pending != Kind::None; }
  bool TakeFlick() { bool f = flickSeen; flickSeen = false; return f; }
  Miss const& Taken() const { return taken; }
  void Reset() { Restart(); }

 private:
  struct Sample {
    float t, pitch, height, off, over, speed;
  };
  struct Stroke {
    int dir;
    float t0, t1, p0, p1, peak, move, off, over;
  };
  Stroke Measure(float t0, float t1, int d) const {
    Stroke s{d, t0, t1, 0, 0, 0, 0, 999, 999};
    float hMin = 99, hMax = -99;
    bool first = true;
    for (auto const& x : samples) {
      if (x.t < t0 - 1e-4f || x.t > t1 + 1e-4f) continue;
      if (first) s.p0 = x.pitch, first = false;
      if (std::abs(x.pitch - s.p0) <= 3) s.t0 = x.t;
      else break;
    }
    for (auto const& x : samples) {
      if (x.t < s.t0 - 1e-4f || x.t > t1 + 1e-4f) continue;
      s.p1 = x.pitch;
      s.peak = std::max(s.peak, x.speed * d);
      hMin = std::min(hMin, x.height), hMax = std::max(hMax, x.height), s.off = std::min(s.off, x.off), s.over = std::min(s.over, x.over);
    }
    s.move = hMax > hMin ? hMax - hMin : 0;
    return s;
  }
  static int Flick(Stroke const& s) { return s.peak >= kFast && Shaped(s) ? s.dir : 0; }
  static bool Shaped(Stroke const& s) {
    if (std::abs(s.p1 - s.p0) < kMinFlick) return false;
    return s.dir > 0 ? s.p0 <= kLow && s.p1 >= kUpEnd : s.p0 >= kDownStart && s.p1 <= kDownEnd;
  }
  static bool WristFlick(Stroke const& s) {
    float turn = std::abs(s.p1 - s.p0);
    return s.move <= kSmallMove || (s.move <= kMaxHandMove && turn >= kTurnPerCm * s.move * 100);
  }
  Kind Match(Stroke const& a, Stroke const& back, Stroke const& b, Miss* miss) const {
    if (a.dir != b.dir || back.dir != -a.dir) return Kind::None;
    bool up = a.dir > 0;
    float backTurn = std::abs(back.p1 - back.p0);
    if (!Shaped(a) || !Shaped(b) || backTurn < std::max(kMinBack, kBackShare * std::abs(a.p1 - a.p0))) return Kind::None;
    Miss m{nullptr, std::abs(a.p1 - a.p0), std::min(a.peak, b.peak), back.peak, std::max(a.move, b.move), std::min({a.off, back.off, b.off}),
           std::min({a.over, back.over, b.over})};
    if (b.t1 - a.t0 > kMaxSpan) m.why = "three strokes over 3 s";
    else if (m.over > 0) m.why = "never aimed at the companion";
    else if (m.speed < kFast) m.why = "flicks too slow";
    else if (m.slow > kSlowShare * m.speed) m.why = "return stroke too fast";
    else if (!WristFlick(a) || !WristFlick(b)) m.why = "whole arm moved, not only the wrist";
    if (m.why) {
      if (miss) *miss = m;
      return Kind::None;
    }
    pendingMiss = m;
    return up ? Kind::Shoo : Kind::Beckon;
  }
  void ReportLone(Miss* miss, bool now) {
    if (lone < 0 || (!now && clock - lone < 2.0f)) return;
    lone = -1;
    if (miss && !miss->why) {
      auto const& s = loneFlick;
      *miss = {"only one flick, two required", std::abs(s.p1 - s.p0), s.peak, 0, s.move, s.off, s.over};
    }
  }
  void Restart() {
    samples.clear(), strokes.clear();
    pending = Kind::None, dir = 0, startP = 0, startT = clock, extP = 0, extT = clock;
  }
  std::deque<Sample> samples;
  std::deque<Stroke> strokes;
  Stroke loneFlick{};
  int dir = 0;
  float startP = 0, startT = 0, extP = 0, extT = 0;
  Kind pending = Kind::None;
  mutable Miss pendingMiss;
  Miss taken;
  float clock = 0, pendingAt = 0, clickAt = -99, cool = 0, lone = -1;
  bool flickSeen = false;
};
}
