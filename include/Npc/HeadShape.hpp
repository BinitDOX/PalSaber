#pragma once
#include <algorithm>
#include <cmath>
#include <string>

#include "Core/Characters.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::HeadShape {
using namespace M;
#include "Npc/HeadShapeData.inc"

constexpr float kStep = 0.025f, kLoX = -0.225f, kLoY = -0.10f, kLoZ = -0.225f;
constexpr int kNx = 19, kNy = 21, kNz = 19;
static_assert(sizeof(kMiku) == kNx * kNy * kNz + 1 && sizeof(kKirito) == sizeof(kMiku) && sizeof(kMikuHat) == sizeof(kMiku) &&
              sizeof(kKiritoHat) == sizeof(kMiku));

struct Shape {
  char const* grid = nullptr;
  float scale = 1;
};
inline Shape Of(std::string const& model, bool hat) {
  std::string_view head = Characters::For(model).head;
  if (head == "miku") return {hat ? kMikuHat : kMiku, 100.0f};
  if (head == "kirito") return {hat ? kKiritoHat : kKirito, 0.96f};
  return {};
}

inline float Ellipsoid(V3 p, V3 r) {
  V3 a = v3(p.x / r.x, p.y / r.y, p.z / r.z), b = v3(a.x / r.x, a.y / r.y, a.z / r.z);
  float k = len(a), l = len(b);
  return l > 1e-4f ? k * (k - 1) / l : -std::min({r.x, r.y, r.z});
}
inline float Estimate(V3 p, float top, bool hat) {
  V3 q = mul(p, 1 / top);
  float d = Ellipsoid(sub(q, v3(0, 0.447f, 0.013f)), v3(0.567f, 0.542f, 0.529f));
  if (hat) d = std::min(d, Ellipsoid(sub(q, v3(0, 0.771f, 0.013f)), v3(0.63f, 0.715f, 0.529f)));
  return d * top;
}

inline float Distance(char const* grid, V3 p) {
  V3 in = v3(std::clamp(p.x, kLoX, kLoX + kStep * (kNx - 1)), std::clamp(p.y, kLoY, kLoY + kStep * (kNy - 1)),
             std::clamp(p.z, kLoZ, kLoZ + kStep * (kNz - 1)));
  float fx = (in.x - kLoX) / kStep, fy = (in.y - kLoY) / kStep, fz = (in.z - kLoZ) / kStep;
  int x = std::clamp((int)fx, 0, kNx - 2), y = std::clamp((int)fy, 0, kNy - 2), z = std::clamp((int)fz, 0, kNz - 2);
  fx -= x, fy -= y, fz -= z;
  auto at = [&](int i, int j, int k) {
    int c = grid[((y + j) * kNz + z + k) * kNx + x + i];
    return (c - 35 - (c > 92)) * 0.002f - 0.04f;
  };
  auto mix = [](float a, float b, float t) { return a + (b - a) * t; };
  auto row = [&](int j, int k) { return mix(at(0, j, k), at(1, j, k), fx); };
  return mix(mix(row(0, 0), row(0, 1), fz), mix(row(1, 0), row(1, 1), fz), fy) + len(sub(p, in));
}

constexpr float kStickBack = -0.025f, kStickFront = 0.065f, kStickRadius = 0.025f;
constexpr float kTouch = 0.025f;
constexpr float kLeft = 0.06f;
constexpr float kPat = 0.04f;
}
