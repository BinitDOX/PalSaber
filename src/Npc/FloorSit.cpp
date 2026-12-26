#include "Npc/FloorSit.hpp"
#include "Npc/StandHeight.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "UnityEngine/Animator.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HumanBodyBones.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Rng.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::FloorSit {
using namespace M;
using UnityEngine::HumanBodyBones;
using UnityEngine::Transform;
namespace {
enum B { Hips, Spine, Chest, Head, LThigh, RThigh, LShin, RShin, LFoot, RFoot, LToes, RToes, LArm, RArm, LFore, RFore, LHand, RHand, kBones };
SafePtrUnity<Transform> bone[kBones];
SafePtrUnity<UnityEngine::GameObject> boneModel, failedModel;
bool bonesOk = false;

Pose want, shown;
float wantedAt = -1e9f, fade = 0;
bool held = false;
char const* askUp = nullptr;
CallTo call{};
bool called = false;
float youLowFor = 0, youUpFor = 0;
bool youSit = false;
float youSatH = 0, youH = 1.6f, youRoll = 1;
V3 youAnchor{0, 0, 0}, youAt{0, 0, 0}, youFwd{0, 0, 1}, youLast{0, 0, 0};
float youSpeed = 0, youTurn = 0, nestleKeep = 1, frameDt = 1 / 72.0f;
V3 youFwdNow{0, 0, 1};
FloorSitMath::StandHeight standing;
bool loggedStand = false;

constexpr float kLetGo = 0.35f;
constexpr float kForget = 20;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }

bool FindBones(Body& body) {
  auto model = body.Model();
  if (!model) return bonesOk = false;
  if (bonesOk && boneModel && boneModel.ptr() == model) {
    for (int i = 0; i < kBones; i++)
      if (!bone[i] && i != LToes && i != RToes) return bonesOk = false;
    return true;
  }
  if (failedModel && failedModel.ptr() == model) return false;
  boneModel = model;
  auto anim = model->GetComponentInChildren<UnityEngine::Animator*>(true);
  HumanBodyBones const ids[kBones] = {HumanBodyBones::Hips,         HumanBodyBones::Spine,         HumanBodyBones::Chest,
                                      HumanBodyBones::Head,
                                      HumanBodyBones::LeftUpperLeg, HumanBodyBones::RightUpperLeg, HumanBodyBones::LeftLowerLeg,
                                      HumanBodyBones::RightLowerLeg, HumanBodyBones::LeftFoot,     HumanBodyBones::RightFoot,
                                      HumanBodyBones::LeftToes,     HumanBodyBones::RightToes,     HumanBodyBones::LeftUpperArm,
                                      HumanBodyBones::RightUpperArm, HumanBodyBones::LeftLowerArm, HumanBodyBones::RightLowerArm,
                                      HumanBodyBones::LeftHand,     HumanBodyBones::RightHand};
  bonesOk = anim != nullptr;
  for (int i = 0; i < kBones && bonesOk; i++) bone[i] = anim->GetBoneTransform(ids[i]);
  if (bonesOk) {
    if (!bone[Chest]) bone[Chest] = bone[Spine].ptr();
    for (int i = 0; i < kBones; i++)
      if (!bone[i] && i != LToes && i != RToes) bonesOk = false;
  }
  if (!bonesOk) failedModel = model;
  return bonesOk;
}

V3 Pos(int b) { return bone[b]->get_position(); }
void Aim(int b, V3 from, V3 to, float w) {
  if (w <= 0 || len(from) < 1e-5f || len(to) < 1e-5f) return;
  Q turn = Q::FromToRotation(from, to);
  bone[b]->set_rotation(qmul(w >= 1 ? turn : slerp(Q(0, 0, 0, 1), turn, w), bone[b]->get_rotation()));
}
void TwoBone(int a, int b, int c, V3 t, V3 pole, float w) {
  if (w <= 0) return;
  V3 A = Pos(a);
  float la = len(sub(Pos(b), A)), lb = len(sub(Pos(c), Pos(b)));
  V3 to = sub(t, A);
  float d = clamp(len(to), 1e-3f, (la + lb) * 0.999f);
  V3 n = norm(to), p = sub(pole, mul(n, dot(pole, n)));
  if (len(p) < 1e-3f) p = v3(n.z, 0, -n.x);
  if (len(p) < 1e-3f) p = v3(1, 0, 0);
  p = norm(p);
  float x = (la * la - lb * lb + d * d) / (2 * d), h = std::sqrt(std::max(0.0f, la * la - x * x));
  V3 knee = add(A, add(mul(n, x), mul(p, h))), end = add(A, mul(n, d));
  Aim(a, sub(Pos(b), A), sub(knee, A), w);
  Aim(b, sub(Pos(c), Pos(b)), sub(end, Pos(b)), w);
}
void TurnAbout(int b, V3 axis, float deg) {
  if (std::fabs(deg) < 0.01f) return;
  bone[b]->set_rotation(qmul(Q::AngleAxis(deg, axis), bone[b]->get_rotation()));
}

void Apply(Pose const& ps, float f, Transform* root) {
  V3 R = root->get_right(), U = v3(0, 1, 0), F = flat(root->get_forward()), O = root->get_position();
  F = norm(F), R = norm(sub(R, mul(U, dot(R, U))));
  float leg = len(sub(Pos(LShin), Pos(LThigh))) + len(sub(Pos(LFoot), Pos(LShin)));
  float s = leg / kLeg;
  auto P = [&](V3 v) { return add(O, add(mul(R, v.x * s), add(mul(U, v.y > .2f ? v.y * s : v.y), mul(F, v.z * s)))); };
  auto D = [&](V3 v) { return norm(add(mul(R, v.x), add(mul(U, v.y), mul(F, v.z)))); };
  Limbs l = LimbsOf(ps);
  bone[Hips]->set_position(lerp(Pos(Hips), P(l.hips), ps.down * f));
  float lean = l.lean * f;
  bool chest = bone[Chest].ptr() != bone[Spine].ptr();
  TurnAbout(Spine, R, -lean * (chest ? 0.6f : 1.0f));
  if (chest) TurnAbout(Chest, R, -lean * 0.4f);
  if (ps.nestle * f > 0.001f && len(youLast) > 0.01f) {
    V3 you = youLast;
    V3 shoulder = add(add(you, v3(0, -0.25f, 0)), mul(norm(sub(flat(Pos(Hips)), flat(you))), 0.18f));
    V3 from = Pos(Spine), headAt = add(Pos(Head), v3(0, 0.08f, 0));
    V3 h = sub(headAt, from), tt = sub(shoulder, from);
    V3 axis = v3(h.y * tt.z - h.z * tt.y, h.z * tt.x - h.x * tt.z, h.x * tt.y - h.y * tt.x);
    float ang = std::min(std::acos(std::clamp(dot(norm(h), norm(tt)), -1.0f, 1.0f)) * RAD, kNestleMost);
    if (len(axis) > 1e-5f) {
      V3 after = add(from, rot(Q::AngleAxis(ang, norm(axis)), h)), seen = sub(after, you);
      float inView = len(flat(seen)) > 0.01f ? dot(norm(flat(youFwdNow)), norm(flat(seen))) : 1;
      float keep = std::clamp((len(seen) - kNestleGap) / kNestleSoft, 0.0f, 1.0f) * (1 - std::clamp((inView - kNestleView) / 0.3f, 0.0f, 1.0f));
      nestleKeep += (keep - nestleKeep) * (1 - std::exp(-frameDt / (keep < nestleKeep ? 0.35f : 0.5f)));
      ang *= nestleKeep * ps.nestle * f;
      if (ang > 0.05f) {
        TurnAbout(Spine, norm(axis), ang * (chest ? 0.45f : 1.0f));
        if (chest) TurnAbout(Chest, norm(axis), ang * 0.55f);
      }
    }
  }
  for (bool right : {false, true}) {
    TwoBone(right ? RThigh : LThigh, right ? RShin : LShin, right ? RFoot : LFoot, P(l.foot[right]), D(l.knee[right]), ps.legs * f);
    int foot = right ? RFoot : LFoot, toe = right ? RToes : LToes;
    if (bone[toe]) Aim(foot, sub(Pos(toe), Pos(foot)), D(l.toe[right]), ps.legs * f);
  }
  for (bool right : {false, true}) {
    float hw = l.handW * f;
    if (hw <= 0) continue;
    V3 at = P(l.hand[right]);
    TwoBone(right ? RArm : LArm, right ? RFore : LFore, right ? RHand : LHand, at, D(l.elbow[right]), hw);
  }
}
}

void Want(Pose const& p) { want = p, wantedAt = Now(), held = true; }
void Release() { held = false; }
bool Active() { return held || fade > 0.001f; }
bool Sitting() { return held; }
void AskUp(char const* why) {
  if (held) askUp = why;
}
char const* TakeAskUp() { return std::exchange(askUp, nullptr); }
void Call(CallTo const& c) { call = c, called = true; }
void ForgetCall() { called = false; }
void Drop() { held = called = leaving = false, fade = 0; }
bool TakeCall(CallTo& c) { return c = call, std::exchange(called, false); }

void WatchYou(V3 head, V3 forward, float floorY, float dt) {
  if (dt <= 0) return;
  float v = len(sub(head, youLast)) / dt;
  youLast = head;
  {
    V3 f = len(forward) > 0.1f ? norm(forward) : youFwdNow;
    float turn = std::acos(std::clamp(dot(f, youFwdNow), -1.0f, 1.0f)) * RAD / dt;
    youFwdNow = f;
    youTurn += (std::min(turn, 400.0f) - youTurn) * damp(6, dt);
  }
  youSpeed += (std::min(v, 3.0f) - youSpeed) * damp(4, dt);
  float h = head.y - floorY;
  youH = h;
  if (!youSit) standing.Sample(h, dt);
  if (standing.Have() && !loggedStand) {
    loggedStand = true;
  }
  float lowLine = standing.Have() ? standing.SitLine() : kYouLow, upLine = standing.Have() ? standing.UpLine() : kYouUp;
  bool low = h < lowLine, still = youSpeed < 0.3f && len(sub(head, youAnchor)) < 0.3f;
  if (!low || !still) youAnchor = head, youLowFor = 0;
  else youLowFor += dt;
  youUpFor = h > upLine ? youUpFor + dt : 0;
  if (!youSit && youLowFor >= kYouSettle) {
    youSit = true, youAt = head, youSatH = h, youRoll = Rng::Range(0, 1);
    V3 f = flat(forward);
    youFwd = len(f) > 0.1f ? norm(f) : v3(0, 0, 1);
  } else if (youSit && youUpFor >= 1) {
    youSit = false;
  }
}
void ForgetYou() {
  youSit = false, youLowFor = youUpFor = 0, youSpeed = 0;
}
bool YouSitting() { return youSit; }
float YouStanding() { return standing.Have() ? standing.Standing() : 0.0f; }
float FloorLine() { return standing.Have() ? 0.6f * standing.Standing() : kYouLow; }
bool YouOnFloor() { return youSit && youSatH < FloorLine(); }
float SitRoll() { return youRoll; }
float YouHeight() { return youH; }
bool YouUp() { return youUpFor >= 1; }
V3 YouSatAt() { return youAt; }
V3 YouFacing() { return youFwd; }
float YouMoving() { return youSpeed; }
float YouTurning() { return youTurn; }

void LateUpdate(Body& body, Transform* root, float dt) {
  frameDt = std::clamp(dt, 0.001f, 0.1f);
  if (held && Now() - wantedAt > kForget) held = false, ((void)0);
  bool wanted = held;
  if (!wanted) askUp = nullptr;
  if (!wanted && fade <= 0) return;
  Guard("FloorSit", [&] {
    if (!root || !FindBones(body)) {
      fade = 0;
      return;
    }
    if (wanted) shown = want, fade = std::min(1.0f, fade + dt / kLetGo);
    else fade = std::max(0.0f, fade - dt / kLetGo);
    if (fade > 0) Apply(shown, smoothstep(fade), root);
  });
}
}
