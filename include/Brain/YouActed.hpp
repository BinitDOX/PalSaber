#pragma once
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber {
struct YouActed {
  static constexpr float kMove = 0.04f;
  static constexpr float kTurnDeg = 5.0f;

  struct Pose {
    bool have = false;
    M::V3 pos{0, 0, 0}, fwd{0, 0, 1};
  };

  void Start(Pose const& l, Pose const& r) { ref[0] = l, ref[1] = r; }

  char const* Moved(Pose const& l, Pose const& r) const {
    Pose const* now[2] = {&l, &r};
    for (int i = 0; i < 2; i++) {
      if (now[i]->have != ref[i].have) return i ? "right controller woke/slept" : "left controller woke/slept";
      if (!now[i]->have) continue;
      if (M::len(M::sub(now[i]->pos, ref[i].pos)) > kMove) return i ? "right controller moved" : "left controller moved";
      float a = M::len(now[i]->fwd), b = M::len(ref[i].fwd);
      if (a < 1e-4f || b < 1e-4f) continue;
      float c = std::clamp(M::dot(now[i]->fwd, ref[i].fwd) / (a * b), -1.0f, 1.0f);
      if (std::acos(c) * 57.29578f > kTurnDeg) return i ? "right pointer turned" : "left pointer turned";
    }
    return nullptr;
  }

 private:
  Pose ref[2];
};
}
