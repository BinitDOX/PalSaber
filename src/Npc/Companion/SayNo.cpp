#include "Npc/Companion/State.hpp"
#include "Npc/NoGesture.hpp"

namespace PalSaber {
namespace {
float RealNow() { return UnityEngine::Time::get_realtimeSinceStartup(); }
}

float CompanionState::SinceNo() const { return RealNow() - no.said; }

bool CompanionState::NoHandTaken(bool right) const {
  return SaberPlayDriver::ArmBusy() || HandOver::ArmBusy() || HighFive::ArmBusy() || Catch::ArmBusy() || holdingWith >= 0 || pendingHold >= 0 ||
         patHeadLeft > 0 || waveTime >= 0 || thumbTime >= 0 || beckonBackW > 0.01f || gameHands.now > 0.01f || FloorSit::Active() ||
         motion.Lying() || HandProps::Active() == HandProps::Kind::PomPoms || MenuHandles::Hers(right ? 1 : 0) || movedHand[right ? 1 : 0].fresh > 0;
}

void CompanionState::SayNo(NoGesture::Mood mood) {
  using namespace NoGesture;
  bool right = Rng::Chance(0.6f);
  if (NoHandTaken(right)) right = !right;
  bool hand = !NoHandTaken(right);
  auto style = Pick(mood, Rng::Range(0.0f, 1.0f), no.last, hand);
  no.style = (int)style, no.last = no.style, no.right = right;
  no.t = 0, no.weight = 1, no.upper = false;
  no.speed = Rng::Range(0.92f, 1.1f) * (mood == NoGesture::Mood::Tired ? 0.8f : 1.0f);
  no.size = Rng::Range(0.85f, 1.15f);
  no.said = RealNow();
  for (auto& h : holdOut) h.fresh = 0;
  ShakeHead(Rng::Range(0.95f, 1.35f) / no.speed);
}

void CompanionState::UpdateNo(float dt) {
  using namespace NoGesture;
  if (no.t < 0 || !body) return;
  auto style = (Style)no.style;
  no.t += dt * no.speed;
  bool hand = style != Style::Head;
  if (hand && NoHandTaken(no.right)) no.weight -= dt / 0.2f;
  if (no.t >= Length(style) || no.weight <= 0) {
    no.t = -1;
    return;
  }
  Pose p = At(style, no.t, no.size);
  float side = no.right ? 1.0f : -1.0f;
  if (upperFresh <= 0 || no.upper) {
    UpperMove u;
    u.bow = -p.back, u.twist = -p.turn * side, u.roll = p.roll * side;
    u.lift[no.right ? 1 : 0] = p.shoulder;
    Upper(u);
    no.upper = true;
  }
  float w = p.arm * smoothstep(no.weight);
  V3 at, other;
  if (!hand || w <= 0.01f || !body->ShoulderPosition(no.right, at) || !body->ShoulderPosition(!no.right, other)) return;
  float arm;
  arm = body->ArmReach(no.right, arm) ? std::max(0.3f, arm) : 0.5f;
  V3 up = v3(0, 1, 0), out = norm(flat(sub(at, other))), to = flat(sub(lastPlayerHead, at)), ahead = rot(self->get_rotation(), v3(0, 0, 1));
  to = len(to) > 0.05f && dot(norm(to), ahead) > 0.3f ? norm(to) : ahead;
  auto from = [&](float o, float u, float f) { return add(at, add(add(mul(out, o * arm), mul(up, u * arm + p.lift)), mul(to, f * arm + p.push))); };
  V3 down = add(mul(up, -1), mul(out, 0.45f));
  if (style == Style::Wave) {
    body->ApplyReachBent(no.right, from(0.10f + 0.14f * p.across, -0.12f, 0.52f), down, w);
    body->FacePalm(no.right, norm(add(to, mul(out, 0.12f * p.tip))), norm(add(up, mul(out, 0.62f * p.tip))), w);
    body->OpenHand(no.right, w, 0.3f);
  } else if (style == Style::Finger) {
    body->ApplyReachBent(no.right, from(0.06f + 0.10f * p.across, -0.10f, 0.50f), down, w);
    body->FacePalm(no.right, to, norm(add(up, mul(out, 0.5f * p.tip))), w);
    body->HandShape(no.right, Rps::CountShape(1), w);
  } else {
    body->ApplyReachBent(no.right, from(0.05f + 0.10f * p.across, -0.20f, 0.46f), down, w);
    body->FacePalm(no.right, norm(add(to, mul(up, -0.1f))), norm(add(up, mul(out, 0.3f * p.tip))), w);
    body->OpenHand(no.right, w, 0.15f);
  }
}
}
