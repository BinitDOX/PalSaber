#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

#include "Utils/Math.hpp"

namespace PalSaber::StickMan {
struct Input {
  M::V3 head{0, 1.6f, 0};
  M::V3 forward{0, 0, 1};
  bool hand[2] = {false, false};
  M::V3 handAt[2];
  float floorY = 0;
  bool hipsKnown = false;
  M::V3 hipsAt;
};
struct Limb {
  M::V3 from, to;
  float radius;
};
struct Dot {
  M::V3 at;
  float radius;
  bool dark;
};
struct Figure {
  std::vector<Limb> limbs;
  std::vector<Dot> dots;
};
constexpr int kLimbs = 12, kDots = 12;

inline M::V3 Bend(M::V3 from, M::V3 to, float a, float b, M::V3 pole) {
  using namespace M;
  V3 d = sub(to, from);
  float l = std::clamp(len(d), std::abs(a - b) + 0.01f, (a + b) * 0.999f);
  V3 dir = norm(d);
  pole = sub(pole, mul(dir, dot(pole, dir)));
  pole = len(pole) > 1e-3f ? norm(pole) : v3(0, 0, 1);
  float c = std::clamp((a * a + l * l - b * b) / (2 * a * l), -1.0f, 1.0f);
  return add(from, add(mul(dir, a * c), mul(pole, a * std::sqrt(1 - c * c))));
}

inline Figure Make(Input const& in) {
  using namespace M;
  Figure f;
  V3 fwd = norm(in.forward), up = v3(0, 1, 0);
  V3 ahead = flat(fwd);
  ahead = len(ahead) > 0.15f ? norm(ahead) : v3(0, 0, 1);
  V3 right = v3(ahead.z, 0, -ahead.x);
  float tall = std::max(0.7f, in.hipsKnown ? (in.hipsAt.y - in.floorY) / 0.574f : in.head.y - in.floorY), k = std::clamp(tall / 1.6f, 0.75f, 1.15f);
  V3 mid = add(in.head, mul(ahead, -0.08f));
  float r = 0.125f * k;
  V3 neck = add(mid, v3(0, -r, 0)), chest = add(neck, v3(0, -0.10f * k, 0));
  V3 hips = add(add(chest, v3(0, -std::min(0.46f * k, 0.36f * tall), 0)), mul(ahead, -0.04f));
  if (in.hipsKnown) {
    hips = in.hipsAt;
    V3 spine = norm(sub(mid, hips));
    neck = sub(mid, mul(spine, r)), chest = sub(neck, mul(spine, 0.10f * k));
  }
  f.limbs.push_back({neck, chest, 0.018f});
  f.limbs.push_back({chest, hips, 0.022f});
  for (int h : {0, 1}) {
    float s = h ? 1.0f : -1.0f;
    V3 sh = add(chest, mul(right, 0.15f * k * s));
    V3 to = in.hand[h] ? in.handAt[h] : add(sh, add(mul(right, 0.12f * s), v3(0, -0.5f * k, 0)));
    float a = 0.28f * k, reach = len(sub(to, sh));
    if (reach > 2 * a) a = reach * 0.501f;
    V3 elbow = Bend(sh, to, a, a, add(mul(up, -1), add(mul(right, 0.5f * s), mul(ahead, -0.3f))));
    f.limbs.push_back({chest, sh, 0.018f}), f.limbs.push_back({sh, elbow, 0.018f}), f.limbs.push_back({elbow, to, 0.018f});
    f.dots.push_back({to, 0.035f, false});
  }
  for (int h : {0, 1}) {
    float s = h ? 1.0f : -1.0f;
    V3 foot = add(flat(hips), mul(right, 0.15f * k * s));
    foot.y = in.floorY + 0.03f;
    float a = std::max(0.36f * k, 0.505f * len(sub(foot, hips)));
    V3 knee = Bend(hips, foot, a, a, add(ahead, mul(right, 0.3f * s)));
    f.limbs.push_back({hips, knee, 0.02f}), f.limbs.push_back({knee, foot, 0.02f});
    f.dots.push_back({foot, 0.04f, false});
  }
  f.dots.push_back({mid, r, false});
  V3 fr = norm(v3(fwd.z, 0, -fwd.x)), fu = v3(fwd.y * fr.z - fwd.z * fr.y, fwd.z * fr.x - fwd.x * fr.z, fwd.x * fr.y - fwd.y * fr.x);
  auto face = [&](float x, float y, float size) {
    V3 d = norm(add(fwd, add(mul(fr, x), mul(fu, y))));
    f.dots.push_back({add(mid, mul(d, r * 0.97f)), size * k, true});
  };
  face(-0.36f, 0.2f, 0.020f), face(0.36f, 0.2f, 0.020f);
  for (float x : {-0.34f, -0.17f, 0.0f, 0.17f, 0.34f}) face(x, -0.44f + 1.2f * x * x, 0.010f);
  return f;
}
}
