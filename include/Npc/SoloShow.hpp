#pragma once
#include <algorithm>

#include "Brain/Intention.hpp"

namespace PalSaber::SoloShow {
constexpr float kCentreClear = 0.6f;
constexpr float kWaitSide = 0.85f;
constexpr float kAhead = 0.9f;
inline bool CentreClear(M::V3 yourHead) { return yourHead.x * yourHead.x + yourHead.z * yourHead.z >= kCentreClear * kCentreClear; }
inline M::V3 Spot(M::V3 = {}) { return {0, 0, 0}; }
inline M::V3 WaitSpot(M::V3 yourHead) {
  float side = yourHead.x > 0 ? -1.0f : 1.0f;
  return {yourHead.x + side * kWaitSide, 0, yourHead.z + 0.1f};
}

bool Hers();
bool Performing();
void Update(Actor& actor, float realDt);
void PlacedBeside(bool beside);
void BothHeldOut(Actor& actor);

}
