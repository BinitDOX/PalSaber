#include "Npc/Tips.hpp"
#include "Npc/Companion/State.hpp"

namespace PalSaber {

bool CompanionState::OnSofa() const {
  return HasSofa() && motion.CurrentPosture() == Posture::Seated && len(sub(motion.Seat().pos, SofaSeat().pos)) < 0.1f;
}

void CompanionState::WalkToSofaAndSit() {
  if (KeepsPlaySpot("a walk to the sofa", true) || StaysUp("the sofa")) return;
  motion.SetMinRadius(0.5f);
  motion.WalkToSeat(SofaSeat());
  world.sinceLastMove = 0;
}

void CompanionState::LieDown() {
  if (OnSofa()) motion.LieDown();
}

V3 CompanionState::OffSofa(V3 p) const {
  if (!HasSofa()) return p;
  Q r = euler(0, sofa.yaw, 0);
  V3 l = rot(inv(r), sub(p, sofa.pos));
  if (std::abs(l.x) > 1.15f || l.z > 0.6f || l.z < -0.9f) return p;
  l.z = 0.6f;
  return add(sofa.pos, rot(r, l));
}

void CompanionState::Nudge(char const* what) {
  if (what) Tips::Hook(std::string("nudge:") + what);
  world.nudges++;
  world.nudge = what;
  world.sinceNudge = 0;
}

void CompanionState::WalkStraightTo(V3 pos, float yaw, float speed) {
  if (KeepsPlaySpotFromIntention("an intention's straight walk")) return;
  motion.WalkStraight({pos, yaw}, speed);
  world.sinceLastMove = 0;
}

void CompanionState::Face(Expression e, float weight, float seconds) {
  if (e == Expression::Neutral) {
    faceHeld = false, moodFaceTimer = 0, restSet = false;
    return;
  }
  face.Set(e, weight, e == Expression::Cry ? 1.2f : 0.35f);
  faceHeld = true;
  restSet = false;
  faceTimer = seconds > 0 ? seconds : 1e9f;
  if (e == Expression::Neutral) faceHeld = false;
  if (Singing::Now()) return;
  if (e == Expression::Yawn) Voice::Play(Voice::Sound::Yawn);
  else if (weight >= 0.6f && (e == Expression::Surprised || e == Expression::Scared)) Voice::Play(Voice::Sound::Gasp);
  else if (weight >= 0.6f && e == Expression::Sleepy) Voice::Play(Voice::Sound::Sigh);
  else if (weight >= 0.6f && e == Expression::Shy) Voice::Play(Voice::Sound::Shy);
  else if (weight >= 0.6f && (e == Expression::Sad || e == Expression::Cry)) Voice::Play(Voice::Sound::Sad);
}

void CompanionState::LookAt(V3 world, float seconds) {
  gaze.LookAt(world, seconds);
  LogLook("a look", seconds);
}

void CompanionState::LookAtPlayer(float seconds) {
  gaze.LookAtPlayer(seconds);
  LogLook("player", seconds);
}

void CompanionState::ResetLook(char const* why) {
  gaze.WindDown();
  tiltTimer = std::min(tiltTimer, 0.4f);
  if (lookLog.from != why) ((void)0);
  lookLog.from = why;
}

void CompanionState::LogLook(char const* what, float seconds) {
  std::string who = brain.CurrentId();
  float now = UnityEngine::Time::get_realtimeSinceStartup();
  if (seconds < 1.5f || (who == lookLog.from && now - lookLog.at < 30)) return void(lookLog.quiet++);
  lookLog = {who, what, now, 0};
}

void CompanionState::WatchHead(float dt) {
  V3 f = rot(qmul(gaze.HeadLocal(), euler(tiltPitchNow, 0, tiltRollNow)), v3(0, 0, 1));
  float off = std::acos(std::clamp(f.z, -1.0f, 1.0f)) * RAD;
  turnedFor = off > 40 ? turnedFor + dt : 0;
  turnedLog -= dt;
  if (turnedFor < 6 || turnedLog > 0) return;
  turnedLog = 30;
}

void CompanionState::FacePart(FaceChannel c, Expression e, float weight, float seconds) {
  face.SetChannel(c, e, weight, seconds);
}

void CompanionState::Say(std::string const& what) {
  said = what;
  saidTimer = 4;
  bubble.Show(what);
  if (!Singing::Now()) Voice::FromLine(what);
}
void CompanionState::SayVoiced(std::string const& what, std::string const& soundFrom) {
  said = what;
  saidTimer = 4;
  bubble.Show(what);
  if (!Singing::Now()) Voice::FromLine(soundFrom);
}
void CompanionState::SayWithSound(std::string const& what, int sound) {
  said = what;
  saidTimer = 4;
  bubble.Show(what);
  if (!Singing::Now()) Voice::PlayForLine((Voice::Sound)sound);
}

void CompanionState::AnimSpeed(float speed) {
  motion.NoteClipSpeed(speed);
  if (body) body->SetSpeed(speed);
}

void CompanionState::WalkTo(V3 pos, float yawDeg) {
  if (KeepsPlaySpotFromIntention("an intention's walk")) return;
  motion.SetMinRadius(world.context == GameContext::Song ? 2.0f : 0.5f);
  motion.WalkTo({OffSofa(pos), yawDeg});
  world.sinceLastMove = 0;
}

void CompanionState::PointAt(bool right, V3 target, float weight) {
  pointRight = right;
  pointTarget = target;
  pointWant = clamp01(weight);
  pointFresh = 0.2f;
}

void CompanionState::MoveHand(bool right, V3 to, float weight, float fist) {
  auto& h = movedHand[right ? 1 : 0];
  h.to = to, h.want = weight, h.fist = fist, h.fresh = 0.15f;
}

void CompanionState::TouchWith(bool right, V3 world, float weight) {
  V3 l, r;
  if (!body || !body->ShoulderPosition(false, l) || !body->ShoulderPosition(true, r)) return;
  V3 from = right ? r : l, mid = lerp(l, r, 0.5f), side = norm(flat(sub(r, l))), ahead = v3(-side.z, 0, side.x);
  V3 d = sub(sub(world, mul(norm(sub(world, from)), 0.13f)), mid);
  MoveHand(right, v3(dot(d, side), d.y, dot(d, ahead)), weight, -0.35f);
}

bool CompanionState::OwnChin(V3& out, Q& face) const {
  V3 lips;
  if (!body || !body->Lips(lips, face)) return false;
  out = add(lips, rot(face, v3(0, -0.035f, -0.005f)));
  return true;
}

void CompanionState::HandAt(bool right, V3 wrist, float weight, float fist) {
  V3 l, r;
  if (!body || !body->ShoulderPosition(false, l) || !body->ShoulderPosition(true, r)) return;
  V3 mid = lerp(l, r, 0.5f), side = norm(flat(sub(r, l))), ahead = v3(-side.z, 0, side.x), d = sub(wrist, mid);
  MoveHand(right, v3(dot(d, side), d.y, dot(d, ahead)), weight, fist);
}

void CompanionState::GameHands(bool fistRight, float lift, float show, int shape, float weight) {
  auto& g = gameHands;
  g.right = fistRight, g.lift = lift, g.show = show, g.shape = shape, g.want = weight, g.fresh = 0.2f;
}

void CompanionState::GameCount(int fingers, float bob, float weight) {
  auto& g = gameHands;
  g.count = std::clamp(fingers, 1, 3), g.bob = clamp01(bob), g.countWant = clamp01(weight), g.countFresh = 0.2f;
}

void CompanionState::UpdateGameHands(float dt) {
  auto& g = gameHands;
  g.fresh -= dt;
  bool taken = SaberPlayDriver::ArmBusy() || HandOver::ArmBusy() || HighFive::ArmBusy() || holdingWith >= 0;
  g.now += ((g.fresh > 0 && !taken ? g.want : 0) - g.now) * damp(taken ? 18 : 10, dt);
  g.countFresh -= dt;
  g.countNow += ((g.countFresh > 0 && g.fresh > 0 && !taken ? g.countWant : 0) - g.countNow) * damp(taken ? 18 : 9, dt);
  g.pumpFresh -= dt;
  if (g.pumpFresh <= 0) g.dip *= 1 - damp(8, dt), g.twist *= 1 - damp(8, dt);
  if (g.now > 0.01f && (g.dip > 0.005f || g.twist > 0.005f)) body->ApplyPump(g.right, g.dip * g.now, g.twist * g.now);
  V3 shoulder[2];
  if (g.now <= 0.01f || !body->ShoulderPosition(!g.right, shoulder[0]) || !body->ShoulderPosition(g.right, shoulder[1])) return;
  V3 toYou = flat(sub(lastPlayerHead, shoulder[1]));
  toYou = len(toYou) > 0.05f ? norm(toYou) : V3(rot(self->get_rotation(), v3(0, 0, 1)));
  V3 out = v3(toYou.z, 0, -toYou.x);
  float fistSide = g.right ? 1.0f : -1.0f;
  V3 palm = add(shoulder[1], add(v3(0, -0.30f, 0), add(mul(toYou, 0.27f), mul(out, 0.07f * fistSide))));
  float c = g.countNow;
  if (c > 0.01f) {
    float side = g.right ? -1.0f : 1.0f;
    V3 up = add(shoulder[0], add(v3(0, 0.13f + 0.035f * g.bob, 0), add(mul(toYou, 0.26f), mul(out, 0.05f * side))));
    body->ApplyReach(!g.right, up, c);
    body->FacePalm(!g.right, toYou, norm(add(v3(0, 1, 0), mul(toYou, 0.15f))), c);
    body->HandShape(!g.right, Rps::CountShape(g.count), c);
  }
  V3 target = add(palm, add(v3(0, 0.07f + g.lift + 0.06f * g.show, 0), mul(toYou, 0.12f * g.show)));
  body->ApplyReachBent(g.right, target, add(add(v3(0, -1, 0), mul(out, 0.5f * fistSide)), mul(toYou, -0.4f)), g.now);
  V3 inward = mul(out, -fistSide), toEyes = norm(sub(lastPlayerHead, target));
  V3 away = norm(sub(v3(0, -1, 0), mul(toEyes, 0.8f)));
  V3 facing = g.shape == Rps::Paper || g.shape == Rps::Scissors ? norm(lerp(inward, away, g.show)) : inward;
  body->FacePalm(g.right, facing, norm(add(toYou, v3(0, 0.3f * g.show - 0.2f * (1 - g.show), 0))), g.now);
  if (g.shape == Rps::Paper) body->OpenHand(g.right, g.now, 0.1f);
  else body->HandShape(g.right, g.shape, g.now);
}

void CompanionState::HoldOutHand(bool right, V3 towards, float weight) {
  auto& h = holdOut[right ? 1 : 0];
  h.to = towards, h.want = weight, h.fresh = 0.2f;
}

void CompanionState::HeadTilt(float pitchDeg, float rollDeg, float seconds) {
  tiltPitch = pitchDeg;
  tiltRoll = rollDeg;
  tiltTimer = seconds;
}
}
