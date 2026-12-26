#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber {
struct FootLock {
  struct Tune {
    float downAbove = 0.025f;
    float slowBelow = 0.8f;
    float holdMost = 0.15f;
    float out = 0.12f;
  };
  Tune tune;
  struct Foot {
    bool down = false, seen = false;
    float w = 0, low = 1e9f;
    M::V3 offset{0, 0, 0}, last{0, 0, 0};
  };
  Foot feet[2];

  void Reset() { feet[0] = feet[1] = {}; }
  void Step(M::V3 const anim[2], float groundY, float dt, M::V3 out[2]) {
    using namespace M;
    for (int i = 0; i < 2; i++) {
      auto& f = feet[i];
      V3 a = anim[i];
      if (dt > 0) {
        float h = a.y - groundY;
        f.low = std::min(f.low + 0.01f * dt, h);
        V3 moved = sub(a, f.last);
        moved.y = 0;
        float speed = f.seen ? len(moved) / dt : 0;
        f.seen = true, f.last = a;
        bool down = h < f.low + tune.downAbove && speed < tune.slowBelow;
        if (down && !f.down) f.offset = mul(f.offset, f.w), f.w = 1;
        else if (!down) f.w = std::max(0.0f, f.w - dt / tune.out);
        if (down) {
          if (f.down) f.offset = sub(f.offset, moved);
          float l = len(f.offset);
          if (l > tune.holdMost) f.offset = mul(f.offset, tune.holdMost / l);
        }
        f.down = down;
      }
      out[i] = add(a, mul(f.offset, f.w));
    }
  }
};
}
