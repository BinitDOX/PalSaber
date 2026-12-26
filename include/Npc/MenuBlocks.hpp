#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "Npc/SeatSpace.hpp"

namespace PalSaber::MenuBlocks {
using M::V3;

constexpr float kSofaGap = 0.05f, kChairGap = 0.05f, kWallGap = 0.05f;

struct Block {
  std::array<V3, 8> corner;
  std::array<V3, 3> side;
};
inline Block Box(V3 mid, V3 x, V3 y, V3 z) {
  Block b;
  for (int i = 0; i < 8; i++)
    b.corner[i] = M::flat(M::add(M::add(mid, M::mul(x, i & 1 ? 1 : -1)), M::add(M::mul(y, i & 2 ? 1 : -1), M::mul(z, i & 4 ? 1 : -1))));
  b.side = {M::flat(x), M::flat(y), M::flat(z)};
  return b;
}
inline Block Upright(float x, float z, float yaw, float half) {
  float c = std::cos(yaw * M::DEG) * half, s = std::sin(yaw * M::DEG) * half;
  return Box(M::v3(x, half, z), M::v3(c, 0, -s), M::v3(0, half, 0), M::v3(s, 0, c));
}
inline float Gap(SeatSpace::Seat const& s, Block const& b) {
  float c = std::cos(s.yaw * M::DEG), n = std::sin(s.yaw * M::DEG);
  std::array<V3, 4> seat{SeatSpace::World(s, -s.side, -s.back, 0), SeatSpace::World(s, s.side, -s.back, 0), SeatSpace::World(s, -s.side, s.front, 0),
                         SeatSpace::World(s, s.side, s.front, 0)};
  float gap = -99;
  auto along = [&](V3 d) {
    if (M::len(d) < 1e-3f) return;
    d = M::norm(d);
    float a0 = 1e9f, a1 = -1e9f, b0 = 1e9f, b1 = -1e9f;
    if (s.round) a0 = M::dot(M::flat(s.pos), d) - s.side, a1 = a0 + 2 * s.side;
    else
      for (auto& p : seat) a0 = std::min(a0, M::dot(M::flat(p), d)), a1 = std::max(a1, M::dot(M::flat(p), d));
    for (auto& p : b.corner) b0 = std::min(b0, M::dot(p, d)), b1 = std::max(b1, M::dot(p, d));
    gap = std::max(gap, std::max(a0 - b1, b0 - a1));
  };
  along(M::v3(c, 0, -n)), along(M::v3(n, 0, c));
  for (auto& d : b.side) along(d), along(M::v3(d.z, 0, -d.x));
  return gap;
}
inline float Gap(SeatSpace::Seat const& s, std::vector<Block> const& blocks) {
  float g = 99;
  for (auto& b : blocks) g = std::min(g, Gap(s, b));
  return g;
}
inline std::vector<Block> Measured() {
  return {Upright(1.36f, -2.05f, -24, 0.235f), Upright(0.70f, -1.78f, -26, 0.235f), Upright(0.20f, -2.70f, -45, 0.235f),
          Upright(-0.30f, -2.45f, 0, 0.235f), Upright(0.05f, -1.80f, 0, 0.235f),
          Box(M::v3(1.10f, 0.6f, -2.85f), M::v3(0.40f, 0, 0), M::v3(0, 0.3f, 0), M::v3(0, 0, 0.75f))};
}

inline SeatSpace::Seat Board(V3 pos, float yaw) { return {pos, yaw, 0.30f, 0.06f, 0.06f}; }

std::vector<Block> const& Now();
}
