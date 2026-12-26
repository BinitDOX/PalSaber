#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

#include "Utils/Math.hpp"

namespace PalSaber::HandleGrip {
using namespace M;

constexpr float kRestLie = 25;

struct InHand {
  V3 at, dir;
};
inline InHand Rest(bool right, float palm) {
  float p = right ? -1.0f : 1.0f;
  return {v3(p * (0.008f + 0.16f * palm), 0, 0.78f * palm), v3(0, std::cos(kRestLie * DEG), std::sin(kRestLie * DEG))};
}

constexpr float kAhead = 0.68f, kDown = 0.46f, kOut = 0.04f;
inline V3 PointFrom(Q body, V3 shoulder, V3 target, bool right, float reach) {
  V3 d = rot(inv(body), sub(target, shoulder));
  float yaw = std::clamp(std::atan2(d.x, d.z), -70 * DEG, 70 * DEG) * 0.6f;
  float pitch = std::clamp(std::atan2(d.y, std::sqrt(d.x * d.x + d.z * d.z)), -50 * DEG, 50 * DEG) * 0.5f;
  V3 at = v3(kAhead * std::sin(yaw) * std::cos(pitch) + (right ? kOut : -kOut), kAhead * std::sin(pitch) - kDown,
             kAhead * std::cos(yaw) * std::cos(pitch));
  return add(shoulder, rot(body, mul(at, reach)));
}

struct Carried {
  V3 at, dir;
  float weight = 0;
};
constexpr float kCarryOut = 0.02f;
constexpr float kEmptyOut = 0.01f;
inline Carried Carry(Q body, V3 hips, V3 shoulder, V3 fist, V3 dir, bool right, float beside, float reach, float out = kCarryOut) {
  float s = right ? 1.0f : -1.0f;
  Q in = inv(body);
  V3 p = rot(in, sub(fist, hips)), d = rot(in, dir);
  float low = reach > 0.1f ? (shoulder.y - fist.y) / reach : 0;
  float over = beside + out - p.x * s;
  if (over > -0.03f) p.x += s * (over < 0.03f ? (over + 0.03f) * (over + 0.03f) / 0.12f : over);
  Carried c;
  c.at = add(hips, rot(body, p));
  c.dir = rot(body, norm(v3(0.22f * s, std::clamp(0.85f * d.y / std::max(0.3f, d.z), -0.9f, 0.15f), 1)));
  c.weight = smoothstep((low - 0.35f) / 0.25f);
  return c;
}

struct Model {
  V3 grip{0, 0, -0.03f};
  float front = 0.04f;
  V3 along{0, 0, 1};
  bool leans = false;
  V3 nose{0, 0, 0.04f};
};
constexpr float kLeans = 1, kLeansMost = 65;
inline Model FromBounds(V3 lo, V3 hi) {
  Model m;
  V3 mid = lerp(lo, hi, 0.5f);
  m.grip = v3(mid.x, mid.y, hi.z - lo.z > 0.32f ? lo.z + 0.08f : mid.z);
  m.front = hi.z;
  m.nose = v3(mid.x, mid.y, hi.z);
  return m;
}
struct Part {
  V3 centre, half, at;
  Q turn;
  V3 scale;
};
constexpr float kLongestPart = 1.4f;
inline float Longest(Part const& p) {
  return 2 * std::max({std::abs(p.half.x * p.scale.x), std::abs(p.half.y * p.scale.y), std::abs(p.half.z * p.scale.z)});
}
inline bool IsHandle(Part const& p) {
  float l = Longest(p);
  return l > 0.001f && l < kLongestPart;
}
struct Measured {
  Model model;
  V3 lo{0, 0, 0}, hi{0, 0, 0};
  int used = 0;
  bool odd = false;
};
inline Measured Measure(std::vector<Part> const& parts) {
  Measured m;
  V3 lo = v3(1e9f, 1e9f, 1e9f), hi = v3(-1e9f, -1e9f, -1e9f);
  for (auto const& p : parts) {
    if (!IsHandle(p)) continue;
    m.used++;
    for (int i = 0; i < 8; i++) {
      V3 q = add(p.centre, v3(i & 1 ? p.half.x : -p.half.x, i & 2 ? p.half.y : -p.half.y, i & 4 ? p.half.z : -p.half.z));
      q = add(p.at, rot(p.turn, v3(q.x * p.scale.x, q.y * p.scale.y, q.z * p.scale.z)));
      lo = v3(std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z));
      hi = v3(std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z));
    }
  }
  if (!m.used) return m;
  m.lo = lo, m.hi = hi, m.model = FromBounds(lo, hi);
  m.odd = !(len(m.model.grip) < 0.35f) || !(std::abs(m.model.front) < 1.5f);
  if (m.odd) return m.model = {}, m;
  Part const* stick = nullptr;
  float most = 0;
  V3 local{0, 0, 1};
  for (auto const& p : parts) {
    if (!IsHandle(p)) continue;
    float x = std::abs(p.half.x * p.scale.x), y = std::abs(p.half.y * p.scale.y), z = std::abs(p.half.z * p.scale.z), l = std::max({x, y, z});
    if (l <= most || l < 1.8f * (x + y + z - l - std::min({x, y, z}))) continue;
    stick = &p, most = l;
    local = l == z ? v3(0, 0, 1) : l == y ? v3(0, 1, 0) : v3(1, 0, 0);
  }
  if (!stick) return m;
  V3 along = rot(stick->turn, local);
  if (along.z < 0) along = mul(along, -1);
  float lean = std::acos(std::clamp(along.z, -1.0f, 1.0f)) * RAD;
  if (lean < kLeans || lean > kLeansMost) return m;
  float back = 1e9f, front = -1e9f;
  for (auto const& p : parts) {
    if (!IsHandle(p)) continue;
    for (int i = 0; i < 8; i++) {
      V3 q = add(p.centre, v3(i & 1 ? p.half.x : -p.half.x, i & 2 ? p.half.y : -p.half.y, i & 4 ? p.half.z : -p.half.z));
      float t = dot(add(p.at, rot(p.turn, v3(q.x * p.scale.x, q.y * p.scale.y, q.z * p.scale.z))), along);
      back = std::min(back, t), front = std::max(front, t);
    }
  }
  V3 mid = add(stick->at, rot(stick->turn, v3(stick->centre.x * stick->scale.x, stick->centre.y * stick->scale.y, stick->centre.z * stick->scale.z)));
  auto on = [&](float t) { return add(mid, mul(along, t - dot(mid, along))); };
  Model leaning;
  leaning.grip = on(front - back > 0.32f ? back + 0.08f : 0.5f * (back + front));
  leaning.along = along, leaning.leans = true, leaning.nose = on(front), leaning.front = leaning.nose.z;
  m.odd = !(len(leaning.grip) < 0.35f);
  m.model = m.odd ? Model{} : leaning;
  return m;
}
inline void Place(Model const& m, V3 at, V3 dir, V3 top, V3 fingers, V3& pos, Q& turn) {
  turn = m.leans ? qmul(Q::LookRotation(dir, fingers), inv(Q::LookRotation(m.along, v3(0, 0, 1)))) : Q::LookRotation(dir, top);
  pos = sub(at, rot(turn, m.grip));
}
}
