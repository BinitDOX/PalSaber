#pragma once
#include "Brain/HumShare.hpp"

namespace PalSaber::Remind {
inline double& GreetedAt() {
  static double at = -1e9;
  return at;
}
inline void Greeted() { GreetedAt() = HumShare::Clock(); }
inline double SinceGreeted() { return HumShare::Clock() - GreetedAt(); }
struct Said {
  int count = 0;
  double at = -1e9;
};
inline Said& Remarks() {
  static Said s;
  return s;
}
}
