#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Utils/Math.hpp"

namespace PalSaber::ConfettiSim {
using namespace M;
constexpr int kPieces = 90;
constexpr float kFall = 0.34f;
constexpr float kOnFloor = 6.0f, kShrink = 1.2f, kLongest = 16.0f;

inline V3 Cross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }

struct Piece {
  V3 at{0, 0, 0}, v{0, 0, 0}, spinAxis{0, 1, 0};
  float openAt = 0.08f, age = 0, spin = 0, angle = 0, sway = 0, phase = 0, landed = -1, size = 0.03f;
  int color = 0;
  bool live = false;
  float Scale() const {
    if (!live) return 0;
    if (landed < 0) return 1;
    return std::clamp(1 - (age - landed - kOnFloor) / kShrink, 0.0f, 1.0f);
  }
};

struct Rand {
  uint32_t x;
  explicit Rand(uint32_t seed) : x(seed * 2654435761u + 7u) {}
  float U() {
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    return (float)(x % 100001) / 100000.0f;
  }
  float R(float a, float b) { return a + (b - a) * U(); }
};

inline void Burst(std::vector<Piece>& pieces, V3 mouth, V3 dir, float reach, int colors, uint32_t seed) {
  Rand r(seed);
  dir = norm(dir);
  V3 side = norm(std::abs(dir.y) < 0.9f ? Cross(dir, v3(0, 1, 0)) : Cross(dir, v3(1, 0, 0))), up = Cross(side, dir);
  for (int i = 0; i < kPieces; i++) {
    Piece p;
    float a = r.R(0, 6.2832f), off = std::tan(0.38f) * std::sqrt(r.U());
    V3 d = norm(add(dir, add(mul(side, off * std::cos(a)), mul(up, off * std::sin(a)))));
    float speed = r.R(4.5f, 6.0f);
    p.openAt = 0.85f * std::max(0.3f, reach) / speed * r.R(0.8f, 1.15f);
    p.at = add(mouth, mul(d, r.R(0, 0.03f)));
    p.v = mul(d, speed);
    p.spinAxis = norm(v3(r.R(-1, 1), r.R(-1, 1), r.R(-1, 1)));
    p.spin = r.R(300, 900), p.angle = r.R(0, 360), p.sway = r.R(0.2f, 0.55f), p.phase = r.R(0, 6.2832f);
    p.size = r.R(0.022f, 0.036f), p.color = (int)(r.U() * colors) % std::max(1, colors);
    p.live = true;
    pieces.push_back(p);
  }
}

inline bool Step(std::vector<Piece>& pieces, float floorY, float dt) {
  bool any = false;
  for (auto& p : pieces) {
    if (!p.live) continue;
    p.age += dt;
    if (p.landed < 0) {
      float open = std::clamp((p.age - p.openAt) / 0.3f, 0.0f, 1.0f);
      float c = 0.15f + open * (9.8f / (kFall * kFall) - 0.4f);
      p.v = add(p.v, v3(0, -9.8f * dt, 0));
      p.v = mul(p.v, 1 / (1 + c * len(p.v) * dt));
      V3 drift = mul(v3(std::cos(p.phase + p.age * 2.1f), 0, std::sin(p.phase + p.age * 1.7f)), p.sway * open);
      p.at = add(p.at, mul(add(p.v, drift), dt));
      p.angle += p.spin * dt * (0.3f + 0.7f * open);
      if (p.at.y <= floorY + 0.003f) p.at.y = floorY + 0.003f, p.landed = p.age, p.v = v3(0, 0, 0);
    }
    if (p.Scale() <= 0 || p.age > kLongest) p.live = false;
    any = any || p.live;
  }
  return any;
}

inline std::vector<float> PopWave(int rate, uint32_t seed) {
  Rand r(seed);
  int n = (int)(rate * 0.55f);
  std::vector<float> w(n);
  float lp = 0, hp = 0, prev = 0, body = 0;
  for (int i = 0; i < n; i++) {
    float t = (float)i / rate, noise = r.R(-1, 1);
    float crack = std::exp(-t / 0.006f) * (t < 0.0005f ? t / 0.0005f : 1);
    float thump = std::sin(6.2832f * (180 - 90 * std::min(1.0f, t / 0.05f)) * t) * std::exp(-t / 0.035f);
    lp += 0.35f * (noise - lp);
    hp = noise - prev, prev = noise;
    if (r.U() < 0.004f) body = r.R(0.2f, 0.6f);
    body *= 0.997f;
    float rustle = hp * body * std::exp(-t / 0.18f) * std::min(1.0f, t / 0.02f);
    w[i] = 0.75f * crack * lp * 2 + 0.45f * thump + 0.25f * rustle;
  }
  float peak = 1e-4f;
  for (float s : w) peak = std::max(peak, std::abs(s));
  for (float& s : w) s *= 0.9f / peak;
  return w;
}
}
