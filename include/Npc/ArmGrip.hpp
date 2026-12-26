#pragma once
#include <algorithm>
#include <cmath>

namespace PalSaber {
class ArmGrip {
 public:
  struct P {
    float x = 0, y = 0, z = 0;
  };
  struct Arm {
    float upper = 0.25f, fore = 0.22f;
    float gripAhead = 0.05f;
    float gripOut = 0.022f;
  };
  struct Result {
    P elbow, wrist;
    P back;
    P fingers, knuckles;
    float twist = 0;
    float flex = 0, side = 0;
    float elbowOut = 0;
    float overFlex = 0, overSide = 0, overTwist = 0;
    float before = 0;
    float gap = 0;
  };
  static constexpr float kFlexMin = -60, kFlexMax = 62, kSideMin = -38, kSideMax = 20, kTwist = 80;
  static constexpr float kElbowMin = -6, kElbowMax = 15, kLieMin = 0, kLieMax = 52;

  void Reset() { seen = false; }
  static inline float rollSpeed = 1500;

  Result Solve(Arm const& arm, P shoulder, P handle, P blade, float dt) {
    blade = Norm(blade);
    if (!seen) {
      around = Any(blade);
    } else {
      around = Turn(around, lastBlade, blade);
      around = Norm(Sub(around, Mul(blade, Dot(around, blade))));
    }
    lastBlade = blade;
    Hang(Norm(Sub(seen ? Add(handle, toWrist) : handle, shoulder)), dt);
    In in{arm, shoulder, handle, blade, around, hang};
    if (!seen) {
      want = Global(in);
      now = want;
      seen = true;
      return Keep(Make(in, now), handle);
    }
    Free last = want;
    want = Local(in, want, last);
    float here = Cost(in, want);
    skip = !skip;
    if (here > 4 && !skip) {
      Free other = Local(in, Global(in), want);
      if (Cost(in, other) < 0.5f * here) want = other;
    }
    auto follow = [&](float& x, float to, float perSecond, bool wrap) {
      float d = to - x;
      if (wrap) d = Wrap(d);
      float step = d * (1 - std::exp(-45.0f * dt)), most = perSecond * dt;
      x += std::max(-most, std::min(most, step));
      if (wrap) x = Wrap(x);
    };
    follow(now.elbow, want.elbow, 200, false);
    Free fist = now;
    if (std::abs(Wrap(want.around - now.around)) > 60) fist.around = want.around, fist.lie = want.lie;
    fist = Local(in, fist, now, false);
    follow(now.around, fist.around, rollSpeed, true);
    follow(now.lie, fist.lie, 300, false);
    return Keep(Make(in, now), handle);
  }

 private:
  Result Keep(Result r, P handle) {
    toWrist = Sub(r.wrist, handle);
    return r;
  }
  void Hang(P dir, float dt) {
    P hint{0.7f, -1, -0.15f}, to = Norm(Sub(hint, Mul(dir, Dot(hint, dir))));
    P from = Sub(hang, Mul(dir, Dot(hang, dir)));
    if (!seen || Len(from) < 0.2f) {
      hang = to;
      return;
    }
    from = Norm(from);
    float angle = std::atan2(Dot(Cross(from, to), dir), Dot(from, to)) * kDeg;
    float step = angle * (1 - std::exp(-12.0f * dt)), most = 360 * dt;
    hang = Spin(from, dir, std::max(-most, std::min(most, step)));
  }
  struct Free {
    float around = 0, elbow = 0, lie = 22;
  };
  struct In {
    Arm arm;
    P shoulder, handle, blade, around, hang;
  };
  static constexpr float kDeg = 57.29578f;
  static P Add(P a, P b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
  static P Sub(P a, P b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
  static P Mul(P a, float s) { return {a.x * s, a.y * s, a.z * s}; }
  static float Dot(P a, P b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
  static P Cross(P a, P b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
  static float Len(P a) { return std::sqrt(Dot(a, a)); }
  static P Norm(P a) {
    float l = Len(a);
    return l > 1e-6f ? Mul(a, 1 / l) : P{0, 0, 1};
  }
  static P Any(P d) { return Norm(Cross(d, std::abs(d.y) < 0.9f ? P{0, 1, 0} : P{0, 0, 1})); }
  static P Spin(P v, P axis, float deg) {
    float a = deg / kDeg;
    return Add(Mul(v, std::cos(a)), Mul(Cross(axis, v), std::sin(a)));
  }
  static P Turn(P v, P a, P b) {
    P c = Cross(a, b);
    float d = Dot(a, b);
    if (d < -0.9999f) return v;
    return Add(Add(Mul(v, d), Cross(c, v)), Mul(c, Dot(c, v) / (1 + d)));
  }
  static float Wrap(float a) {
    while (a > 180) a -= 360;
    while (a < -180) a += 360;
    return a;
  }
  static float Over(float x, float lo, float hi) { return x < lo ? lo - x : x > hi ? x - hi : 0; }
  static float Asin(float x) { return std::asin(std::max(-1.0f, std::min(1.0f, x))) * kDeg; }

  static Result Make(In const& in, Free f) {
    Result r = Pose(in, f), down = r;
    if (f.elbow != 0) f.elbow = 0, down = Pose(in, f);
    r.before = std::max(down.overFlex, std::max(down.overSide, down.overTwist));
    return r;
  }
  static Result Pose(In const& in, Free f) {
    Result r;
    float l = f.lie / kDeg;
    P out = Spin(in.around, in.blade, f.around);
    r.fingers = Add(Mul(out, std::cos(l)), Mul(in.blade, std::sin(l)));
    r.knuckles = Sub(Mul(in.blade, std::cos(l)), Mul(out, std::sin(l)));
    P palm = Cross(r.fingers, r.knuckles);
    r.wrist = Sub(Sub(in.handle, Mul(r.fingers, in.arm.gripAhead)), Mul(palm, in.arm.gripOut));
    P to = Sub(r.wrist, in.shoulder);
    float dist = Len(to), a = in.arm.upper, b = in.arm.fore, most = (a + b) * 0.998f;
    float least = std::abs(a - b) + 0.01f;
    r.gap = std::max(0.0f, std::max(dist - most, least - dist));
    P dir = Norm(to);
    float d = std::max(least, std::min(dist, most));
    P pole = Spin(Norm(Sub(in.hang, Mul(dir, Dot(in.hang, dir)))), dir, f.elbow);
    float c = std::max(-1.0f, std::min(1.0f, (a * a + d * d - b * b) / (2 * a * d)));
    r.elbow = Add(in.shoulder, Add(Mul(dir, a * c), Mul(pole, a * std::sqrt(1 - c * c))));
    if (r.gap > 0) r.wrist = Add(in.shoulder, Mul(dir, d));
    P fore = Norm(Sub(r.wrist, r.elbow));
    P in0 = Sub(in.shoulder, r.elbow), thumb0 = Norm(Sub(in0, Mul(fore, Dot(in0, fore))));
    r.back = thumb0;
    r.flex = std::atan2(-Dot(fore, palm), Dot(fore, r.fingers)) * kDeg;
    r.side = Asin(-Dot(fore, r.knuckles));
    P k = Turn(r.knuckles, r.fingers, fore);
    r.twist = std::atan2(Dot(Cross(thumb0, k), fore), Dot(thumb0, k)) * kDeg;
    r.elbowOut = f.elbow;
    r.overFlex = Over(r.flex, kFlexMin, kFlexMax);
    r.overSide = Over(r.side, kSideMin, kSideMax);
    r.overTwist = Over(r.twist, -kTwist, kTwist);
    return r;
  }

  static float Cost(In const& in, Free f) {
    Result r = Pose(in, f);
    auto sq = [](float x) { return x * x; };
    float c = 0.9f * sq((r.flex + 8) / 45) + 1.1f * sq((r.side + 6) / 24) + 0.7f * sq(r.twist / 65) +
              0.6f * sq(f.elbow / 30) + 0.15f * sq((f.lie - 22) / 20);
    c += sq(r.overFlex / 7) + sq(r.overSide / 5) + sq(r.overTwist / 8);
    c += sq(Over(f.lie, kLieMin, kLieMax) / 2);
    c += sq(r.gap / 0.006f);
    return c;
  }
  static Free Local(In const& in, Free at, Free last, bool elbowToo = true) {
    auto cost = [&](Free f) {
      float a = Wrap(f.around - last.around) / 60, e = (f.elbow - last.elbow) / 60;
      return Cost(in, f) + 0.05f * (a * a + e * e);
    };
    float best = cost(at);
    for (float step : {12.0f, 4.0f, 1.3f})
      for (int pass = 0, found = 1; pass < 3 && found; pass++) {
        found = 0;
        for (int v = 0; v < 3; v++)
          for (float s : {step, -step}) {
            if (v == 1 && !elbowToo) continue;
            Free t = at;
            (v == 0 ? t.around : v == 1 ? t.elbow : t.lie) += s;
            t.elbow = std::max(kElbowMin, std::min(kElbowMax, t.elbow));
            float c = cost(t);
            if (c < best) best = c, at = t, found = 1;
          }
      }
    at.around = Wrap(at.around);
    return at;
  }
  static Free Global(In const& in) {
    Free best;
    float bestCost = 1e30f;
    for (int i = 0; i < 18; i++) {
      Free t;
      t.around = -180 + 20.0f * i;
      float c = Cost(in, t);
      if (c < bestCost) bestCost = c, best = t;
    }
    return Local(in, best, best);
  }

  bool seen = false, skip = false;
  P lastBlade, around, hang, toWrist;
  Free want, now;
};
}
