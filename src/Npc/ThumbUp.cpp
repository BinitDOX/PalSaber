#include "Npc/ThumbUp.hpp"

#include <algorithm>
#include <cmath>

namespace PalSaber::ThumbUp {
using namespace M;

void LateUpdate(Body& body, V3 playerHead, bool right, float t, float hold, float fade) {
  float end = kUp + hold, w = smoothstep(t / kUp) * (1 - smoothstep((t - end) / kDown)) * fade;
  V3 at, other;
  if (w <= 0.001f || !body.ShoulderPosition(right, at) || !body.ShoulderPosition(!right, other)) return;
  V3 up = v3(0, 1, 0), inner = norm(flat(sub(other, at))), front = right ? v3(inner.z, 0, -inner.x) : v3(-inner.z, 0, inner.x);
  float arm;
  arm = body.ArmReach(right, arm) ? std::max(0.3f, arm - 0.055f) : 0.41f;
  V3 you = flat(sub(playerHead, at));
  V3 way = len(you) > 0.05f && dot(norm(you), front) > 0.2f ? norm(add(front, norm(you))) : front;
  float after = t - 0.8f * kUp, push = after > 0 ? std::exp(-after * 5) * std::sin(std::min(after * 9, PI)) : 0;
  V3 target = add(at, add(add(mul(way, arm * (0.55f + 0.13f * push)), mul(inner, 0.02f * arm)), mul(up, arm * (-0.05f + 0.05f * push))));
  body.ApplyReachBent(right, target, add(mul(up, -1), mul(inner, -0.35f)), w);
  body.FacePalm(right, norm(add(inner, mul(way, -0.35f))), norm(add(add(way, mul(up, 0.22f)), mul(inner, 0.35f))), w);
  body.ThumbHand(right, smoothstep(t / (0.7f * kUp)) * (1 - smoothstep((t - end - 0.1f) / (kDown - 0.1f))) * fade);
}
}
