#pragma once
#include <algorithm>
#include <cmath>
#include <deque>

#include "Utils/Math.hpp"

namespace PalSaber {
struct SwingEcho {
  float delay = 0.3f;
  float scale = 0.75f;
  float ease = 14;

  void Clear() {
    seen.clear();
    has = false;
    glitches = 0;
  }
  void Push(float t, M::V3 offset) {
    if (!seen.empty() && M::len(M::sub(offset, seen.back().p)) > std::max(0.35f, 25 * (t - seen.back().t)) && glitches < 8) {
      ++glitches;
      offset = seen.back().p;
    } else {
      glitches = 0;
    }
    seen.push_back({t, offset});
    while (seen.size() > 2 && seen[1].t < t - delay - 0.5f) seen.pop_front();
  }
  bool Ready(float t) const { return !seen.empty() && seen.front().t <= t - delay; }
  bool At(float t, float dt, M::V3& out) {
    M::V3 then;
    if (!Ready(t) || !Sample(t - delay, then)) return false;
    M::V3 want = Mimic(then);
    if (!has) now = want, has = true;
    float k = 1 - std::exp(-ease * std::max(0.0f, dt));
    now = M::add(now, M::mul(M::sub(want, now), k));
    out = now;
    return true;
  }
  M::V3 Mimic(M::V3 yours) const {
    float x = std::clamp(scale * yours.x, -0.42f, 0.42f);
    float y = std::clamp(scale * (yours.y + 0.25f) - 0.05f, -0.45f, 0.35f);
    float z = std::clamp(0.18f + scale * (yours.z - 0.25f), 0.12f, 0.45f);
    return M::v3(x, y, z);
  }

 private:
  struct Sample_ {
    float t;
    M::V3 p;
  };
  std::deque<Sample_> seen;
  M::V3 now{0, 0, 0};
  bool has = false;
  int glitches = 0;
  bool Sample(float t, M::V3& out) const {
    if (seen.empty() || t < seen.front().t) return false;
    for (size_t i = 1; i < seen.size(); i++)
      if (seen[i].t >= t) {
        auto const &a = seen[i - 1], &b = seen[i];
        float u = b.t > a.t ? (t - a.t) / (b.t - a.t) : 1;
        out = M::add(a.p, M::mul(M::sub(b.p, a.p), u));
        return true;
      }
    out = seen.back().p;
    return true;
  }
};
}
