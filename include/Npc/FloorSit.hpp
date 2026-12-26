#pragma once
#include <cmath>

#include "Npc/Body.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::FloorSit {
enum class Way { Cross, Hug, Back };
struct Pose {
  Way way = Way::Hug;
  float down = 1, legs = 1, settle = 1, arms = 1, lean = 0;
  float nestle = 0;
  float swing = 0, swingPhase = 0;
};
inline float SwingOf(Pose const& p, bool right) {
  float s = std::sin(p.swingPhase + (right ? M::PI : 0.0f));
  return p.swing * (s > 0 ? s * s : 0.0f);
}
constexpr float kNestleGap = 0.30f, kNestleSoft = 0.12f, kNestleView = 0.25f, kNestleMost = 16;

constexpr float kDownSpeed = 0.6f, kUpSpeed = 0.6f;
constexpr float kSettle = 1.6f, kGather = 1.2f;

constexpr float kLeg = 0.80f;
struct Shape {
  M::V3 hips;
  float lean;
  M::V3 footL, poleL;
  M::V3 handL, elbowL;
  float handW;
  M::V3 toeL;
};
inline Shape Landing() {
  using M::v3;
  return {v3(0, .12f, -.06f), 0, v3(-.11f, .10f, .30f), v3(-.15f, 1, .7f), v3(0, 0, 0), v3(-1, 0, 0), 0, v3(0, -.5f, 1)};
}
inline Shape ShapeOf(Way w) {
  using M::v3;
  switch (w) {
    case Way::Cross: return {v3(0, .13f, .02f), 4, v3(.10f, .095f, .23f), v3(-1, .30f, .50f), v3(-.045f, .225f, .20f), v3(-1, -.35f, -.1f), 1, v3(1, .05f, .35f)};
    case Way::Hug: return {v3(0, .12f, -.06f), -16, v3(-.06f, .10f, .26f), v3(0, 1, .7f), v3(-.03f, .27f, .25f), v3(-1, -.3f, 0), 1, v3(0, -.5f, 1)};
    default: return {v3(0, .12f, .02f), 16, v3(-.05f, .09f, .70f), v3(.12f, 1, .25f), v3(-.23f, .03f, -.24f), v3(-.6f, 0, -1), 1, v3(-.25f, .6f, 1)};
  }
}
inline M::V3 Mirror(M::V3 v) { return M::v3(-v.x, v.y, v.z); }
inline M::V3 FootR(Way w) {
  M::V3 f = Mirror(ShapeOf(w).footL);
  return w == Way::Cross ? M::add(f, M::v3(0, .02f, .10f)) : f;
}
inline M::V3 FootNow(Way w, bool right, float settle) {
  M::V3 land = Landing().footL, way = ShapeOf(w).footL;
  if (right) land = Mirror(land), way = FootR(w);
  M::V3 f = M::lerp(land, way, settle);
  if (settle > 0 && settle < 1) f.y += 0.06f * std::sin(M::PI * settle);
  return f;
}

struct Limbs {
  M::V3 hips, foot[2], knee[2], toe[2], hand[2], elbow[2];
  float lean = 0, handW = 0;
};
inline Limbs LimbsOf(Pose const& p) {
  using M::v3;
  Shape sh = ShapeOf(p.way), land = Landing();
  Limbs l;
  l.hips = M::lerp(land.hips, sh.hips, p.settle);
  l.lean = sh.lean * p.settle * p.arms + p.lean, l.handW = sh.handW * p.arms;
  for (int i : {0, 1}) {
    bool r = i == 1;
    auto side = [&](M::V3 v) { return r ? Mirror(v) : v; };
    l.foot[i] = FootNow(p.way, r, p.settle), l.knee[i] = M::lerp(side(land.poleL), side(sh.poleL), p.settle);
    if (float k = SwingOf(p, r); k > 0.001f) l.foot[i] = M::add(l.foot[i], v3(0, 0.07f * k, -0.22f * k)), l.knee[i] = M::add(l.knee[i], v3(0, 0.6f * k, 0));
    l.toe[i] = M::norm(M::lerp(M::norm(land.toeL), M::norm(side(sh.toeL)), p.settle));
    l.hand[i] = side(sh.handL), l.elbow[i] = side(sh.elbowL);
  }
  return l;
}

inline float Step(float u, float a, float b) { return M::smoothstep((u - a) / (b - a)); }
inline Pose Down(float u, Way w) { return {w, Step(u, .4f, 1), Step(u, .05f, .3f), 0, 0, -18 * std::sin(M::PI * Step(u, .35f, 1)), 0}; }
inline Pose Settle(float u, Way w) { return {w, 1, 1, M::smoothstep(u), M::smoothstep(u), 0, 0}; }
inline Pose Gather(float u, Way w) { return {w, 1, 1, 1 - M::smoothstep(u), 1 - M::smoothstep(u), 0, 0}; }
inline Pose Up(float u, Way w) { return {w, 1 - Step(u, 0, .55f), 1 - Step(u, .6f, .95f), 0, 0, -10 * std::sin(M::PI * Step(u, 0, .7f)), 0}; }

void Want(Pose const& p);
void Release();
bool Active();
bool Sitting();
void AskUp(char const* why);
char const* TakeAskUp();
struct CallTo {
  M::V3 you, facing, at;
};
void Call(CallTo const& c);
void ForgetCall();
bool TakeCall(CallTo& c);
inline bool leaving = false;
void Drop();

constexpr float kYouLow = 0.95f, kYouUp = 1.15f, kYouSettle = 4;
void WatchYou(M::V3 head, M::V3 forward, float floorY, float dt);
void ForgetYou();
bool YouSitting();
bool YouOnFloor();
float SitRoll();
float YouHeight();
float YouStanding();
float FloorLine();
bool YouUp();
M::V3 YouSatAt();
M::V3 YouFacing();
float YouMoving();
float YouTurning();
void LateUpdate(Body& body, UnityEngine::Transform* root, float dt);
}
