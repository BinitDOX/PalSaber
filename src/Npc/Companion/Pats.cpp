#include "Npc/Companion/State.hpp"
#include "Npc/PlayerInput.hpp"
#include "Npc/HeadShape.hpp"

namespace PalSaber {

void CompanionState::UpdatePat(float dt, V3 headPos, bool paused) {
  using GlobalNamespace::OVRInput;
  patNear[0] = patNear[1] = -1;
  patClaims[0] = patClaims[1] = false;
  for (auto& t : patLogTimer) t -= dt;
  if (!body) return;
  V3 pos[2];
  bool found[2] = {false, false}, grip[2] = {false, false}, faked[2] = {false, false};
  for (auto& [p, node] : pat.Grips()) {
    int i = node == UnityEngine::XR::XRNode::LeftHand.value__ ? 0 : 1;
    pos[i] = p;
    found[i] = true;
  }
  bool inMenu = world.context == GameContext::Menu;
  bool playing = !inMenu && !paused;
  char const* blocked = holdingWith >= 0 || pendingHold >= 0       ? "holding hands"
                        : !paused && motion.Busy() ? "moving"
                        : motion.Lying()                             ? "lying down"
                        : HighFive::ArmBusy() && !playing ? "high five"
                        : pointFresh > 0 || MenuLaser::PointersTaken() ? "pointing"
                                                                     : nullptr;
  auto headT = body->HeadPivot();
  V3 lips;
  Q headRot;
  if (!body->Lips(lips, headRot)) headRot = headT->get_rotation();
  float headScale = headT->get_lossyScale().y;
  for (int i = 0; i < 2; i++) {
    if (found[i])
      grip[i] = PlayerInput::Grip(i);
    bool pressed = grip[i] && !patGripWas[i];
    patGripWas[i] = grip[i];
    float d = found[i] ? pat.HeadDistance(pos[i], headPos) : 9.0f;
    auto c = found[i] && !faked[i] ? PlayerHands::Get(i) : nullptr;
    V3 along = c ? rot(c->get_transform()->get_rotation(), v3(0, 0, 1)) : v3(0, 0, 0);
    float gap = found[i] ? pat.HeadGap(pos[i], along, headPos, headRot, headScale) : 9.0f;
    char const* why = playing && !FreeHand::Free(i) ? "a map is playing" : blocked;
    FreeHand::forHead[i] = false;
    if (Catch::Owns(i) && patWith != i) continue;
    if (patWith == i) {
      if (!grip[i] || d > 0.45f || why) StopPat(!found[i] ? "controller lost" : !grip[i] ? "let go" : why ? why : "hand moved away");
      else ContinuePat(dt, pos[i], headPos);
      patClaims[i] = FreeHand::forHead[i] = true;
      if (patWith < 0 && found[i] && !faked[i]) patNear[i] = std::max(0.0f, gap);
      pat.SetAtHead(i, true);
      continue;
    }
    if (NoseHand(i, found[i], faked[i], pos[i], along, grip[i])) {
      patClaims[i] = true;
      pat.SetAtHead(i, true);
      continue;
    }
    if (d < 0.35f) pat.SetAtHead(i, true);
    bool near = d < HandHaptics::kGrabRange || gap < HeadShape::kPat;
    float palm = 9;
    if (near && playing) {
      V3 handle, yours;
      for (int s = 0; s < 2; s++)
        if (SaberControl::State(s) == SaberControl::Owner::Companion && SaberControl::HeldInHand(s) == i &&
            SaberControl::SaberPose(s, &handle, nullptr) && SaberControl::PlayerHandPose(s, &yours, nullptr))
          palm = std::min(palm, len(sub(handle, yours)));
    } else if (near)
      for (bool right : {true, false}) {
        V3 h;
        if (body->PalmPosition(right, h)) palm = std::min(palm, len(sub(pos[i], h)));
      }
    patClaims[i] = near && d <= palm && !(palm < HandHaptics::kGrabRange && motion.PushingSeat());
    FreeHand::forHead[i] = patClaims[i] && !why;
    bool onHead = patClaims[i] && gap < HeadShape::kPat;
    if (!why && patWith < 0 && !faked[i] && found[i]) patNear[i] = std::max(0.0f, gap);
    if (d > 0.55f) patLogged[i] = 9;
    if (d < 0.45f && (pressed || (patLogTimer[i] <= 0 && std::abs(d - patLogged[i]) > 0.04f))) {
      patLogTimer[i] = 1;
      patLogged[i] = d;
    }
    if (pressed && onHead && motion.Lying()) Nudge("a pat");
    if (pressed && onHead && !why && patWith < 0 && !nose.pinch.Held()) {
      patWith = i;
      patFake = faked[i];
      patStart = pos[i];
      patHead = headPos;
      patTime = 0;
      patNext = 7;
      patRub.Reset();
      patBliss = false;
      V3 to = flat(sub(headPos, lastPlayerHead));
      patSide = len(to) > 0.05f ? norm(v3(to.z, 0, -to.x)) : v3(1, 0, 0);
      OnPat();
    }
  }
}

void CompanionState::PatLook(float seconds) {
  if (PlayingNow()) {
    if (FaceOnly() || world.calmAhead < 1.5f) return;
    seconds = std::min(seconds, world.calmAhead - 0.7f);
  }
  gaze.LookAtPlayer(seconds);
}

void CompanionState::ContinuePat(float dt, V3 p, V3 headPos) {
  if (dt <= 0) return;
  patTime += dt;
  float rub = patRub.Update(dot(sub(p, patStart), patSide), dt);
  if (!patBliss && rub >= 0.8f) {
    patBliss = true;
    patBlissFace = 0;
    if (!patFake) HandHaptics::Accent(patWith);
    mood.On(Feel::HeadRubBliss, personality, CurrentPersonality().patJoy);
    memory.affection = mood.affection;
    Say(Rng::Chance(0.5f) ? "ehehe~ more..." : "mmm~");
  } else if (patBliss && rub < 0.4f) {
    patBliss = false;
    patNext = 5;
    CloseEyes(0);
    Face(Expression::Joy, 0.7f, 2.0f);
    PatLook(2.0f);
  }
  if (patBliss && (patBlissFace -= dt) <= 0) {
    patBlissFace = 1.0f;
    Face(Expression::Joy, 1, 1.8f);
    CloseEyes(1.4f);
  }
  V3 off = rot(inv(qmul(gaze.BodyRotation(), gaze.HeadLocal())), sub(p, add(patStart, PlayingNow() ? sub(headPos, patHead) : v3(0, 0, 0))));
  float more = patBliss ? 1.5f : 1.0f;
  patRollWant = std::clamp(-off.x * 45.0f * more, -6.0f * more, 6.0f * more);
  patPitchWant = std::clamp(off.z * 35.0f - off.y * 25.0f, -5.0f, 5.0f) + (patBliss ? 5.0f : 0.0f);
  if (FaceOnly()) patRollWant = patPitchWant = 0;
  if (!patBliss) patNext -= dt * (1.0f + rub);
  if (patNext <= 0) {
    patNext = Rng::Range(6.0f, 9.0f);
    OnPat(true);
  }
}

void CompanionState::StopPat(char const* why) {
  if (patBliss) CloseEyes(0.3f);
  patBliss = false;
  if (!patFake) HandHaptics::Release(patWith, false);
  patWith = -1;
  patRollWant = patPitchWant = 0;
}
}
