#pragma once
#include <algorithm>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber {
struct PlayFeet {
  struct Foot {
    M::V3 now{0, 0, 0}, from{0, 0, 0}, to{0, 0, 0};
    float t = -1;
    float time = 0.2f;
  };
  struct In {
    bool leaving = false;
    float beatEvery = 0, beatIn = 0;
    bool hasSoon = false;
    M::V3 soon[2]{};
    bool noNewSteps = false;
  };
  struct Tune {
    float step = 0.08f, settle = 0.035f, settleAfter = 1.2f;
    float overlap = 1;
  };
  Tune tune;
  Foot feet[2];
  M::V3 lastHome{0, 0, 0};
  float sinceStep = 0;
  bool soonStep = false;
  float off = 0;

  void Plant(int i, M::V3 at) { feet[i] = {at, at, at, -1, 0.2f}; }
  bool Home() const { return feet[0].t < 0 && feet[1].t < 0 && off < 0.05f; }

  void Step(M::V3 const home[2], M::V3 right, In const& in, float dt) {
    using namespace M;
    bool leaving = in.leaving;
    auto land = [&](int i, V3 to) {
      float side = i == 0 ? -1.0f : 1.0f, gap = dot(sub(to, feet[1 - i].now), right) * side;
      return gap < 0.11f ? add(to, mul(right, side * (0.11f - gap))) : to;
    };
    V3 vel = dt > 1e-4f ? mul(sub(home[0], lastHome), 1 / dt) : v3(0, 0, 0);
    if (len(vel) > 3) vel = v3(0, 0, 0);
    lastHome = home[0];
    float ahead = 0.2f * smoothstep((len(vel) - 1.5f) / 0.3f);
    for (int i = 0; i < 2; i++) {
      auto& f = feet[i];
      if (f.t < 0) continue;
      f.t += dt / f.time;
      if (f.t >= 1) {
        f.now = f.to, f.t = -1;
        continue;
      }
      V3 aim = soonStep && in.hasSoon ? in.soon[i] : add(home[i], mul(vel, 0.06f + ahead));
      f.to = lerp(f.to, land(i, aim), damp(10, dt) * (1 - f.t));
      float u = f.t * f.t * (3 - 2 * f.t), far = len(sub(f.to, f.from));
      f.now = lerp(f.from, f.to, u);
      f.now.y += std::sin(PI * f.t) * std::min(0.07f, 0.02f + 0.18f * far);
    }
    off = std::max(len(sub(home[0], feet[0].now)), len(sub(home[1], feet[1].now)));
    if (in.noNewSteps) return;
    if ((feet[0].t >= 0 && feet[0].t < tune.overlap) || (feet[1].t >= 0 && feet[1].t < tune.overlap)) return;
    int busy = feet[0].t >= 0 ? 0 : feet[1].t >= 0 ? 1 : -1;
    V3 want[2] = {in.hasSoon ? in.soon[0] : home[0], in.hasSoon ? in.soon[1] : home[1]};
    float e0 = std::max(len(sub(home[0], feet[0].now)), len(sub(want[0], feet[0].now)));
    float e1 = std::max(len(sub(home[1], feet[1].now)), len(sub(want[1], feet[1].now)));
    int i = e1 > e0 ? 1 : 0;
    if (std::abs(e1 - e0) < 0.04f) i = dot(add(sub(home[0], feet[0].now), sub(home[1], feet[1].now)), right) > 0 ? 1 : 0;
    if (busy >= 0) i = 1 - busy;
    float e = i ? e1 : e0;
    if (busy < 0) e = std::max(e0, e1);
    sinceStep += dt;
    if (e < (leaving || sinceStep > tune.settleAfter ? tune.settle : tune.step)) return;
    float takes = std::clamp(0.17f + 0.25f * e, 0.18f, 0.28f);
    if (in.beatEvery > 0.15f && !leaving && e < 0.17f) {
      float lands = std::fmod(in.beatIn - takes + 4 * in.beatEvery, in.beatEvery);
      if (lands > dt * 1.5f && lands < in.beatEvery - dt) return;
    }
    sinceStep = 0;
    auto& f = feet[i];
    f.from = f.now, f.to = land(i, in.hasSoon ? want[i] : add(home[i], mul(vel, 0.1f + ahead))), f.t = 0;
    f.to.y = home[i].y;
    soonStep = in.hasSoon;
    f.time = takes;
  }
};
}
