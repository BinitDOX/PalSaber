#pragma once
#include <algorithm>

#include "Utils/Rng.hpp"

namespace PalSaber {
class ShowWish {
 public:
  enum class Kind { None, New, Old };
  static constexpr float kEach = 0.10f, kMost = 0.90f, kOldChance = 0.08f, kOldEvery = 600, kRest = 180, kUnanswered = 600;
  static float Chance(int undecided) { return std::min(kMost, kEach * std::max(0, undecided)); }
  struct Rolled {
    float chance = 0;
    Kind came = Kind::None;
  };

  bool Update(float now, bool menu, bool around, int undecided, int old) {
    if (due == Kind::New && undecided == 0) due = Kind::None;
    if (due == Kind::Old && old == 0) due = Kind::None;
    if (!menu) return inMenu = false;
    if (!inMenu) inMenu = true, next = std::max(now + Rng::Range(8, 14), restUntil);
    if (due != Kind::None || now < next || !around) return false;
    return Roll(now, undecided, old), true;
  }
  void Roll(float now, int undecided, int old) {
    next = now + Rng::Range(70, 110);
    last = {Chance(undecided), Kind::None};
    if (Rng::Chance(last.chance)) last.came = Kind::New;
    else if (old > 0 && now - lastOld > kOldEvery && Rng::Chance(kOldChance)) last.came = Kind::Old;
    if (last.came != Kind::None) due = last.came, tries = 0;
  }
  Kind Due(float now) const { return now >= notBefore ? due : Kind::None; }
  Rolled Last() const { return last; }
  void Shown(float now, bool wasOld) {
    due = Kind::None, tries = 0;
    if (wasOld) lastOld = now;
    next = restUntil = now + kRest;
  }
  void Unanswered(float now) { next = restUntil = std::max(restUntil, now + kUnanswered); }
  void Missed(float now) {
    if (due == Kind::None) return;
    notBefore = now + 25;
    if (++tries >= 3) due = Kind::None, tries = 0;
  }

 private:
  Kind due = Kind::None;
  Rolled last;
  bool inMenu = false;
  int tries = 0;
  float next = 0, restUntil = -1e9f, notBefore = -1e9f, lastOld = -1e9f;
};
}
