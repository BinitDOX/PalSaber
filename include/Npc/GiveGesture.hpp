#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber {
struct GiveGesture {
  static constexpr float kNotice = 1.0f, kRegister = 2.2f;
  static constexpr float kReach = 0.36f, kReachKeep = 0.28f;
  static constexpr float kStretch = 0.85f, kStretchKeep = 0.76f;
  static constexpr float kFace = 0.30f, kMouth = 0.03f;
  static constexpr float kAway = 0.42f;
  static constexpr float kAfterTouch = 3.0f;
  static constexpr float kReachLoose = 0.30f, kReachLooseKeep = 0.22f, kFromHeadLoose = 0.38f;
  static constexpr float kStandingLeast = 1.28f;
  static float ArmFor(float eyes) { return eyes >= kStandingLeast ? std::clamp(0.397f * eyes, 0.54f, 0.72f) : 0.61f; }
  static constexpr float kStill = 0.30f, kStillKeep = 0.45f;
  static constexpr float kLook = 35;
  static constexpr float kLookGrace = 0.6f;
  static constexpr float kNear = 0.5f, kFar = 2.8f;
  static constexpr float kFarOff = 6, kLookRight = 15, kRegisterOff = 2.5f;
  enum class Kind { None, One, Both };
  struct Event {
    Kind kind = Kind::None;
    int hand = -1;
  };

  float held[2] = {0, 0}, both = 0, speed[2] = {0, 0}, lookedAway = 99;
  M::V3 last[2] = {};
  bool seen[2] = {false, false}, fired[2] = {false, false}, firedBoth = false;
  float need = kRegister;
  float far = kFar, lookIn = kLook;
  float arm = 0.61f;
  bool loose = false;
  float quiet = 0;
  float reach[2] = {0, 0}, ahead[2] = {0, 0}, toHer[2] = {9, 9};
  bool lingers[2] = {false, false};
  void Touched() { quiet = kAfterTouch, lingers[0] = lingers[1] = true; }
  static bool AtFace(M::V3 hand, M::V3 her) { return M::len(M::sub(hand, her)) < kFace && hand.y > her.y - kMouth; }
  bool wait = false;

  void Reset() { *this = GiveGesture{}; }
  float Progress(Kind& kind, int& hand) const {
    kind = Kind::None, hand = -1;
    float best = 0;
    if (both > best) best = both, kind = Kind::Both;
    for (int i : {0, 1})
      if (held[i] > best) best = held[i], kind = Kind::One, hand = i;
    return std::clamp((best - (need - kRegister)) / kRegister, 0.0f, 1.0f);
  }
  float Held() const { return std::max({both, held[0], held[1]}); }

  Event Feed(M::V3 head, M::V3 headFwd, M::V3 const hand[2], bool const ok[2], M::V3 her, float dt) {
    using namespace M;
    Event e;
    if (dt <= 0) return e;
    V3 to = flat(sub(her, head));
    float dist = len(to);
    bool inReach = dist > kNear && dist < far;
    to = dist > 0.01f ? mul(to, 1 / dist) : v3(0, 0, 1);
    V3 look = sub(her, head);
    bool looking = len(headFwd) > 0.1f && len(look) > 0.1f && angleDeg(headFwd, look) < lookIn;
    lookedAway = looking ? 0 : lookedAway + dt;
    bool mutualOk = lookedAway < kLookGrace;
    bool out[2] = {false, false};
    quiet = std::max(0.0f, quiet - dt);
    for (int i : {0, 1}) {
      if (!ok[i]) {
        seen[i] = false, held[i] = 0, fired[i] = false;
        continue;
      }
      float v = seen[i] ? len(sub(hand[i], last[i])) / dt : 0;
      speed[i] = seen[i] ? speed[i] + (v - speed[i]) * std::min(1.0f, dt * 12) : 0;
      last[i] = hand[i], seen[i] = true;
      V3 d = sub(hand[i], head);
      bool keep = held[i] > 0 || both > 0;
      V3 right = v3(to.z, 0, -to.x), shoulder = add(mul(right, i == 1 ? 0.17f : -0.17f), add(mul(to, -0.08f), v3(0, -0.19f, 0)));
      reach[i] = len(sub(d, shoulder)), ahead[i] = dot(flat(d), to), toHer[i] = len(sub(hand[i], her));
      if (toHer[i] > kAway || d.y < -0.6f) lingers[i] = false;
      bool face = AtFace(hand[i], her);
      if (face) quiet = kAfterTouch, lingers[i] = true;
      bool stretched = loose ? ahead[i] > (keep ? kReachLooseKeep : kReachLoose) && len(d) > kFromHeadLoose
                             : ahead[i] > (keep ? kReachKeep : kReach) && reach[i] > arm * (keep ? kStretchKeep : kStretch) && !face && quiet <= 0 && !lingers[i];
      out[i] = inReach && mutualOk && stretched && d.y < -0.08f && d.y > -0.75f && speed[i] < (keep ? kStillKeep : kStill);
    }
    float apart = ok[0] && ok[1] ? len(sub(hand[0], hand[1])) : 0;
    bool bothOut = out[0] && out[1] && apart > 0.06f && apart < 0.8f;
    both = bothOut ? both + dt : 0;
    if (!bothOut) firedBoth = false;
    for (int i : {0, 1}) {
      bool alone = out[i] && !out[1 - i];
      held[i] = alone ? held[i] + dt : 0;
      if (!out[i]) fired[i] = false;
    }
    if (both >= need && !wait && !firedBoth) {
      firedBoth = true, fired[0] = fired[1] = true;
      e.kind = Kind::Both;
      return e;
    }
    for (int i : {0, 1})
      if (held[i] >= need && !wait && !fired[i]) {
        fired[i] = true;
        e.kind = Kind::One, e.hand = i;
        return e;
      }
    return e;
  }

 private:
  static float angleDeg(M::V3 a, M::V3 b) {
    float la = M::len(a), lb = M::len(b);
    if (la < 1e-4f || lb < 1e-4f) return 180;
    return std::acos(std::clamp(M::dot(a, b) / (la * lb), -1.0f, 1.0f)) * M::RAD;
  }
};
}
