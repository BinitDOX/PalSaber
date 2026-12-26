#pragma once
#include "Utils/Math.hpp"

namespace PalSaber::BodyFollow {
struct Arms {
  M::V3 sum{0, 0, 0};
  float w = 0, most = 0;
  void Add(M::V3 hand, float weight);
  void Body(M::V3& shift, M::V3& lean, float& crouch) const;
  void Apply(float yawDeg) const;
};
}
