#include "Npc/ReunionPose.hpp"
#include "Npc/PlayerInput.hpp"
#include "Npc/Companion/State.hpp"
#include "Core/Memories.hpp"

namespace PalSaber {

char const* CompanionState::CantAnswer() const {
  if (world.context != GameContext::Menu) return "not in the menu";
  if (holdingWith >= 0 || pendingHold >= 0 || patWith >= 0) return "holding hands or being patted";
  if (MenuLaser::PointersTaken()) return "menu pointers in use";
  if (HighFive::ArmBusy()) return "high five";
  std::string cur = brain.CurrentId();
  if (cur == "come-here" || cur == "shooed" || SmallThing(cur)) return nullptr;
  return "busy: current action not interruptible";
}

bool CompanionState::SmallThing(std::string const& cur) const {
  for (char const* id : {"none", "sit-idle", "stand-idle", "read-screens", "explore-menu", "dance", "hum-sway", "wander", "yawn", "phone",
                         "look-back", "photo-wall", "hum-favourite", "next-song-hint", "remind", "go-sit", "stand-up", "walk-past"})
    if (cur == id) return true;
  return cur == "nap" && !motion.Lying();
}

void CompanionState::OnShoo(int outcome) {
  if (auto why = CantAnswer()) {
    if (std::string(why).rfind("busy", 0) == 0) {
      gaze.LookAtPlayer(1.2f);
      Face(Expression::Relaxed, 0.45f, 1.5f);
      Say(Rng::Chance(0.5f) ? "hm? in a moment~" : "hm? busy~");
    }
    return;
  }
  if (outcome < 0) {
    if (!shooIgnored && Rng::Chance(0.12f + 0.25f * mood.mischief)) outcome = 0;
    else outcome = Rng::Chance(std::clamp(0.75f - 0.6f * mood.valence, 0.1f, 0.8f)) ? 1 : 2;
  }
  shooIgnored = outcome == 0;
  static char const* const answers[] = {"ignored", "offended, leaves", "amused, leaves"};
  gaze.LookAtPlayer(1.2f);
  if (outcome == 0) {
    Face(Expression::Smug, 0.7f, 2);
    HeadTilt(0, Rng::Chance(0.5f) ? 10.0f : -10.0f, 1.5f);
    Say(Rng::Chance(0.5f) ? "hm? me?" : "nope, staying~");
    return;
  }
  GestureAnswers::offended = outcome == 1;
  if (outcome == 1) {
    mood.On(Feel::Offended, personality);
    Say(Rng::Chance(0.5f) ? "hmph." : "fine!");
  } else {
    Say(Rng::Chance(0.5f) ? "okay, okay~" : "hehe, going!");
  }
  brain.ForceNext("shooed");
  Face(outcome == 1 ? Expression::Angry : Expression::Joy, 0.6f, 2);
}

void CompanionState::OnClap() {
  if (auto why = CantAnswer()) return ((void)0);
  mood.On(Feel::Clapped, personality);
  gaze.LookAtPlayer(2.5f);
  if (brain.CurrentId() == "dance") {
    return Cheer(0.8f);
  }
  bool bashful = Rng::Chance(CurrentPersonality().shyness), seated = motion.CurrentPosture() == Posture::Seated;
  Face(bashful ? Expression::Shy : Expression::Joy, 0.9f, 2.8f);
  FaceMicro(MicroKind::BrowFlash, 1);
  Say(bashful ? "th-thank you..." : "thank you, thank you~");
  if (motion.Busy() || bowTime >= 0) return;
  bowTime = 0;
  bowDeg = seated ? 13.0f : bashful ? 17.0f : 30.0f;
}

void CompanionState::StepUpper(float dt) {
  if (holdingWith >= 0 || patWith >= 0) upperFresh = 0;
  if ((upperFresh -= dt) <= 0) upperWant = {};
  float k = damp(upperFresh > 0 ? 22.0f : 7.0f, dt), most = 0;
  auto go = [&](float& now, float want) { now += (want - now) * k, most = std::max(most, std::abs(now)); };
  go(upperNow.pitch, upperWant.pitch), go(upperNow.roll, upperWant.roll), go(upperNow.bow, upperWant.bow);
  go(upperNow.side, upperWant.side), go(upperNow.twist, upperWant.twist), go(upperNow.hips, upperWant.hips);
  for (int i : {0, 1}) go(upperNow.lift[i], upperWant.lift[i]);
  go(upperNow.toMouth, upperWant.toMouth);
  if (upperFresh > 0) upperNow.atMouth = upperWant.atMouth;
  upperMoves = most > 0.02f;
}

void CompanionState::UpdateBow(float dt) {
  if (body && upperMoves) {
    body->ApplyHipShift(upperNow.hips);
    body->ApplyBow(upperNow.bow);
    Body::StretchBack b;
    b.side = upperNow.side, b.twist = upperNow.twist, b.hang = true;
    for (int i : {0, 1}) b.lift[i] = upperNow.lift[i];
    body->ApplyStretchBack(b);
  }
  if (body && grooveLean > 0.1f) body->ApplyBow(grooveLean);
  if ((leanCalled -= dt) <= 0) leanWant = 0;
  lean += (leanWant - lean) * damp(leanWant != 0 ? 3.0f : 2.0f, dt);
  if (body && std::abs(lean) > 0.1f && holdingWith < 0 && patWith < 0) body->ApplyBow(lean);
  if (upperClip && body) {
    upperW = std::clamp(upperW + (upperOn ? dt / 0.6f : -dt / 0.5f), 0.0f, 1.0f);
    body->UpperBody(upperW > 0 ? upperClip : nullptr, smoothstep(upperW) * (world.context == GameContext::Song ? 0.6f : 0.9f));
    if (upperW <= 0 && !upperOn) upperClip = nullptr;
  }
  if (bowTime < 0 || !body) return;
  constexpr float kLength = 1.8f;
  bowTime += dt;
  if (bowTime >= kLength || holdingWith >= 0 || patWith >= 0) {
    bowTime = -1;
    return;
  }
  body->ApplyBow(bowDeg * smoothstep(std::min(bowTime / 0.5f, (kLength - bowTime) / 0.6f)));
}

Catch::Input CompanionState::CatchInput(V3 playerHead, V3 playerFwd, V3 headPos) const {
  using GlobalNamespace::OVRInput;
  Catch::Input in;
  for (auto& [p, node] : pat.Grips()) {
    int i = node == UnityEngine::XR::XRNode::LeftHand.value__ ? 0 : 1;
    in.hand[i].found = true;
    in.hand[i].pos = p;
    in.hand[i].grip = PlayerInput::Grip(i);
  }
  for (int i : {0, 1}) {
    auto& h = in.hand[i];
    h.busy = patClaims[i] || patWith == i || Holds(i) || pendingHold == i || HighFive::ArmBusy() || MenuLaser::PointersTaken();
  }
  in.yourHead = playerHead, in.yourForward = playerFwd, in.herHead = headPos;
  in.herForward = rot(qmul(gaze.BodyRotation(), gaze.HeadLocal()), v3(0, 0, 1));
  in.menu = world.context == GameContext::Menu;
  in.music = world.musicPlaying;
  in.herArms = holdingWith < 0 && pendingHold < 0 && patHeadLeft <= 0 && !HighFive::ArmBusy() && waveTime < 0 && beckonBackW <= 0.01f &&
               pointFresh <= 0 && !MenuLaser::PointersTaken() && !SaberPlayDriver::ArmBusy() && !HandOver::ArmBusy() && !motion.Lying();
  in.noticesYou = NoticesYou(true);
  std::string cur = brain.CurrentId();
  in.canJoin = !motion.Lying() && patWith < 0 && holdingWith < 0 && pendingHold < 0 && !HighFive::ArmBusy() &&
               (cur == "none" || cur == "sit-idle" || cur == "stand-idle" || cur == "read-screens" || cur == "dance" || cur == "hum-sway" ||
                cur == "wander" || cur == "explore-menu" || cur == "come-here" || cur == "yawn");
  return in;
}

void CompanionState::UpdateBeckonBack(float dt) {
  if ((beckonBackTime < 0 && beckonBackW <= 0.01f) || !body) return;
  if (holdingWith >= 0) {
    beckonBackTime = -1;
    beckonBackW = 0;
    return;
  }
  bool taken = HighFive::ArmBusy() || Catch::ArmBusy() || pendingHold >= 0 || patHeadLeft > 0 || waveTime >= 0 || pointFresh > 0 || SaberPlayDriver::ArmBusy() ||
               HandOver::ArmBusy();
  float want = 0;
  if (beckonBackTime >= 0 && !taken) {
    beckonBackTime += dt;
    if (beckonBackTime >= beckonBackLength) beckonBackTime = -1;
    else want = smoothstep(std::min(beckonBackTime / 0.3f, (beckonBackLength - beckonBackTime) / 0.35f));
  } else {
    beckonBackTime = -1;
  }
  beckonBackW += (want - beckonBackW) * damp(beckonBackTime >= 0 ? 30.0f : 20.0f, dt);
  if (beckonBackW < 0.01f && beckonBackTime < 0) {
    beckonBackW = 0;
    return;
  }
  beckonBackCurlT += dt;
  V3 shoulder;
  if (!body->ShoulderPosition(beckonBackRight, shoulder)) return;
  V3 toPlayer = flat(sub(lastPlayerHead, shoulder));
  toPlayer = len(toPlayer) > 0.05f ? norm(toPlayer) : rot(self->get_rotation(), v3(0, 0, 1));
  float curl = 0.5f - 0.5f * std::cos(2 * PI * 2.0f * std::max(0.0f, beckonBackCurlT - 0.3f));
  V3 target = add(shoulder, add(mul(toPlayer, 0.40f - 0.14f * curl), v3(0, -0.12f + 0.16f * curl, 0)));
  body->ApplyReach(beckonBackRight, target, beckonBackW);
}

bool CompanionState::LooksAtYou(V3 headPos, V3 playerHead) const {
  if (!gaze.OnPlayer() || motion.Lying()) return false;
  V3 to = sub(playerHead, headPos);
  if (len(to) < 0.05f) return false;
  V3 headFwd = rot(qmul(gaze.BodyRotation(), gaze.HeadLocal()), v3(0, 0, 1));
  return dot(norm(headFwd), norm(to)) > std::cos(65.0f * DEG);
}

bool CompanionState::NoticesYou(bool beckon) const {
  bool eyes = time - lookedAtYouAt <= 3.0f, front = FacesPlayer();
  std::string cur = brain.CurrentId();
  if (cur == "read-screens" || cur == "explore-menu" || cur == "phone") return beckon && (eyes || front);
  return eyes || (beckon && front);
}

void CompanionState::UpdateTiltGame(Q playerRot, V3 playerHead, V3 headPos, StareReactor::Allow const& calm, float dt) {
  using K = StareReactor::Kind;
  TiltGame::Input in;
  in.head = playerRot, in.position = playerHead, in.herHead = headPos;
  K reacting = stare.Active();
  in.allowed = world.context == GameContext::Menu && calm.react && LooksAtYou(headPos, playerHead) &&
               (reacting == K::None || reacting == K::Tilt) && bowTime < 0 && patWith < 0;
  auto const& persona = CurrentPersonality();
  watchedFor = in.allowed && gaze.MutualGaze() && reacting == K::None ? watchedFor + dt : 0;
  if (watchedFor > 2.5f)
    in.invite = (0.012f + 0.03f * mood.mischief + 0.015f * mood.affection) * (1 - 0.6f * persona.shyness) *
                (0.4f + 0.6f * mood.energy) * (mood.valence < 0.35f ? 0.2f : 1.0f);
  using E = TiltGame::Event;
  switch (tiltGame.Update(in, dt)) {
    case E::Invite:
      Face(Expression::Joy, 0.45f, 4);
      FaceMicro(MicroKind::BrowFlash, 1);
      Say("hm~?");
      break;
    case E::Follow:
      Face(Expression::Joy, std::min(0.85f, 0.4f + 0.12f * tiltGame.Rounds()), 5);
      if (tiltGame.Rounds() == 1) FaceMicro(MicroKind::BrowFlash, 0.8f);
      break;
    case E::Giggle:
      Face(Expression::Joy, 1, 2.2f);
      CloseEyes(1.1f);
      Say("hehehe~");
      Voice::Play(Voice::Sound::Giggle);
      mood.On(Feel::TiltGiggle, personality);
      break;
    case E::Over:
      if (!in.allowed) break;
      HeadTilt(0, 0, 0);
      Face(Expression::Relaxed, 0.4f, 1.5f);
      break;
    case E::None: break;
  }
  if (!tiltGame.Active() || !in.allowed) return;
  gaze.NoTilt();
  gaze.LookAtPlayer(0.4f);
  HeadTilt(0, tiltGame.Roll(), 0.3f);
}

StareReactor::Allow CompanionState::StareAllow(bool paused) const {
  StareReactor::Allow al;
  al.moment = world.context == GameContext::Menu || (world.context == GameContext::Song && paused);
  std::string cur = brain.CurrentId();
  bool calmIntention = cur == "none" || cur == "sit-idle" || cur == "stand-idle" || cur == "read-screens" ||
                       cur == "phone" || cur == "watch" || cur == "look-back";
  al.arms = !nose.pinch.Busy() && nose.armW <= 0 && !HighFive::ArmBusy() && !Catch::ArmBusy() && holdingWith < 0 && pendingHold < 0 && patHeadLeft <= 0 && waveTime < 0 && beckonBackW <= 0.01f &&
            pointFresh <= 0 &&
            pointNow[0] < 0.01f && pointNow[1] < 0.01f &&
            !SaberPlayDriver::ArmBusy() && !HandOver::ArmBusy() && !ReunionPose::Active();
  bool clipFree = motion.OnceDone() || stare.Active() != StareReactor::Kind::None;
  al.react = al.moment && calmIntention && !motion.Busy() && al.arms && clipFree && !MenuLaser::PointersTaken();
  al.gestures = al.react && cur != "phone";
  al.still = motion.CurrentPosture() == Posture::Standing && !motion.Busy() && holdingWith < 0 && pendingHold < 0;
  al.turn = al.react && al.still && world.context == GameContext::Menu;
  al.clips = al.gestures && al.still && world.context == GameContext::Menu;
  al.animated = world.context == GameContext::Menu && !motion.Lying();
  al.lean = al.animated && !motion.Busy() && bowTime < 0;
  return al;
}

}
