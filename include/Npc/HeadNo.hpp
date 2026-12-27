#pragma once
#include "Npc/NodShake.hpp"

namespace PalSaber {
class HeadNo {
 public:
  void Reset() { *this = HeadNo{}; }
  bool Said(M::V3 head, M::V3 forward, M::V3 her, float dt) {
    asking += std::max(0.0f, dt);
    if (asking < kFrom) return false;
    return shake.Update(forward, M::sub(her, head), dt) == NodShake::Answer::No;
  }

 private:
  static constexpr float kFrom = 0.6f;
  float asking = 0;
  NodShake shake;
};
}
