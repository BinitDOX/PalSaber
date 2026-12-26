#pragma once
#include "Utils/Math.hpp"

namespace PalSaber::SaberPlayDriver {
struct BodyNow {
  int frame = -1;
  float weight = 0;
  M::V3 shift{0, 0, 0};
  M::V3 lean{0, 0, 0};
  float twist = 0;
  struct Palm {
    bool playing = false;
    M::V3 soon{0, 0, 0};
    float reach = 0;
    float noteIn = 1e6f;
  } palm[2];
  static constexpr float kSoon = 0.4f;
};
BodyNow const& CurrentBody();
}
