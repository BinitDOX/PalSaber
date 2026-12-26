#pragma once
#include "Npc/Body.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::HideSeek {
void Pose(float crouch, M::V3 lean, float hug);
bool Active();
void LateUpdate(Body& body, M::V3 yourHead, M::V3 yourForward, float dt);

inline float AwayFromMenu(M::V3 forward, M::V3 toMenu) {
  M::V3 a = M::flat(forward), b = M::flat(toMenu);
  if (M::len(a) < 0.05f || M::len(b) < 0.05f) return 0;
  return std::acos(std::clamp(M::dot(M::norm(a), M::norm(b)), -1.0f, 1.0f)) * M::RAD;
}
inline float OffView(M::V3 head, M::V3 forward, M::V3 point) {
  M::V3 to = M::sub(point, head);
  if (M::len(to) < 0.05f || M::len(forward) < 0.05f) return 0;
  return std::acos(std::clamp(M::dot(M::norm(forward), M::norm(to)), -1.0f, 1.0f)) * M::RAD;
}
inline M::V3 BehindYou(M::V3 head, M::V3 toMenu, float back) {
  M::V3 f = M::flat(toMenu);
  f = M::len(f) > 0.05f ? M::norm(f) : M::v3(0, 0, 1);
  return M::add(M::flat(head), M::mul(f, -back));
}
}
