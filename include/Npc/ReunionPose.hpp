#pragma once
#include "Npc/Body.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::ReunionPose {
void Wave(float seconds, float size = 1);
void Hug(float amount);
void HandsOnHips(float amount);
void Stretch(float amount);
bool Active();
void LateUpdate(Body& body, M::V3 yourHead, float dt);

inline M::V3 HugSpot(M::V3 yourHead, M::V3 yourForward, M::V3 her, float gap, float angleDeg = 80) {
  M::V3 f = M::flat(yourForward);
  f = M::len(f) > 0.05f ? M::norm(f) : M::v3(0, 0, 1);
  M::V3 right = M::v3(f.z, 0, -f.x);
  float side = M::dot(M::sub(her, yourHead), right) >= 0 ? 1.0f : -1.0f;
  float a = angleDeg * M::DEG;
  M::V3 d = M::add(M::mul(f, std::cos(a)), M::mul(right, side * std::sin(a)));
  return M::add(M::flat(yourHead), M::mul(d, gap));
}
inline bool BackArmRight(M::V3 yourHead, M::V3 yourForward, M::V3 her) {
  M::V3 f = M::flat(M::sub(yourHead, her));
  f = M::len(f) > 0.05f ? M::norm(f) : M::v3(0, 0, 1);
  M::V3 herRight = M::v3(f.z, 0, -f.x);
  return M::dot(herRight, M::mul(M::flat(yourForward), -1)) >= 0;
}
struct HugHands {
  M::V3 back, front;
  M::V3 backElbow, frontElbow;
  M::V3 backPalm, frontPalm;
  M::V3 along;
};
inline HugHands Hands(M::V3 yourHead, M::V3 her, bool backRight) {
  M::V3 f = M::flat(M::sub(yourHead, her));
  f = M::len(f) > 0.05f ? M::norm(f) : M::v3(0, 0, 1);
  M::V3 herRight = M::v3(f.z, 0, -f.x);
  M::V3 b = backRight ? herRight : M::mul(herRight, -1);
  M::V3 shoulder = M::add(yourHead, M::v3(0, -0.24f, 0)), chest = M::add(yourHead, M::v3(0, -0.38f, 0));
  HugHands h;
  h.along = f;
  h.back = M::add(shoulder, M::add(M::mul(f, 0.10f), M::mul(b, 0.15f)));
  h.front = M::add(chest, M::add(M::mul(f, 0.07f), M::mul(b, -0.16f)));
  h.backElbow = M::norm(M::add(M::add(b, M::mul(f, -0.45f)), M::v3(0, -0.35f, 0)));
  h.frontElbow = M::norm(M::add(M::add(M::mul(b, -1), M::mul(f, -0.45f)), M::v3(0, -0.5f, 0)));
  h.backPalm = M::mul(b, -1), h.frontPalm = b;
  return h;
}
}
