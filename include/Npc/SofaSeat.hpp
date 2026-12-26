#pragma once
#include <cmath>
#include <string>

#include "Utils/Math.hpp"

namespace PalSaber::SofaSeat {
void Install();
bool Active();
bool Busy();
void Restore(char const* why);

constexpr float kSeatX = -0.42f, kSeatZ = -0.22f;

struct Pose2 {
  float x = 0, z = 0, yaw = 0;
};
inline void Turn(float yawDeg, float x, float z, float& ox, float& oz) {
  float c = std::cos(yawDeg * M::DEG), s = std::sin(yawDeg * M::DEG);
  ox = x * c + z * s, oz = -x * s + z * c;
}
inline Pose2 MoveRig(Pose2 rig, float hx, float hz, float yawHead, float tx, float tz, float tyaw) {
  float d = tyaw - yawHead, x, z;
  Turn(d, rig.x - hx, rig.z - hz, x, z);
  return {tx + x, tz + z, rig.yaw + d};
}
inline M::V3 FromSofa(M::V3 sofa, float syaw, float lx, float ly, float lz) {
  float x, z;
  Turn(syaw, lx, lz, x, z);
  return M::v3(sofa.x + x, sofa.y + ly, sofa.z + z);
}
inline float RayBox(M::V3 o, M::V3 d, M::V3 c, M::V3 h) {
  float tmin = 0, tmax = 1e9f;
  float oo[3] = {o.x - c.x, o.y - c.y, o.z - c.z}, dd[3] = {d.x, d.y, d.z}, hh[3] = {h.x, h.y, h.z};
  for (int i = 0; i < 3; i++) {
    if (std::fabs(dd[i]) < 1e-6f) {
      if (std::fabs(oo[i]) > hh[i]) return -1;
      continue;
    }
    float a = (-hh[i] - oo[i]) / dd[i], b = (hh[i] - oo[i]) / dd[i];
    if (a > b) std::swap(a, b);
    tmin = std::max(tmin, a), tmax = std::min(tmax, b);
    if (tmin > tmax) return -1;
  }
  return tmin;
}
inline float RaySofa(M::V3 o, M::V3 d, M::V3 sofa, float syaw) {
  float x, z, dx, dz;
  Turn(-syaw, o.x - sofa.x, o.z - sofa.z, x, z);
  Turn(-syaw, d.x, d.z, dx, dz);
  M::V3 lo = M::v3(x, o.y - sofa.y, z), ld = M::v3(dx, d.y, dz);
  struct Box {
    M::V3 c, h;
  } boxes[] = {{M::v3(0, 0.2375f, -0.165f), M::v3(0.90f, 0.2375f, 0.405f)},
               {M::v3(0, 0.48f, -0.47f), M::v3(0.90f, 0.38f, 0.10f)},
               {M::v3(-0.83f, 0.315f, -0.16f), M::v3(0.085f, 0.315f, 0.41f)},
               {M::v3(0.83f, 0.315f, -0.16f), M::v3(0.085f, 0.315f, 0.41f)}};
  float best = -1;
  for (auto& b : boxes) {
    float t = RayBox(lo, ld, b.c, b.h);
    if (t >= 0 && (best < 0 || t < best)) best = t;
  }
  return best;
}
inline float RayBase(M::V3 o, M::V3 d, M::V3 base, float floorY, float radius) {
  if (d.y > -0.05f) return -1;
  float t = (floorY - o.y) / d.y;
  float x = o.x + d.x * t - base.x, z = o.z + d.z * t - base.z;
  return t > 0 && x * x + z * z <= radius * radius ? t : -1;
}
}
