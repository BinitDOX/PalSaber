#pragma once
#include <algorithm>

namespace PalSaber {
class TenCounter {
 public:
  static constexpr float kTogether = 0.3f;
  enum class Kind { None, Five, Ten };

  void Reset() { *this = TenCounter{}; }
  bool Slapped(int palm) const { return hand[palm] >= 0; }
  bool Used(int playerHand) const { return hand[0] == playerHand || hand[1] == playerHand; }
  bool Slap(int palm, int playerHand, float strength) {
    if (Slapped(palm) || Used(playerHand)) return false;
    hand[palm] = playerHand;
    sum += strength, most = std::max(most, strength);
    return true;
  }
  Kind Decide(bool other, float dt) {
    if (!Slapped(0) && !Slapped(1)) return Kind::None;
    if (Slapped(0) && Slapped(1)) return Kind::Ten;
    if (!other) return Kind::Five;
    since += dt;
    return since >= kTogether ? Kind::Five : Kind::None;
  }
  float Strength() const { return Slapped(0) && Slapped(1) ? std::min(1.0f, 0.3f + 0.5f * sum) : most; }

 private:
  int hand[2] = {-1, -1};
  float since = 0, sum = 0, most = 0;
};
}
