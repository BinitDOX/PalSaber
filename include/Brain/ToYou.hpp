#pragma once
#include <cmath>

#include "Brain/Intention.hpp"
#include "logging.hpp"

namespace PalSaber::ToYou {
constexpr float kFrom = 2.4f, kTo = 1.2f;
inline bool Off(Actor const& a) { return !a.FacesPlayer() || M::len(M::flat(M::sub(a.Position(), a.PlayerHead()))) > kFrom; }
inline void Turn(Actor& a) {
  M::V3 to = M::flat(M::sub(a.PlayerHead(), a.Position()));
  a.WalkStraightTo(M::add(M::flat(a.Position()), M::mul(M::norm(to), 0.1f)), std::atan2(to.x, to.z) * M::RAD, 0.6f);
}
inline void Come(Actor& a) {
  M::V3 you = M::flat(a.PlayerHead()), d = M::sub(M::flat(a.Position()), you);
  if (M::len(d) < kFrom) return Turn(a);
  M::V3 spot = M::add(you, M::mul(M::norm(d), kTo));
  a.WalkTo(M::v3(spot.x, a.Position().y, spot.z), std::atan2(-d.x, -d.z) * M::RAD);
}
}
