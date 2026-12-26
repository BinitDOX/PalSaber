#include "Npc/BodyFollow.hpp"

#include <algorithm>
#include <cmath>

#include "Npc/SaberPlayDriver.hpp"

namespace PalSaber::BodyFollow {
using namespace M;
namespace Drv = PalSaber::SaberPlayDriver;

namespace {
constexpr float kRestDown = -0.35f, kRestAhead = 0.2f;
constexpr float kShift = 0.12f, kShiftMost = 0.04f, kLean = 0.16f, kLeanMost = 0.05f, kAheadLean = 0.1f, kCrouch = 0.08f, kCrouchMost = 0.025f;
}

void Arms::Add(V3 hand, float weight) {
  if (weight <= 0.001f) return;
  sum = add(sum, mul(hand, weight)), w += weight, most = std::max(most, weight);
}

void Arms::Body(V3& shift, V3& lean, float& crouch) const {
  shift = lean = v3(0, 0, 0), crouch = 0;
  if (w <= 0.001f) return;
  V3 h = mul(sum, 1 / w);
  shift.x = std::clamp(kShift * h.x, -kShiftMost, kShiftMost);
  lean.x = std::clamp(kLean * h.x, -kLeanMost, kLeanMost);
  lean.z = std::clamp(kAheadLean * (h.z - kRestAhead), -0.015f, kLeanMost);
  crouch = std::clamp(kCrouch * (kRestDown - h.y), 0.0f, kCrouchMost);
}

void Arms::Apply(float yawDeg) const {
  if (most <= 0.001f) return;
  V3 s, l;
  float c;
  Body(s, l, c);
  float a = yawDeg * DEG;
  V3 right = v3(std::cos(a), 0, -std::sin(a)), fwd = v3(std::sin(a), 0, std::cos(a));
  Drv::BodyExtra e;
  e.shift = add(mul(right, s.x), mul(fwd, s.z));
  e.lean = add(mul(right, l.x), mul(fwd, l.z));
  e.crouch = c;
  e.weight = std::min(1.0f, most);
  Drv::AddBody(e);
}
}
