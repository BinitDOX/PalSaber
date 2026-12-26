#include "Npc/Stretch.hpp"

#include <algorithm>
#include <cmath>

#include "Core/Song.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::Stretch {
using namespace M;
namespace {
Pose want, now;
float fresh = 0, weight = 0, herPlayed = 0, yourPlayed = 0;
float Ease(float from, float to, float k) { return from + (to - from) * k; }
V3 Cross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
}

void Want(Pose const& p) { want = p, fresh = 0.2f; }
bool Busy() { return weight > 0.01f; }
void TakePlayed(float& yours, float& hers) {
  yours = yourPlayed, hers = herPlayed;
  yourPlayed = herPlayed = 0;
}

void Apply(Body& body, UnityEngine::Transform* self, float dt) {
  if (auto song = Song::Current(); song.active && !song.paused) {
    if (SaberPlayDriver::Active()) herPlayed += dt;
    else yourPlayed += dt;
  }
  fresh -= dt;
  bool taken = SaberPlayDriver::ArmBusy();
  weight += ((fresh > 0 && !taken ? 1.0f : 0.0f) - weight) * damp(taken ? 12 : 4, dt);
  if (weight <= 0.01f || !self) {
    now = {};
    return;
  }
  float k = damp(6, dt);
  now.hands = Ease(now.hands, fresh > 0 ? want.hands : 0, k), now.arms = Ease(now.arms, want.arms, k);
  auto& b = now.back;
  auto const& w = want.back;
  b.side = Ease(b.side, w.side, k), b.twist = Ease(b.twist, w.twist, k), b.back = Ease(b.back, w.back, k);
  for (int i : {0, 1}) b.lift[i] = Ease(b.lift[i], w.lift[i], k), b.round[i] = Ease(b.round[i], w.round[i], k);
  float s = smoothstep(weight);
  Body::StretchBack applied = b;
  applied.side *= s, applied.twist *= s, applied.back *= s;
  for (int i : {0, 1}) applied.lift[i] *= s, applied.round[i] *= s;
  body.ApplyStretchBack(applied);

  float hw = s * clamp01(now.hands);
  V3 l, r;
  if (hw <= 0.01f || !body.ShoulderPosition(false, l) || !body.ShoulderPosition(true, r)) return;
  V3 right = norm(sub(r, l)), ahead = rot(self->get_rotation(), v3(0, 0, 1));
  ahead = rot(Q::AngleAxis(b.twist * s, v3(0, 1, 0)), ahead);
  V3 up = norm(Cross(ahead, right));
  ahead = norm(Cross(right, up));
  float reach = 0.5f;
  if (float x; body.ArmReach(true, x)) reach = std::max(0.3f, x);
  V3 mid = lerp(l, r, 0.5f);
  float a = clamp01(now.arms);
  V3 front = add(mid, add(mul(ahead, 0.62f * reach), mul(up, -0.10f * reach)));
  float half = 0.5f * len(sub(r, l)), high = std::sqrt(std::max(0.01f, 0.94f * reach * reach - half * half - 0.0064f * reach * reach));
  V3 over = add(mid, add(mul(up, high), mul(ahead, 0.08f * reach)));
  V3 laced = add(lerp(front, over, a), mul(ahead, 0.25f * reach * std::sin(PI * a)));
  for (bool rightHand : {false, true}) {
    float side = rightHand ? 1.0f : -1.0f;
    V3 out = mul(right, side);
    V3 target = add(laced, mul(out, 0.025f));
    V3 elbow = norm(add(add(out, mul(ahead, 0.2f)), mul(up, -0.7f * (1 - a))));
    body.ApplyReachBent(rightHand, target, elbow, hw);
    V3 palm = norm(lerp(ahead, up, a)), fingers = norm(add(mul(out, -1), mul(up, 0.15f * (1 - a))));
    body.FacePalm(rightHand, palm, fingers, hw);
    body.OpenHand(rightHand, hw, 0.45f);
  }
}
}
