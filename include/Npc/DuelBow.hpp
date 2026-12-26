#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Utils/Math.hpp"

namespace PalSaber {
struct DuelBow {
  static constexpr float kDeepDrop = 0.28f, kAnswerDrop = 0.16f, kSeatedDrop = 0.17f;
  static constexpr float kDeepPitch = 67, kAnswerPitch = 42, kSeatedPitch = 60;
  static constexpr float kHoldDeep = 0.5f, kHoldAnswer = 0.3f, kUpWithin = 6.0f, kFacing = 60, kFeet = 50;
  static constexpr float kSameHeight = 0.15f, kLowest = 0.95f, kLayFor = 3.0f;
  static constexpr float kBack = -0.15f;
  float tallest = 0;
  M::V3 base{0, 0, 0};
  M::V3 baseFwd{0, 0, 1};
  bool haveBase = false, seated = false;
  float faced = 99;
  float layAgo = 99;
  float startY = 0;
  bool answering = false;
  bool bending = false, done = false, facedBefore = false;
  float held = 0, since = 0, open = 0, uprightFor = 0, outFor = 0;
  float drop = 0, reach = 0, pitch = 0;
  float deepDrop = 0, deepReach = 0, deepPitch = 0, longest = 0, below = 0;
  float handsUnder = 0;
  float feetOff = 180;
  bool sawFeet = false;
  char const* why = nullptr;
  char const* miss = nullptr;

  void Reset() { *this = DuelBow{}; }
  void Answering(bool on) { answering = on; }
  float Eyes() const { return tallest < 1.28f ? 1.6f : tallest; }
  float NeedDrop() const { return Eyes() * (seated ? kSeatedDrop : answering ? kAnswerDrop : kDeepDrop); }
  float NeedPitch() const { return seated ? kSeatedPitch : answering ? kAnswerPitch : kDeepPitch; }
  float Hold() const { return answering || seated ? kHoldAnswer : kHoldDeep; }
  void Describe(char* out, int n) const {
    std::snprintf(out, n, "%.2f m lower, %.2f m forward, head %.0f deg down, %.1f s below line (held %.1f s), hands %.2f m %s the upright head, companion feet %.0f deg off the gaze, %s (eyes %.2f m); needs %.2f m and %.0f deg%s",
                  deepDrop, deepReach, deepPitch, below, longest, std::fabs(handsUnder), handsUnder >= 0 ? "under" : "above", feetOff,
                  seated ? "seated" : "standing", Eyes(), NeedDrop(), NeedPitch(), answering ? " (as an answer)" : "");
  }

  bool Feed(M::V3 head, M::V3 forward, M::V3 left, M::V3 right, float floorY, M::V3 her, float dt) {
    using namespace M;
    miss = nullptr;
    float h = head.y - floorY;
    tallest = tallest <= 0 ? h : (h > tallest ? h : tallest + (h - tallest) * std::min(1.0f, dt * 0.005f));
    V3 f = len(forward) > 0.01f ? norm(forward) : v3(0, 0, 1);
    pitch = std::asin(std::clamp(-f.y, -1.0f, 1.0f)) * RAD;
    V3 to = sub(her, head), ff = flat(f), ft = flat(to);
    bool facing = len(ff) > 0.2f && len(ft) > 0.1f && std::acos(std::clamp(dot(norm(ff), norm(ft)), -1.0f, 1.0f)) * RAD < kFacing && pitch < 25;
    faced = facing ? 0 : faced + dt;
    layAgo = pitch < -35 || h < 0.6f ? 0 : layAgo + dt;
    if (!haveBase) base = head, haveBase = true, baseFwd = len(ff) > 0.2f ? norm(ff) : v3(0, 0, 1);
    uprightFor = pitch < 15 ? uprightFor + dt : 0;
    if (pitch < 15) {
      float k = std::min(1.0f, dt * 2.0f);
      base = add(base, mul(sub(head, base), k));
      if (len(ff) > 0.2f) {
        V3 b = add(baseFwd, mul(sub(norm(ff), baseFwd), k));
        if (len(b) > 0.1f) baseFwd = norm(b);
      }
    }
    seated = base.y - floorY < std::max(1.3f, 0.78f * tallest);
    drop = base.y - head.y;
    reach = dot(flat(sub(head, base)), baseFwd);

    float lowHand = std::min(left.y, right.y) - floorY, highHand = std::max(left.y, right.y) - floorY;
    bool oneHandDown = lowHand < 0.12f && highHand - lowHand > 0.35f;
    float under = base.y - floorY - highHand;
    bool handsUp = under < -0.05f;
    float needDrop = NeedDrop(), needPitch = NeedPitch(), hold = Hold();
    bool deepNow = drop >= needDrop && pitch >= needPitch;

    V3 toFeet = sub(v3(her.x, floorY + 0.05f, her.z), head);
    float feet = len(toFeet) > 0.1f ? std::acos(std::clamp(dot(f, norm(toFeet)), -1.0f, 1.0f)) * RAD : 180;

    if (!bending && ((pitch > 30 && drop > 0.08f) || drop > 0.2f)) {
      bending = true, done = false, held = since = open = below = outFor = 0, why = nullptr, sawFeet = false;
      deepDrop = deepReach = deepPitch = longest = handsUnder = 0, feetOff = 180;
      facedBefore = faced <= 1.5f, startY = base.y;
      if (base.y - floorY < kLowest) why = "start too low for a bow";
      else if (seated && !answering) why = "seated: valid only as an answer, not as a challenge";
      else if (layAgo < kLayFor) why = "just after lying or leaning back";
    }
    if (!bending) return false;
    if (drop > deepDrop) deepDrop = drop, deepReach = reach, handsUnder = under, feetOff = feet;
    deepPitch = std::max(deepPitch, pitch);
    if (deepNow && feet < kFeet) sawFeet = true;
    if (deepNow) below += dt;
    if (!done) {
      if (!why && oneHandDown) why = "one hand at the floor";
      if (!why && handsUp && drop > 0.2f) why = "hands above the upright head";
      if (!why && reach < kBack && drop > 0.2f && pitch < needPitch) why = "leaning back";
      outFor = deepNow ? 0 : outFor + dt;
      if (deepNow && !why && (facedBefore || sawFeet)) held += dt, longest = std::max(longest, held);
      else if (outFor > 0.15f || why) held = 0;
      if (held >= hold) done = true;
    } else if ((since += dt) > kUpWithin && !why) why = "not back up within 6 s";
    open += dt;
    if (open > 15 && !done) return bending = false, false;
    if ((pitch < 15 && std::fabs(head.y - startY) < 0.12f) || head.y > startY + kSameHeight || (uprightFor > 1.0f && !done)) {
      bending = false;
      if (done && !why && std::fabs(head.y - startY) <= kSameHeight) return true;
      if (done && !why) why = head.y > startY ? "ended higher than it started" : "ended lower than it started";
      if (deepDrop > 0.2f || deepPitch > 30) {
        if (!why)
          why = !facedBefore && !sawFeet && deepDrop >= needDrop && deepPitch >= needPitch ? "not towards companion: not facing before, feet not in view"
                : deepDrop >= needDrop * 0.6f && deepPitch < 25 ? "lowered with the head level"
                : deepDrop < needDrop                         ? "not deep enough"
                : deepPitch < needPitch                       ? "head not down enough"
                                                              : "not held long enough";
        miss = why;
      }
    }
    return false;
  }
};
}
