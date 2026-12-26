#include "Npc/HideSeek.hpp"

#include <algorithm>

namespace PalSaber::HideSeek {
using namespace M;
namespace {
float crouch = 0, hug = 0, held = 0, w = 0, hugW = 0;
V3 lean{0, 0, 0};
}

void Pose(float c, V3 l, float h) { crouch = c, lean = l, hug = std::clamp(h, 0.0f, 1.0f), held = 0.3f; }
bool Active() { return w > 0.001f || held > 0; }

void LateUpdate(Body& body, V3 head, V3 forward, float dt) {
  held -= dt;
  bool on = held > 0;
  w = std::clamp(w + (on ? dt : -dt) / 0.35f, 0.0f, 1.0f);
  hugW += ((on ? hug : 0.0f) - hugW) * std::min(1.0f, dt * 9);
  if (w <= 0.001f) return;
  float k = smoothstep(w);
  Body::PlayPose p;
  p.weight = k;
  p.crouch = crouch;
  p.lean = lean;
  body.ApplyPlayPose(p, dt);
  if (hugW < 0.01f) return;
  V3 f = flat(forward);
  f = len(f) > 0.05f ? norm(f) : v3(0, 0, 1);
  V3 right = v3(f.z, 0, -f.x), chest = add(head, v3(0, -0.36f, 0));
  for (bool r : {false, true}) {
    float s = r ? 1.0f : -1.0f;
    V3 hand = add(chest, add(mul(right, 0.09f * s), mul(f, 0.07f)));
    body.ApplyReachBent(r, hand, norm(add(mul(right, s), mul(f, -0.4f))), smoothstep(hugW) * k);
    body.OpenHand(r, smoothstep(hugW) * k, 0.6f);
  }
}
}
