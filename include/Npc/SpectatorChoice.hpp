#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace PalSaber::SpectatorChoice {
struct Panel {
  float left = 0, right = 0, low = 0, high = 0;
};
struct Box {
  float x = 0, y = 0, z = 0, hx = 0, hy = 0, hz = 0;
};
struct Choice {
  float x = 0, z = 0, angle = 0, distance = 0;
  float cost = 1e9f;
  float covers = 0;
  bool blocked = false;
};

constexpr float kClearX = 1.75f, kClearXWide = 2.2f;
constexpr float kFromCentre = 2.1f;
constexpr float kHalfWidth = 0.42f;
constexpr float kNearest = 33.0f;
constexpr float kRad = 57.29578f;

inline Choice Judge(float headX, float headY, float headZ, float x, float z, bool wide, std::vector<Panel> const& panels,
                    std::vector<Box> const& boxes) {
  Choice c;
  c.x = x, c.z = z;
  float dx = x - headX, dz = z - headZ;
  c.distance = std::hypot(dx, dz);
  c.angle = std::atan2(dx, dz) * kRad;
  float off = std::abs(c.angle), most = wide ? 46.0f : 40.0f;
  c.cost = std::max(0.0f, off - most) + 10 * std::max(0.0f, c.distance - (wide ? 3.6f : 3.4f)) + 2 * std::max(0.0f, kNearest - off);
  c.cost += 0.2f * std::max(0.0f, off - kNearest);
  float half = std::atan2(kHalfWidth, c.distance) * kRad;
  for (auto& p : panels) {
    if (p.low > std::atan2(2.0f - headY, c.distance) * kRad || p.high < std::atan2(-headY, c.distance) * kRad) continue;
    c.covers = std::max(c.covers, std::min(p.right, c.angle + half) - std::max(p.left, c.angle - half));
  }
  c.cost += 2 * c.covers;
  for (auto& b : boxes) {
    for (int i = 4; i <= 10 && !c.blocked; i++) {
      float t = i / 10.0f, r = i == 10 ? 0.25f : 0.05f;
      float px = headX + dx * t, pz = headZ + dz * t, py = headY + (1.1f - headY) * t;
      float lo = i == 10 ? 0.3f : py, hi = i == 10 ? 1.5f : py;
      c.blocked = std::abs(px - b.x) < b.hx + r && std::abs(pz - b.z) < b.hz + r && lo < b.y + b.hy && hi > b.y - b.hy;
    }
  }
  if (c.blocked) c.cost += 15;
  return c;
}

template <class Rnd>
Choice Choose(float headX, float headY, float headZ, float side, bool wide, std::vector<Panel> const& panels,
              std::vector<Box> const& boxes, Rnd&& rnd) {
  headX = std::clamp(headX, -0.4f, 0.4f), headZ = std::clamp(headZ, -0.4f, 0.4f);
  if (headY < 0.8f || headY > 2.2f) headY = 1.6f;
  float clear = wide ? kClearXWide : kClearX;
  float first = side != 0 ? side : rnd(0, 1) < 0.5f ? -1.0f : 1.0f;
  Choice best;
  for (int i = 0; i < 48; i++) {
    float s = side != 0 || i < 12 ? first : i % 2 ? first : -first;
    bool further = i >= 24;
    float a = (wide ? rnd(40, further ? 70 : 46) : rnd(kNearest, further ? 60 : 40)) / kRad;
    float d = wide ? rnd(3.1f, 3.5f) : rnd(2.9f, 3.3f);
    float x = headX + s * std::sin(a) * d, z = headZ + std::cos(a) * d;
    if (x * s < clear) x = s * (clear + rnd(0, 0.08f));
    if (std::hypot(x, z) < kFromCentre) z = std::sqrt(std::max(0.0f, kFromCentre * kFromCentre - x * x));
    Choice c = Judge(headX, headY, headZ, x, z, wide, panels, boxes);
    if (c.cost < best.cost) best = c;
    if (best.cost <= 0.4f || (i >= 11 && best.cost <= 1.5f)) break;
  }
  return best;
}
}
