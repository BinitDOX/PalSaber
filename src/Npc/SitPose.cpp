#include "Npc/SitPose.hpp"

#include <algorithm>
#include <cmath>

#include "UnityEngine/Animator.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HumanBodyBones.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::SitPose {
using namespace M;
using UnityEngine::HumanBodyBones;
using UnityEngine::Transform;
namespace {
enum B { Hips, Spine, Chest, Neck, Head, LThigh, RThigh, LShin, RShin, LFoot, RFoot, kBones };
SafePtrUnity<Transform> bone[kBones];
SafePtrUnity<UnityEngine::GameObject> boneModel;
bool bonesOk = false;
SafePtrUnity<UnityEngine::GameObject> failedModel;

Pose want;
float wantUntil = -1, wantedAt = -1e9f, upAt = 0;
struct Now {
  float slouch = 0, stretch = 0, cross = 0, knee = 0, swing = 0, lap = 0, back = 0, lean = 0, breath = 0;
  bool rightOver = true;
} cur;
float breathT = 0, swingT = 0, leanSide = 1, backSide = 1, keepNow = 1;

constexpr float kKneeLift = -22, kKneeAcross = 20, kKneeUnder = 5, kKneeShin = 14;
constexpr float kSwingCycle = 1.5f, kSwingFwd = 26, kSwingBack = 6;

float Now_() { return UnityEngine::Time::get_realtimeSinceStartup(); }
float Ease(float v, float to, float tauIn, float tauOut, float dt) { return v + (to - v) * (1 - std::exp(-dt / (to > v ? tauIn : tauOut))); }

bool FindBones(Body& body) {
  auto model = body.Model();
  if (!model) return bonesOk = false;
  if (bonesOk && boneModel && boneModel.ptr() == model) {
    for (auto& b : bone)
      if (!b) return bonesOk = false;
    return true;
  }
  if (failedModel && failedModel.ptr() == model) return false;
  boneModel = model;
  auto anim = model->GetComponentInChildren<UnityEngine::Animator*>(true);
  HumanBodyBones const ids[kBones] = {HumanBodyBones::Hips,          HumanBodyBones::Spine,        HumanBodyBones::Chest,
                                      HumanBodyBones::Neck,          HumanBodyBones::Head,         HumanBodyBones::LeftUpperLeg,
                                      HumanBodyBones::RightUpperLeg, HumanBodyBones::LeftLowerLeg, HumanBodyBones::RightLowerLeg,
                                      HumanBodyBones::LeftFoot,      HumanBodyBones::RightFoot};
  bonesOk = anim != nullptr;
  for (int i = 0; i < kBones && bonesOk; i++) bone[i] = anim->GetBoneTransform(ids[i]);
  if (bonesOk) {
    if (!bone[Chest]) bone[Chest] = bone[Spine].ptr();
    if (!bone[Neck] && bone[Head]) bone[Neck] = bone[Head]->get_parent();
    for (auto& b : bone)
      if (!b) bonesOk = false;
  }
  if (!bonesOk) failedModel = model;
  return bonesOk;
}

void Turn(int b, V3 axis, float deg) {
  if (std::fabs(deg) < 0.01f) return;
  bone[b]->set_rotation(qmul(Q::AngleAxis(deg, axis), bone[b]->get_rotation()));
}
}

void Want(Pose const& p) {
  want = p;
  wantUntil = Now_() + 0.25f;
  wantedAt = Now_();
}
void Hold() {
  if (!Active() && Now_() - wantedAt > 1) {
    want = {};
    want.slouch = 0, want.legs = Legs::AsClip, want.hands = Hands::AsClip, want.breath = 0;
  }
  wantUntil = Now_() + 0.25f;
}
float SinceUp() { return Now_() - upAt; }
bool Active() { return cur.slouch + cur.stretch + cur.cross + cur.knee + cur.swing + cur.lap + cur.back + cur.lean + cur.breath > 0.05f; }
bool LegsOff() { return cur.stretch + cur.cross + cur.knee + cur.swing < 0.01f; }
float Leaning() { return cur.lean; }
bool YouOnHerRight() { return leanSide > 0; }

void LateUpdate(Body& body, bool seated, bool handsFree, V3 playerHead, V3 playerFwd, float dt) {
  if (!seated) upAt = Now_();
  bool on = seated && Now_() < wantUntil;
  if (!on && !Active()) return;
  Guard("SitPose", [&] {
    if (!FindBones(body) || !body.Root()) return;
    auto root = body.Root();
    Q bodyQ = root->get_rotation();
    V3 right = rot(bodyQ, v3(1, 0, 0)), up = v3(0, 1, 0), fwd = rot(bodyQ, v3(0, 0, 1));
    V3 hips = bone[Hips]->get_position();
    float in = 1.8f, out = seated ? 0.7f : 0.35f, legsOut = seated ? out : 0.12f;
    cur.slouch = Ease(cur.slouch, on ? want.slouch : 0, in, out, dt);
    cur.stretch = Ease(cur.stretch, on && want.legs == Legs::Stretched ? 1.0f : 0.0f, in, legsOut, dt);
    if (cur.cross < 0.01f && cur.knee < 0.01f) cur.rightOver = want.rightOver;
    cur.cross = Ease(cur.cross, on && want.legs == Legs::AnklesCrossed && cur.rightOver == want.rightOver ? 1.0f : 0.0f, in, legsOut, dt);
    cur.knee = Ease(cur.knee, on && want.legs == Legs::KneeOver && cur.rightOver == want.rightOver ? 1.0f : 0.0f, in, legsOut, dt);
    cur.swing = Ease(cur.swing, on && want.legs == Legs::Swing ? 1.0f : 0.0f, 1.0f, legsOut, dt);
    cur.lap = Ease(cur.lap, on && handsFree && want.hands != Hands::AsClip ? 1.0f : 0.0f, in, handsFree ? out : 0.25f, dt);
    cur.back = Ease(cur.back, on && handsFree && want.hands == Hands::ArmOnBack ? 1.0f : 0.0f, in, handsFree ? out : 0.25f, dt);
    if (cur.back < 0.01f) backSide = -leanSide;
    cur.breath = Ease(cur.breath, on ? want.breath : 0, in, out, dt);

    V3 toYou = sub(flat(playerHead), flat(hips));
    float near = len(toYou);
    leanSide = dot(toYou, right) >= 0 ? 1.0f : -1.0f;
    bool canLean = on && want.lean && near < 1.6f && near > 0.2f && playerHead.y > hips.y + 0.25f;
    cur.lean = Ease(cur.lean, canLean ? 1.0f : 0.0f, 2.5f, seated ? 1.4f : 0.35f, dt);

    Q thighs[2] = {bone[LThigh]->get_rotation(), bone[RThigh]->get_rotation()};
    float s = cur.slouch;
    if (s > 0.001f) {
      bone[Hips]->set_position(add(hips, add(mul(fwd, 0.05f * s), mul(up, -0.012f * s))));
      Turn(Hips, right, -11 * s);
      bone[LThigh]->set_rotation(thighs[0]), bone[RThigh]->set_rotation(thighs[1]);
      Turn(Spine, right, 5 * s);
      Turn(Chest, right, 6 * s);
      Turn(Neck, right, 2 * s);
    }
    breathT += dt;
    if (cur.breath > 0.001f) Turn(Chest, right, -1.6f * cur.breath * std::sin(breathT * 2 * PI / 5.5f));
    if (cur.lean > 0.001f) {
      V3 shoulder = add(add(playerHead, v3(0, -0.22f, 0)), mul(norm(sub(flat(hips), flat(playerHead))), 0.16f));
      V3 from = bone[Spine]->get_position();
      V3 headAt = add(bone[Head]->get_position(), v3(0, 0.08f, 0));
      V3 h = sub(headAt, from), t = sub(shoulder, from);
      V3 axis = v3(h.y * t.z - h.z * t.y, h.z * t.x - h.x * t.z, h.x * t.y - h.y * t.x);
      float ang = std::acos(std::clamp(dot(norm(h), norm(t)), -1.0f, 1.0f)) * RAD;
      ang = std::min(ang, 20.0f);
      Q test = Q::AngleAxis(ang, norm(axis));
      V3 after = add(from, rot(test, h));
      float gap = len(sub(after, playerHead));
      V3 seen = sub(after, playerHead);
      float inView = len(seen) > 0.01f ? dot(norm(flat(playerFwd)), norm(flat(seen))) : 0;
      float keep = std::clamp((gap - 0.22f) / 0.1f, 0.0f, 1.0f) * (1 - std::clamp((inView - 0.35f) / 0.3f, 0.0f, 1.0f));
      keepNow = Ease(keepNow, keep, 0.5f, 0.35f, dt);
      ang *= keepNow * cur.lean;
      if (len(axis) > 1e-5f && ang > 0.05f) {
        Turn(Spine, norm(axis), ang * 0.45f);
        Turn(Chest, norm(axis), ang * 0.55f);
      }
    }
    float st = cur.stretch, cr = cur.cross, kn = cur.knee, sw = cur.swing;
    swingT += dt;
    if (st > 0.001f || cr > 0.001f || kn > 0.001f || sw > 0.001f) {
      for (int i = 0; i < 2; i++) {
        int thigh = i ? RThigh : LThigh, shin = i ? RShin : LShin, foot = i ? RFoot : LFoot;
        Q sole = bone[foot]->get_rotation();
        bool top = (i == 1) == cur.rightOver;
        Turn(thigh, right, 7 * st + 4 * cr);
        Turn(shin, right, -34 * st - (top ? 30.0f : 22.0f) * cr);
        Turn(shin, fwd, (i ? -15.0f : 15.0f) * cr);
        float mid = i ? -1.0f : 1.0f;
        if (kn > 0.001f) {
          Turn(thigh, right, (top ? kKneeLift : 0.0f) * kn);
          Turn(thigh, up, mid * (top ? kKneeAcross : kKneeUnder) * kn);
          if (top) Turn(shin, right, kKneeShin * kn);
        }
        float swingNow = std::sin(swingT * 2 * PI / kSwingCycle + (i ? PI : 0.0f));
        if (sw > 0.001f) {
          Turn(thigh, right, -3 * sw);
          Turn(shin, right, (-kSwingFwd * 0.5f * (1 + swingNow) + kSwingBack * 0.5f * (1 - swingNow)) * sw);
        }
        float toes = 15 * st + 8 * cr + (top ? 22.0f : 0.0f) * kn + 12 * sw;
        bone[foot]->set_rotation(qmul(Q::AngleAxis(toes, right), sole));
      }
    }
    if (cur.lap > 0.001f) {
      V3 h2 = bone[Hips]->get_position();
      for (int i = 0; i < 2; i++) {
        float side = i ? 1.0f : -1.0f;
        bool onBack = side == backSide && cur.back > 0.001f;
        V3 lap = add(add(h2, mul(fwd, 0.21f)), add(mul(up, 0.04f), mul(right, side * 0.06f)));
        V3 target = lap;
        float w = cur.lap;
        if (onBack) target = lerp(lap, add(add(h2, mul(right, side * 0.40f)), add(mul(up, 0.30f), mul(fwd, -0.14f))), cur.back);
        V3 elbow = norm(add(mul(right, side * 0.7f), add(mul(up, -0.6f), mul(fwd, -0.2f))));
        body.ApplyReachBent(i == 1, target, elbow, w * 0.9f);
        body.OpenHand(i == 1, w * 0.6f, 1);
      }
    }
  });
}
}
