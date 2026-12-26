#include "Npc/ReunionPose.hpp"

#include <algorithm>
#include <cmath>

#include "Npc/Photos.hpp"

namespace PalSaber::ReunionPose {
using namespace M;
namespace {
float hug = 0, hugHeld = 0, hugW = 0, hugT = 0;
bool hugLatched = false, hugBackRight = false;
float hips = 0, hipsHeld = 0, hipsW = 0;
float stretch = 0, stretchHeld = 0, stretchW = 0;
float waveLeft = 0, waveLength = 0, waveT = 0, waveSize = 1;

void Ease(float& w, float want, float dt, float rate) { w += (want - w) * std::min(1.0f, dt * rate); }
}

void Wave(float seconds, float size) { waveLeft = waveLength = std::max(0.4f, seconds), waveT = 0, waveSize = std::clamp(size, 0.0f, 1.0f); }
void Hug(float amount) { hug = std::clamp(amount, 0.0f, 1.0f), hugHeld = 0.3f; }
void HandsOnHips(float amount) { hips = std::clamp(amount, 0.0f, 1.0f), hipsHeld = 0.3f; }
void Stretch(float amount) { stretch = std::clamp(amount, 0.0f, 1.0f), stretchHeld = 0.3f; }
bool Active() {
  return hugW > 0.01f || hipsW > 0.01f || stretchW > 0.01f || waveLeft > 0 || hugHeld > 0 || hipsHeld > 0 || stretchHeld > 0;
}

void LateUpdate(Body& body, V3 head, float dt) {
  hugHeld -= dt, hipsHeld -= dt;
  Ease(hugW, hugHeld > 0 ? hug : 0.0f, dt, 6);
  Ease(hipsW, hipsHeld > 0 && hugHeld <= 0 ? hips : 0.0f, dt, 7);
  stretchHeld -= dt;
  Ease(stretchW, stretchHeld > 0 && hugHeld <= 0 ? stretch : 0.0f, dt, 8);
  if (waveLeft > 0) {
    waveLeft -= dt, waveT += dt;
    float t = 1 - std::max(0.0f, waveLeft) / waveLength;
    float w = smoothstep(std::min(1.0f, std::min(t / 0.2f, (1 - t) / 0.25f)));
    if (hugW < 0.05f) body.ApplyWave(w * waveSize, waveT * 2 * PI * 2.2f);
  }
  auto root = body.Root();
  if (!root) return;
  V3 her = root->get_position();
  if (hugW > 0.01f) {
    V3 seen, fwd;
    Photos::YourHead(seen, fwd);
    V3 pf = flat(fwd);
    pf = len(pf) > 0.05f ? norm(pf) : v3(0, 0, 1);
    V3 f = flat(sub(head, her));
    f = len(f) > 0.05f ? norm(f) : v3(0, 0, 1);
    float k = smoothstep(hugW);
    hugT += dt;
    if (!hugLatched) hugBackRight = BackArmRight(head, pf, her), hugLatched = true;
    bool backRight = hugBackRight;
    HugHands h = Hands(head, her, backRight);
    Body::PlayPose p;
    p.weight = k;
    p.lean = add(mul(f, 0.05f), mul(h.frontPalm, 0.025f * std::sin(hugT * 2 * PI * 0.45f)));
    body.ApplyPlayPose(p, dt);
    body.ApplyReachBent(backRight, h.back, h.backElbow, k);
    body.ApplyReachBent(!backRight, h.front, h.frontElbow, k);
    body.FacePalm(backRight, h.backPalm, h.along, k * 0.8f);
    body.FacePalm(!backRight, h.frontPalm, h.along, k * 0.8f);
    body.OpenHand(backRight, k, 0.7f);
    body.OpenHand(!backRight, k, 0.75f);
  } else {
    hugT = 0, hugLatched = false;
  }
  if (stretchW > 0.01f) {
    V3 ls, rs;
    if (body.ShoulderPosition(false, ls) && body.ShoulderPosition(true, rs)) {
      float k = smoothstep(stretchW);
      V3 fwd = flat(rot(root->get_rotation(), v3(0, 0, 1)));
      fwd = len(fwd) > 0.05f ? norm(fwd) : v3(0, 0, 1);
      V3 side = v3(fwd.z, 0, -fwd.x);
      Body::PlayPose p;
      p.weight = k;
      p.lean = mul(fwd, -0.035f * k);
      body.ApplyPlayPose(p, dt);
      body.ShoulderPosition(false, ls), body.ShoulderPosition(true, rs);
      V3 mid = mul(add(ls, rs), 0.5f);
      float reach = std::max(0.3f, len(sub(rs, ls)) * 1.55f);
      for (bool r : {false, true}) {
        float s = r ? 1.0f : -1.0f;
        V3 hand = add(mid, add(v3(0, reach, 0), add(mul(fwd, 0.04f), mul(side, 0.035f * s))));
        body.ApplyReachBent(r, hand, norm(add(mul(side, s), v3(0, 0.2f, 0))), k);
        body.OpenHand(r, k, 0.5f);
      }
    }
  }
  if (hipsW > 0.01f) {
    V3 h;
    if (!body.HipsPosition(h)) return;
    V3 ahead = len(flat(sub(head, her))) > 0.05f ? norm(flat(sub(head, her))) : v3(0, 0, 1);
    V3 side = v3(ahead.z, 0, -ahead.x);
    float k = smoothstep(hipsW);
    for (bool r : {false, true}) {
      float s = r ? 1.0f : -1.0f;
      V3 hand = add(h, add(add(mul(side, 0.16f * s), mul(ahead, 0.02f)), v3(0, 0.05f, 0)));
      body.ApplyReachBent(r, hand, norm(add(mul(side, s), mul(ahead, -0.35f))), k);
    }
  }
}
}
