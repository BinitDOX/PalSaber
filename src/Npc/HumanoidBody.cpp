#include <array>
#include "Core/Characters.hpp"
#include <cmath>
#include <unordered_map>
#include <string>
#include <vector>

#include "Npc/ArmGrip.hpp"
#include "Npc/Body.hpp"
#include "Npc/Content.hpp"
#include "Npc/FootLock.hpp"
#include "Npc/HandleGrip.hpp"
#include "Npc/PlayFeet.hpp"
#include "Npc/SpringBones.hpp"
#include "UnityEngine/AnimationClip.hpp"
#include "UnityEngine/Animator.hpp"
#include "UnityEngine/AnimatorStateInfo.hpp"
#include "UnityEngine/RuntimeAnimatorController.hpp"
#include "UnityEngine/AnimatorUpdateMode.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HumanBodyBones.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/SkinnedMeshRenderer.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/Bounds.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber {
using namespace M;
using UnityEngine::HumanBodyBones;
using UnityEngine::Transform;

namespace {
constexpr std::array kBlinkNames{"Blink", "blink", "Fcl_EYE_Close", "eye_close", "EyeClose", "Blink_Both",
                                 "まばたき", "blink_both", "Eye_Close", "eyes_closed"};
constexpr std::array kBlinkPair{"vrc.blink_left", "vrc.blink_right"};

constexpr float kSeatTop = 0.475f;
constexpr float kHipsAboveSeat = 0.10f;
constexpr float kHipsBackFromSeatCentre = 0.04f;
constexpr V3 kLieOffset{-0.010f, -0.016f, 0.199f};

constexpr float kMaxFootSpacing = 0.17f;
constexpr float kPlayFootSpacing = 0.26f;
constexpr float kBreathPitch = 0.5f;
constexpr float kFoldArmsOpen = 0.05f;
constexpr float kFoldArmsStackUp = 0.025f;
constexpr float kFoldArmsStackFwd = 0.02f;

class HumanoidBody : public Body {
 public:
  HumanoidBody(Transform* parent, UnityEngine::GameObject* characterPrefab, std::string const& name) {
    rootT = UnityEngine::GameObject::New_ctor("HumanoidBody")->get_transform();
    rootT->SetParent(parent, false);
    try {
      Build(characterPrefab, name);
    } catch (...) {
      UnityEngine::Object::Destroy(rootT->get_gameObject());
      throw;
    }
  }

  ~HumanoidBody() override {
    if (rootT) UnityEngine::Object::Destroy(rootT->get_gameObject());
  }

  Transform* Root() override { return rootT ? rootT.ptr() : nullptr; }
  Transform* HeadPivot() override { return head ? head.ptr() : nullptr; }
  bool Lips(V3& at, Q& face) override {
    if (!head) return false;
    face = qmul(head->get_rotation(), faceTurn);
    at = add(V3(head->get_position()), rot(face, lips));
    return true;
  }
  bool Eyes(V3& at) override {
    if (!eyeL || !eyeR) return false;
    at = lerp(eyeL->get_position(), eyeR->get_position(), 0.5f);
    return true;
  }
  UnityEngine::GameObject* Model() override { return character ? character->get_gameObject().ptr() : nullptr; }
  bool Alive() override { return rootT && character && animator && head && hips; }
  void SetVisible(bool v) override {
    if (rootT) rootT->get_gameObject()->SetActive(v);
    if (v) {
      if (animator && !state.empty()) animator->Play(state, 0, 0);
      springs.Reset();
    }
  }

  bool HasState(char const* s) const override {
    return animator && animator->HasState(0, UnityEngine::Animator::StringToHash(s));
  }
  void CrossFade(char const* s, float fade, float at) override {
    if (!HasState(s)) return;
    if (HasWalkBlend() && std::string_view(s) == "Walk_Loop") s = "Walk_Blend";
    if (!pausedState.empty()) {
      pausedState = s, pausedAt = -1, pausedFade = fade, pausedOffset = at;
      return;
    }
    state = s;
    if (fade <= 0) animator->Play(s, 0, 0);
    else animator->CrossFadeInFixedTime(s, fade, 0, at);
  }
  float StateLength(char const* s, float fallback) const override {
    auto it = clipLengths.find(s);
    float slow = !OwnPace(s) && (wantSpeed == 1 || OwnPace(state)) ? 1 - kHeavySlow * heavy : 1.0f;
    return (it != clipLengths.end() ? it->second : fallback) / slow;
  }
  void SetRun(bool on, float lean) override { running = on, runLean = on ? lean : 0; }
  void SetWalkForward(float f) override { walkFwd = std::clamp(f, -1.0f, 1.0f), walkFwdFresh = 0.2f; }
  void SetWalkTired(float t) override { walkTired = std::clamp(t, 0.0f, 1.0f); }
  float WalkClipSpeed() const override {
    if (!HasWalkBlend() || !animator) return 0.85f;
    static int const fwdId = UnityEngine::Animator::StringToHash("WalkFwd"), tiredId = UnityEngine::Animator::StringToHash("WalkTired");
    float f = std::clamp(animator->GetFloat(fwdId), -1.0f, 1.0f), t = std::clamp(animator->GetFloat(tiredId), 0.0f, 1.0f);
    float ahead = 0.80f + (0.79f - 0.80f) * t;
    return f < 0 ? ahead + (1.29f - ahead) * -f : ahead;
  }
  void SetHop(float lift) override {
    if (lift == hopLift && lift == 0) return;
    hopLift = std::clamp(lift, 0.0f, 0.1f);
    ApplySeatOffset();
  }
  bool HasWalkBlend() const {
    if (walkBlend < 0) walkBlend = HasState("Walk_Blend") ? 1 : 0;
    return walkBlend == 1;
  }
  void StepWalkBlend(float dt) {
    if (!HasWalkBlend() || !animator || dt <= 0) return;
    static int const fwdId = UnityEngine::Animator::StringToHash("WalkFwd"), tiredId = UnityEngine::Animator::StringToHash("WalkTired");
    float f = (walkFwdFresh -= dt) > 0 ? walkFwd : 1.0f;
    animator->SetFloat(fwdId, f, 0.15f, dt);
    animator->SetFloat(tiredId, walkTired, walkTired > 0 ? 0.6f : 0.1f, dt);
  }
  float RunClipSpeed() const override { return runClip; }
  char const* RunState() const override {
    if (runLoop < 0 && animator) runLoop = HasState("Run_Loop") ? 1 : 0;
    return runLoop == 1 ? "Run_Loop" : "Jog_Fwd_Loop";
  }
  void SetSpeed(float s) override {
    s = std::clamp(s, 0.25f, 2.5f);
    if (!pausedState.empty()) pausedSpeed = s;
    else wantSpeed = s, ApplySpeed();
  }
  void SetHeavy(float h) override { heavyWant = std::clamp(h, 0.0f, 1.0f); }
  float Slowed() const override { return 1 - kHeavySlow * heavy; }
  void ApplySpeed() {
    if (!animator) return;
    float s = pausedState.empty() ? wantSpeed : 1.0f;
    if (pausedState.empty() && wantSpeed == 1 && !OwnPace(state)) s *= 1 - kHeavySlow * heavy;
    s *= frameScale;
    if (s != speedSet) animator->set_speed(speedSet = s);
  }
  static bool OwnPace(std::string_view s) {
    for (auto p : {"Walk", "Run", "Jog", "Dance", "Sing", "Phone_", "Cheer_Out", "Cheer_In"})
      if (s.rfind(p, 0) == 0) return true;
    return s == "Sitting_Enter" || s == "Sitting_Exit" || s == "Nap_Down" || s == "Nap_Up";
  }
  void BeforeAnimate(float gameDt, float realDt) override {
    float step = pausedState.empty() && !realTime ? gameDt : realDt;
    frameScale = step > kLongFrame ? kLongFrame / step : 1.0f;
    heavy += (heavyWant - heavy) * std::min(1.0f, std::max(0.0f, step) / 1.5f);
    ApplySpeed();
  }
  bool HasUpper(char const* s) const override {
    if (!animator) return false;
    if (upperLayer == -2) upperLayer = animator->GetLayerIndex("UpperBody");
    if (upperLayer <= 0) return false;
    if (s != upperAsked) upperAsked = s, upperHas = animator->HasState(upperLayer, UnityEngine::Animator::StringToHash(s));
    return upperHas;
  }
  void UpperBody(char const* s, float weight) override {
    if (!s || !HasUpper(s)) {
      if (upperLayer > 0 && upperWeight != 0) animator->SetLayerWeight(upperLayer, upperWeight = 0);
      upperState.clear();
      return;
    }
    if (upperState != s) {
      animator->CrossFadeInFixedTime(s, 0.3f, upperLayer, 0);
      upperState = s;
    }
    float w = pausedState.empty() ? std::clamp(weight, 0.0f, 1.0f) : 0.0f;
    if (w != upperWeight) animator->SetLayerWeight(upperLayer, upperWeight = w);
  }
  void RealTime(bool on) override {
    if (!animator || on == realTime) return;
    realTime = on;
    if (pausedState.empty())
      animator->set_updateMode(on ? UnityEngine::AnimatorUpdateMode::UnscaledTime : UnityEngine::AnimatorUpdateMode::Normal);
  }
  void PauseIdle(char const* idle) override {
    if (!animator) return;
    if (idle && pausedState.empty()) {
      if (!HasState(idle)) return;
      pausedState = state.empty() ? std::string(idle) : state;
      pausedAt = animator->GetCurrentAnimatorStateInfo(0).get_normalizedTime();
      pausedSpeed = wantSpeed;
      animator->set_updateMode(UnityEngine::AnimatorUpdateMode::UnscaledTime);
      animator->set_speed(speedSet = frameScale);
      animator->CrossFadeInFixedTime(idle, 0.6f, 0, 0);
      state = idle;
    } else if (!idle && !pausedState.empty()) {
      std::string back = std::move(pausedState);
      pausedState.clear();
      animator->set_updateMode(realTime ? UnityEngine::AnimatorUpdateMode::UnscaledTime : UnityEngine::AnimatorUpdateMode::Normal);
      wantSpeed = pausedSpeed;
      ApplySpeed();
      state = back;
      if (pausedAt < 0) {
        if (pausedFade <= 0) animator->Play(back, 0, 0);
        else animator->CrossFadeInFixedTime(back, pausedFade, 0, pausedOffset);
        return;
      }
      bool loop = back.find("_Loop") != std::string::npos;
      float t = loop ? pausedAt - std::floor(pausedAt) : std::clamp(pausedAt, 0.0f, 1.0f);
      auto it = clipLengths.find(back);
      animator->CrossFadeInFixedTime(back, 0.3f, 0, it != clipLengths.end() ? t * it->second : 0);
    }
  }
  void SetSeatBlend(float b) override {
    seatBlend = std::clamp(b, 0.0f, 1.0f);
    ApplySeatOffset();
  }
  void Wear(std::vector<WornItem> const& items) override {
    for (auto& w : worn)
      if (w) {
        w->SetActive(false);
        w->get_transform()->SetParent(nullptr);
        UnityEngine::Object::Destroy(w.ptr());
      }
    worn.clear(), onHead.clear();
    for (auto& item : items) {
      Transform* spot = nullptr;
      for (auto t : character->GetComponentsInChildren<Transform*>(true))
        if (t->get_name() == item.spot) spot = t;
      auto prefab = Content::Prop(item.prop);
      if (!spot || !prefab) {
        WARN("Outfit: '{}' not usable: {}", item.prop, spot ? "no such prop" : "no spot " + item.spot);
        continue;
      }
      worn.emplace_back(UnityEngine::Object::Instantiate(prefab, spot, false));
      if (item.spot == "WearHead") {
        for (auto f : worn.back()->GetComponentsInChildren<UnityEngine::MeshFilter*>(true))
          if (auto m = f->get_sharedMesh()) {
            auto b = m->get_bounds();
            OnHead h;
            h.at = f->get_transform().unsafePtr(), h.mid = b.get_center(), h.half = b.get_extents();
            onHead.push_back(h);
          }
        for (auto r : worn.back()->GetComponentsInChildren<UnityEngine::SkinnedMeshRenderer*>(true))
          if (auto m = r->get_sharedMesh()) {
            auto b = m->get_bounds();
            OnHead h;
            h.at = r->get_transform().unsafePtr(), h.mid = b.get_center(), h.half = b.get_extents();
            onHead.push_back(h);
          }
      }
    }
    springs.Build(animator.ptr(), character.ptr());
    MeasureLegs();
  }
  bool WornTop(float& y) override {
    bool any = false;
    for (auto& h : onHead) {
      if (!h.at || !h.at->get_gameObject()->get_activeInHierarchy()) continue;
      for (int i = 0; i < 8; i++) {
        UnityEngine::Vector3 c{h.mid.x + (i & 1 ? h.half.x : -h.half.x), h.mid.y + (i & 2 ? h.half.y : -h.half.y), h.mid.z + (i & 4 ? h.half.z : -h.half.z)};
        float top = h.at->TransformPoint(c).y;
        if (!any || top > y) y = top, any = true;
      }
    }
    return any;
  }
  void SetLieBlend(float b) override {
    lieBlend = std::clamp(b, 0.0f, 1.0f);
    ApplySeatOffset();
  }

  void ApplyHead(Q gazeLocal) override {
    if (!head || !rootT) return;
    CalibrateSeat();
    Q body = rootT->get_rotation();
    auto applyTo = [&](SafePtrUnity<Transform>& bone, float share) {
      if (!bone) return;
      Q part = slerp(euler(0, 0, 0), gazeLocal, share);
      Q worldDelta = qmul(qmul(body, part), inv(body));
      bone->set_rotation(qmul(worldDelta, bone->get_rotation()));
    };
    if (neck) {
      applyTo(neck, 0.4f);
      applyTo(head, 0.6f);
    } else {
      applyTo(head, 1.0f);
    }
  }
  void ApplyBlink(float closure) override {
    if (std::abs(closure - lastBlink) < 1e-4f) return;
    lastBlink = closure;
    for (auto& b : blinks)
      if (b.smr) b.smr->SetBlendShapeWeight(b.index, closure * 100.0f);
  }
  void ApplyBow(float degrees) override {
    if (!rootT || std::abs(degrees) < 0.1f) return;
    Q body = rootT->get_rotation();
    auto bend = [&](SafePtrUnity<Transform>& bone, float deg) {
      bone->set_rotation(qmul(qmul(qmul(body, euler(deg, 0, 0)), inv(body)), bone->get_rotation()));
    };
    bool low = spine && chest && spine.ptr() != chest.ptr();
    if (low) bend(spine, degrees * 0.65f);
    if (chest) bend(chest, degrees * (low ? 0.35f : 1.0f));
  }
  bool Feminine() const override { return feminine; }
  void ApplyStretchBack(StretchBack const& s) override {
    if (!rootT) return;
    Q body = rootT->get_rotation();
    auto turn = [&](SafePtrUnity<Transform>& bone, float pitch, float yaw, float roll) {
      if (bone) bone->set_rotation(qmul(qmul(qmul(body, euler(pitch, yaw, roll)), inv(body)), bone->get_rotation()));
    };
    bool low = spine && chest && spine.ptr() != chest.ptr();
    if (low) turn(spine, -s.back * 0.55f, s.twist * 0.4f, -s.side * 0.55f);
    turn(chest, -s.back * (low ? 0.45f : 1.0f), s.twist * (low ? 0.6f : 1.0f), -s.side * (low ? 0.45f : 1.0f));
    bool hang = s.hang && upperArm && leftUpperArm;
    Q arms[2];
    if (hang) arms[0] = leftUpperArm->get_rotation(), arms[1] = upperArm->get_rotation();
    turn(leftShoulder, 0, s.round[0], -s.lift[0]);
    turn(rightShoulder, 0, -s.round[1], s.lift[1]);
    if (hang) leftUpperArm->set_rotation(arms[0]), upperArm->set_rotation(arms[1]);
  }
  void ApplyHipShift(float side) override {
    bool legs = hips && lUpperLeg && rUpperLeg && lLowerLeg && rLowerLeg && lFoot && rFoot && rootT;
    if (!legs || std::abs(side) < 0.001f) return;
    Q body = rootT->get_rotation();
    V3 footAt[2] = {lFoot->get_position(), rFoot->get_position()};
    Q footRot[2] = {lFoot->get_rotation(), rFoot->get_rotation()};
    Q l = lUpperLeg->get_rotation(), r = rUpperLeg->get_rotation();
    hips->set_position(add(hips->get_position(), rot(body, v3(side, -0.25f * std::abs(side), 0))));
    hips->set_rotation(qmul(qmul(qmul(body, euler(0, 0, side * 90.0f)), inv(body)), hips->get_rotation()));
    if (spine) spine->set_rotation(qmul(qmul(qmul(body, euler(0, 0, -side * 90.0f)), inv(body)), spine->get_rotation()));
    lUpperLeg->set_rotation(l), rUpperLeg->set_rotation(r);
    LegTo(lUpperLeg, lLowerLeg, lFoot, footAt[0], footRot[0], -1.0f);
    LegTo(rUpperLeg, rLowerLeg, rFoot, footAt[1], footRot[1], 1.0f);
  }
  void ApplyFullBow(float degrees, float hands, bool atSides) override {
    if (!rootT || degrees < 0.1f) return;
    Q body = rootT->get_rotation();
    bool legs = hips && lUpperLeg && rUpperLeg && lLowerLeg && rLowerLeg && lFoot && rFoot;
    float deep = std::clamp((degrees - 30) / 30, 0.0f, 1.0f);
    float fromHips = hips && lUpperLeg && rUpperLeg ? degrees * (0.45f + 0.12f * deep) : 0;
    V3 footAt[2];
    Q footRot[2];
    if (legs) footAt[0] = lFoot->get_position(), footAt[1] = rFoot->get_position(), footRot[0] = lFoot->get_rotation(), footRot[1] = rFoot->get_rotation();
    if (fromHips > 0) {
      Q l = lUpperLeg->get_rotation(), r = rUpperLeg->get_rotation();
      V3 pivot = mul(add(lUpperLeg->get_position(), rUpperLeg->get_position()), 0.5f);
      Q tip = qmul(qmul(body, euler(fromHips, 0, 0)), inv(body));
      hips->set_position(add(pivot, rot(tip, sub(hips->get_position(), pivot))));
      hips->set_rotation(qmul(tip, hips->get_rotation()));
      lUpperLeg->set_rotation(l), rUpperLeg->set_rotation(r);
      if (legs && deep > 0) {
        hips->set_position(add(hips->get_position(), rot(body, v3(0, -0.02f * deep, -0.10f * deep))));
        LegTo(lUpperLeg, lLowerLeg, lFoot, footAt[0], footRot[0], -1.0f);
        LegTo(rUpperLeg, rLowerLeg, rFoot, footAt[1], footRot[1], 1.0f);
      }
    }
    ApplyBow(degrees - fromHips);
    if (hands < 0.01f || !hips) return;
    if (atSides && legs) {
      V3 mid = mul(add(lUpperLeg->get_position(), rUpperLeg->get_position()), 0.5f);
      for (int i = 0; i < 2; i++) {
        float s = i ? 1.0f : -1.0f, w = std::clamp(hands, 0.0f, 1.0f);
        V3 at = add(mid, rot(body, v3(s * 0.17f, -0.27f, 0.05f + 0.08f * deep)));
        ApplyReachBent(i == 1, at, rot(body, v3(s * 0.5f, -0.3f, -0.8f)), w);
      }
      return;
    }
    Q bent = qmul(body, euler(fromHips, 0, 0));
    V3 at = hips->get_position();
    for (int i = 0; i < 2; i++) {
      float w = std::clamp(hands, 0.0f, 1.0f), s = i ? 1.0f : -1.0f;
      ApplyReachBent(i == 1, add(at, rot(bent, v3(s * 0.045f, -0.2f, 0.17f))), rot(bent, v3(s * 0.6f, -0.5f, 0.1f)), w);
    }
  }
  void ApplyPump(bool right, float dip, float twist) override {
    if (!rootT || (dip < 0.001f && twist < 0.001f)) return;
    Q body = rootT->get_rotation();
    bool legs = hips && lUpperLeg && rUpperLeg && lLowerLeg && rLowerLeg && lFoot && rFoot;
    if (legs && dip > 0.001f) {
      V3 to[2] = {lFoot->get_position(), rFoot->get_position()};
      Q sole[2] = {lFoot->get_rotation(), rFoot->get_rotation()};
      hips->set_position(add(hips->get_position(), rot(body, v3(0, -0.06f * dip, -0.015f * dip))));
      LegTo(lUpperLeg, lLowerLeg, lFoot, to[0], sole[0], -1.0f);
      LegTo(rUpperLeg, rLowerLeg, rFoot, to[1], sole[1], 1.0f);
      lFoot->set_rotation(sole[0]), rFoot->set_rotation(sole[1]);
    }
    auto turn = [&](SafePtrUnity<Transform>& bone, float pitch, float yaw, float roll) {
      if (bone) bone->set_rotation(qmul(qmul(qmul(body, euler(pitch, yaw, roll)), inv(body)), bone->get_rotation()));
    };
    float s = right ? 1.0f : -1.0f;
    ApplyBow(13 * dip - 3 * twist);
    turn(chest, 0, s * 10 * twist - s * 4 * dip, -s * 5 * dip);
    if (right) turn(rightShoulder, 0, 0, 5 * twist - 11 * dip);
    else turn(leftShoulder, 0, 0, -5 * twist + 11 * dip);
  }
  void ApplyCurtsy(float weight, float depth, float hands) override {
    bool legs = hips && lUpperLeg && rUpperLeg && lLowerLeg && rLowerLeg && lFoot && rFoot;
    if (!rootT || !legs || weight < 0.001f) return;
    Q body = rootT->get_rotation();
    V3 right = rot(body, v3(1, 0, 0)), fwd = rot(body, v3(0, 0, 1)), up = v3(0, 1, 0);
    float w = weight, d = std::clamp(depth, 0.0f, 1.0f);
    V3 to[2] = {lFoot->get_position(), rFoot->get_position()};
    Q sole[2] = {lFoot->get_rotation(), rFoot->get_rotation()};
    float gap = std::max(0.0f, dot(sub(to[1], to[0]), right));
    to[1] = add(add(add(to[1], mul(fwd, -(0.10f + 0.10f * d) * w)), mul(right, -0.85f * gap * w)), mul(up, 0.025f * std::sin(PI * w)));
    sole[1] = qmul(qmul(qmul(body, euler(38 * w, 0, 0)), inv(body)), sole[1]);
    V3 pivot = mul(add(lUpperLeg->get_position(), rUpperLeg->get_position()), 0.5f);
    Q tip = qmul(qmul(body, euler(6 * w, 0, 0)), inv(body));
    V3 down = add(add(mul(up, -(0.08f + 0.13f * d)), mul(fwd, -(0.05f + 0.03f * d))), mul(right, -0.35f * gap));
    hips->set_position(add(add(pivot, rot(tip, sub(hips->get_position(), pivot))), mul(down, w)));
    hips->set_rotation(qmul(tip, hips->get_rotation()));
    LegTo(lUpperLeg, lLowerLeg, lFoot, to[0], sole[0], -1.0f);
    LegTo(rUpperLeg, rLowerLeg, rFoot, to[1], sole[1], 1.0f);
    lFoot->set_rotation(sole[0]), rFoot->set_rotation(sole[1]);
    ApplyBow(w * (5 + 6 * d));
    if (hands < 0.01f) return;
    V3 at[2];
    for (int i = 0; i < 2; i++) {
      float s = i ? 1.0f : -1.0f;
      at[i] = add(hips->get_position(), add(mul(right, s * (0.24f + 0.10f * w)), add(mul(up, -0.17f + 0.07f * w), mul(fwd, 0.05f))));
      ApplyReachBent(i == 1, at[i], rot(body, v3(s * 0.7f, -0.6f, -0.4f)), std::clamp(hands, 0.0f, 1.0f) * std::min(1.0f, 1.6f * w));
    }
    V3 hp = hips->get_position();
    Q hi = inv(hips->get_rotation());
    springs.SetGrips(hips.ptr(), rot(hi, sub(at[0], hp)), rot(hi, sub(at[1], hp)), std::clamp(hands, 0.0f, 1.0f) * smoothstep(std::min(1.0f, 1.6f * w)));
  }
  void ApplyBreath(float breath) override {
    if (!chest || !rootT) return;
    Q body = rootT->get_rotation();
    Q delta = qmul(qmul(body, euler(-kBreathPitch * breath, 0, 0)), inv(body));
    chest->set_rotation(qmul(delta, chest->get_rotation()));
  }
  void ApplyWave(float weight, float phase) override {
    if (weight <= 0.001f || !rootT || !upperArm || !lowerArm || !hand) return;
    reached[1] = std::max(reached[1], std::min(weight, 1.0f));
    Q body = rootT->get_rotation();
    V3 up = rot(body, v3(0, 1, 0)), right = rot(body, v3(1, 0, 0)), fwd = rot(body, v3(0, 0, 1));
    float swing0 = std::sin(phase);
    if (chest) {
      Q lean = qmul(qmul(body, euler(0, 0, weight * (2.5f + 1.5f * swing0))), inv(body));
      chest->set_rotation(qmul(lean, chest->get_rotation()));
    }
    if (rightShoulder) {
      V3 cur = sub(upperArm->get_position(), rightShoulder->get_position());
      if (len(cur) > 1e-3f) {
        Q lift = Q::FromToRotation(cur, add(cur, mul(up, 0.025f)));
        rightShoulder->set_rotation(qmul(slerp(euler(0, 0, 0), lift, weight), rightShoulder->get_rotation()));
      }
    }
    auto aim = [&](SafePtrUnity<Transform>& bone, SafePtrUnity<Transform>& child, V3 want) {
      V3 cur = sub(child->get_position(), bone->get_position());
      if (len(cur) < 1e-4f) return;
      Q turn = slerp(euler(0, 0, 0), Q::FromToRotation(cur, want), weight);
      bone->set_rotation(qmul(turn, bone->get_rotation()));
    };
    aim(upperArm, lowerArm, add(add(mul(right, 0.55f), mul(up, 0.35f)), mul(fwd, 0.25f)));
    float swing = std::sin(phase);
    aim(lowerArm, hand, add(add(mul(up, 0.9f), mul(right, 0.45f * swing)), mul(fwd, 0.2f)));
  }

  void SetObstacles(std::vector<SpringBones::Box> boxes) override { springs.SetBoxes(std::move(boxes)); }

  bool HandPosition(bool right, V3& out) override {
    auto& h = right ? hand : leftHand;
    if (!h) return false;
    out = h->get_position();
    return true;
  }
  bool PalmPosition(bool right, V3& out) override {
    auto& h = right ? hand : leftHand;
    if (!h) return false;
    V3 wrist = h->get_position();
    if (auto& m = right ? rMiddle : lMiddle) {
      out = lerp(wrist, m->get_position(), 0.55f);
      return true;
    }
    auto& l = right ? lowerArm : leftLowerArm;
    out = l ? add(wrist, mul(norm(sub(wrist, l->get_position())), 0.04f)) : wrist;
    return true;
  }
  bool FingerLength(bool right, float& out) override {
    auto& h = right ? hand : leftHand;
    auto& f = grips[right ? 1 : 0].fingers[1];
    if (!h || !f[0] || !f[1] || !f[2]) return false;
    V3 a = f[0]->get_position(), b = f[1]->get_position(), c = f[2]->get_position();
    out = len(sub(a, h->get_position())) + len(sub(b, a)) + 1.95f * len(sub(c, b));
    return out > 0.05f;
  }
  bool HandFrame(bool right, V3& wrist, Q& frame, float& palm) override {
    auto& g = grips[right ? 1 : 0];
    auto& h = right ? hand : leftHand;
    if (!g.usable || !h) return false;
    wrist = h->get_position();
    frame = qmul(h->get_rotation(), inv(g.handRest));
    palm = g.palm;
    return true;
  }
  bool HipsPosition(V3& out) override {
    if (!hips) return false;
    out = hips->get_position();
    return true;
  }
  bool ShoulderPosition(bool right, V3& out) override {
    auto& u = right ? upperArm : leftUpperArm;
    if (!u) return false;
    out = u->get_position();
    return true;
  }
  void FacePalm(bool right, V3 normal, V3 fingers, float weight) override {
    auto& h = right ? hand : leftHand;
    auto& l = right ? lowerArm : leftLowerArm;
    auto& middle = right ? rMiddle : lMiddle;
    auto& index = right ? rIndex : lIndex;
    auto& little = right ? rLittle : lLittle;
    if (weight <= 0.001f || !h || !l || !middle || !index || !little) return;
    auto cross = [](V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); };
    auto toWanted = [&] {
      V3 f = norm(sub(middle->get_position(), h->get_position()));
      V3 n = norm(cross(f, sub(index->get_position(), little->get_position())));
      if (!right) n = mul(n, -1);
      return qmul(Q::LookRotation(normal, fingers), inv(Q::LookRotation(n, f)));
    };
    Q d = toWanted();
    V3 axis = norm(sub(h->get_position(), l->get_position()));
    float twist = 2 * std::atan2(d.x * axis.x + d.y * axis.y + d.z * axis.z, d.w) * RAD;
    twist = twist > 180 ? twist - 360 : twist < -180 ? twist + 360 : twist;
    l->set_rotation(qmul(Q::AngleAxis(0.6f * twist * weight, axis), l->get_rotation()));
    h->set_rotation(qmul(slerp(euler(0, 0, 0), toWanted(), weight), h->get_rotation()));
  }
  void OpenHand(bool right, float weight, float relaxed) override {
    auto& g = grips[right ? 1 : 0];
    weight = std::clamp(weight, 0.0f, 1.0f);
    if (weight <= g.open) return;
    g.open = weight;
    g.relaxed = std::clamp(relaxed, 0.0f, 1.0f);
  }
  void ThumbHand(bool right, float weight) override { HandShape(right, -1, weight); }
  void HandShape(bool right, int shape, float weight) override {
    auto& g = grips[right ? 1 : 0];
    float w = std::clamp(weight, 0.0f, 1.0f);
    if (w >= g.thumb) g.shape = shape;
    g.thumb = std::max(g.thumb, w);
  }
  bool GripSaber(bool right, V3 handle, Q saber, float weight, GripInfo* info) override {
    auto& u = right ? upperArm : leftUpperArm;
    auto& l = right ? lowerArm : leftLowerArm;
    auto& h = right ? hand : leftHand;
    auto& g = grips[right ? 1 : 0];
    if (info) *info = {};
    if (!g.usable || !u || !l || !h || !rootT) {
      ApplyReach(right, handle, weight);
      return false;
    }
    if (weight <= 0.001f) return true;
    float& r = reached[right ? 1 : 0];
    r = std::max(r, std::min(weight, 1.0f));
    g.held = std::max(g.held, std::min(weight, 1.0f));

    Q body = rootT->get_rotation(), toBody = inv(body);
    float m = right ? 1.0f : -1.0f;
    auto in = [&](V3 v) {
      v = rot(toBody, v);
      return ArmGrip::P{v.x * m, v.y, v.z};
    };
    auto out = [&](ArmGrip::P p) { return rot(body, v3(p.x * m, p.y, p.z)); };
    V3 S = u->get_position(), elbow0 = l->get_position(), wrist0 = h->get_position();
    ArmGrip::Arm arm;
    arm.upper = len(sub(elbow0, S)), arm.fore = len(sub(wrist0, elbow0));
    arm.gripAhead = g.palm * 0.78f, arm.gripOut = 0.008f + g.palm * 0.16f;
    if (arm.upper < 1e-3f || arm.fore < 1e-3f) return false;
    V3 blade = rot(saber, v3(0, 0, 1));
    auto s = g.solver.Solve(arm, {0, 0, 0}, in(sub(handle, S)), in(blade), gripDt);
    if (info) {
      *info = {s.flex, s.side, s.twist, std::max(s.overFlex, std::max(s.overSide, s.overTwist)), s.before, s.gap};
    }

    V3 back = out(s.back), fingers = out(s.fingers), knuckles = out(s.knuckles);
    Q was[3] = {u->get_localRotation(), l->get_localRotation(), h->get_localRotation()};
    constexpr float kElbowTwist = 50;
    float upperRoll = s.twist * 0.2f, foreRoll = upperRoll + std::clamp(s.twist * 0.45f, -kElbowTwist, kElbowTwist);
    V3 upper = norm(out(s.elbow));
    Q upperAim = Q::LookRotation(upper, norm(sub(out(s.wrist), out(s.elbow))));
    u->set_rotation(qmul(qmul(Q::AngleAxis(m * upperRoll, upper), upperAim), g.upperRest));
    V3 fore = norm(sub(add(S, out(s.wrist)), l->get_position()));
    l->set_rotation(qmul(Q::LookRotation(fore, rot(Q::AngleAxis(m * foreRoll, fore), back)), g.foreRest));
    h->set_rotation(qmul(Q::LookRotation(fingers, knuckles), g.handRest));
    if (weight < 0.999f) {
      u->set_localRotation(slerp(was[0], u->get_localRotation(), weight));
      l->set_localRotation(slerp(was[1], l->get_localRotation(), weight));
      h->set_localRotation(slerp(was[2], h->get_localRotation(), weight));
    }
    Q toHand = inv(qmul(Q::LookRotation(fingers, knuckles), g.handRest));
    V3 wrist = add(S, out(s.wrist));
    g.handle = rot(toHand, sub(handle, wrist)), g.blade = rot(toHand, blade);
    return true;
  }
  void HoldHandle(bool right, float hold, V3 at, V3 dir, float aim) override {
    auto& g = grips[right ? 1 : 0];
    if (!g.usable) return;
    float was = g.held;
    if (was > 0 && hold <= 0 && aim <= 0.001f) return;
    if (aim > 0.001f) GripSaber(right, at, Q::LookRotation(dir, v3(0, 1, 0)), aim, nullptr);
    else g.solver.Reset();
    auto rest = HandleGrip::Rest(right, g.palm);
    Q toBone = inv(g.handRest);
    float k = aim > 0.001f ? std::min(aim, 1.0f) : 0;
    g.handle = lerp(rot(toBone, rest.at), g.handle, k), g.blade = norm(lerp(rot(toBone, rest.dir), g.blade, k));
    g.held = std::max(was, std::max(std::clamp(hold, 0.0f, 1.0f), k > 0 ? 0.02f : 0.0f));
  }
  void CarryHandle(bool right, V3 shift, V3 dir, V3 want, float weight) override {
    auto& g = grips[right ? 1 : 0];
    auto& u = right ? upperArm : leftUpperArm;
    auto& l = right ? lowerArm : leftLowerArm;
    auto& h = right ? hand : leftHand;
    if (!g.usable || g.held > 0 || !u || !l || !h || !rootT || weight <= 0.001f) return;
    V3 at = u->get_position(), elbow = sub(l->get_position(), at), was = sub(h->get_position(), at), to = add(was, shift), line = norm(to);
    float most = std::min(0.984f * (len(elbow) + len(sub(was, elbow))), 1.02f * len(was));
    V3 hint = add(sub(elbow, mul(line, dot(elbow, line))), rot(rootT->get_rotation(), mul(norm(v3(right ? 0.4f : -0.4f, -1, -0.6f)), 0.03f)));
    ApplyReachBent(right, add(at, mul(line, std::min(len(to), most))), hint, weight);
    float off = std::acos(std::clamp(dot(norm(dir), norm(want)), -1.0f, 1.0f)) * RAD;
    h->set_rotation(qmul(slerp(euler(0, 0, 0), Q::FromToRotation(dir, want), weight * std::min(1.0f, 35 / std::max(1.0f, off))), h->get_rotation()));
  }
  void ApplyEmptyHands(float dt) {
    bool stands = (state.rfind("Idle", 0) == 0 && state != "Idle_FoldArms_Loop") || state.rfind("Walk", 0) == 0;
    bool may = stands && seatBlend < 0.01f && lieBlend < 0.01f && playWeight <= 0 && rootT && hips;
    for (int i : {0, 1}) {
      bool right = i == 1;
      emptyOut[i] += ((may && grips[i].held <= 0 ? 1.0f : 0.0f) - emptyOut[i]) * damp(6, dt);
      float free = 1 - std::clamp(reached[i], 0.0f, 1.0f), palm = 0, beside = 0, arm = 0;
      V3 wrist, shoulder;
      Q frame;
      if (emptyOut[i] < 0.01f || free <= 0.01f || !BesideLegs(right, beside) || !HandFrame(right, wrist, frame, palm) || !ShoulderPosition(right, shoulder) || !ArmReach(right, arm)) continue;
      V3 mid = add(wrist, rot(frame, v3(0, 0, 0.8f * palm)));
      float down = std::clamp((hips->get_position().y - mid.y + 0.09f) / 0.04f - 1, 0.0f, 4.0f);
      int k = std::min(3, (int)down);
      beside = besideTo[k] + (besideTo[k + 1] - besideTo[k]) * (down - k);
      auto c = HandleGrip::Carry(rootT->get_rotation(), hips->get_position(), shoulder, mid, rot(frame, v3(0, 0, 1)), right, beside, arm, HandleGrip::kEmptyOut);
      float aside = dot(sub(mid, hips->get_position()), rot(rootT->get_rotation(), v3(right ? 1.0f : -1.0f, 0, 0)));
      float w = c.weight * free * smoothstep(emptyOut[i]) * smoothstep((aside - 0.06f) / 0.05f);
      if (len(sub(c.at, mid)) < 0.001f || w <= 0.001f) continue;
      auto& u = right ? upperArm : leftUpperArm;
      auto& l = right ? lowerArm : leftLowerArm;
      if (!u || !l) continue;
      V3 at = u->get_position(), elbow = sub(l->get_position(), at), was = sub(wrist, at), line = norm(add(was, sub(c.at, mid)));
      V3 hint = add(sub(elbow, mul(line, dot(elbow, line))), rot(rootT->get_rotation(), mul(norm(v3(right ? 0.4f : -0.4f, -1, -0.6f)), 0.03f)));
      float r = reached[i];
      ApplyReachBent(right, add(at, mul(line, len(was))), hint, w);
      reached[i] = r;
    }
  }
  void MeasureLegs() {
    besideLeg = 0;
    if (!hips || !rootT || !lUpperLeg || !rUpperLeg) return;
    V3 mid = hips->get_position(), right = rot(rootT->get_rotation(), v3(1, 0, 0));
    float leg = 0.5f * std::abs(dot(sub(rUpperLeg->get_position(), lUpperLeg->get_position()), right)) + 0.085f;
    float skirt = springs.SkirtHalf(mid, right, mid.y + 0.02f, mid.y - 0.20f);
    besideLeg = std::max(leg, std::min(skirt, leg + 0.1f));
    for (int i = 0; i < 5; i++) besideTo[i] = std::max(leg, std::min(springs.SkirtHalf(mid, right, mid.y + 0.02f, mid.y - 0.04f * (i + 1)), leg + 0.1f));
  }
  bool BesideLegs(bool right, float& out) override {
    auto hangs = [](SafePtrUnity<Transform>& up, SafePtrUnity<Transform>& low) { return up && low && norm(sub(low->get_position(), up->get_position())).y < -0.5f; };
    if (besideLeg <= 0 || !hangs(lUpperLeg, lLowerLeg) || !hangs(rUpperLeg, rLowerLeg)) return false;
    out = besideLeg;
    return true;
  }
  bool HeldHandle(bool right, V3& at, V3& dir) override {
    auto& g = grips[right ? 1 : 0];
    auto& h = right ? hand : leftHand;
    if (!g.usable || !h) return false;
    Q hr = h->get_rotation();
    at = add(h->get_position(), rot(hr, g.handle)), dir = rot(hr, g.blade);
    return true;
  }

  void ApplyReach(bool right, V3 target, float weight) override {
    if (rootT) ApplyReachBent(right, target, rot(rootT->get_rotation(), v3(right ? 0.4f : -0.4f, -1, -0.6f)), weight);
  }
  void ApplyReachBent(bool right, V3 target, V3 hint, float weight) override {
    auto& u = right ? upperArm : leftUpperArm;
    auto& l = right ? lowerArm : leftLowerArm;
    auto& h = right ? hand : leftHand;
    if (weight <= 0.001f || !u || !l || !h || !rootT) return;
    float& r = reached[right ? 1 : 0];
    r = std::max(r, std::min(weight, 1.0f));
    auto aim = [&](SafePtrUnity<Transform>& bone, SafePtrUnity<Transform>& child, V3 want, float w) {
      V3 cur = sub(child->get_position(), bone->get_position());
      if (len(cur) < 1e-4f || len(want) < 1e-4f) return;
      Q turn = slerp(euler(0, 0, 0), Q::FromToRotation(cur, want), w);
      bone->set_rotation(qmul(turn, bone->get_rotation()));
    };
    V3 S = u->get_position();
    float a = len(sub(l->get_position(), S)), b = len(sub(h->get_position(), l->get_position()));
    if (a < 1e-3f || b < 1e-3f) return;
    V3 toTarget = sub(target, S);
    float lo = std::abs(a - b) + 0.01f, hi = std::max(lo, (a + b) * 0.999f);
    float d = std::clamp(len(toTarget), lo, hi);
    V3 dir = norm(toTarget);
    V3 pole = sub(hint, mul(dir, dot(hint, dir)));
    if (len(pole) < 1e-3f) pole = rot(rootT->get_rotation(), v3(right ? 1.0f : -1.0f, 0, 0));
    pole = norm(pole);
    float c = std::clamp((a * a + d * d - b * b) / (2 * a * d), -1.0f, 1.0f);
    V3 elbow = add(S, add(mul(dir, a * c), mul(pole, a * std::sqrt(1 - c * c))));
    aim(u, l, sub(elbow, S), weight);
    aim(l, h, sub(target, l->get_position()), weight);
  }

  void SetFeetTune(bool solo) override {
    playFeet.tune = solo ? PlayFeet::Tune{0.16f, 0.05f, 2.0f, 0.88f} : PlayFeet::Tune{};
    if (!solo && footLog.on && footLog.t > 1) {
      auto& g = footLog;
    }
    footLog = {};
    footLog.on = solo;
  }
  bool FeetMid(V3& out) const override {
    if (playWeight <= 0) return false;
    auto at = [&](int i) { return feet[i].t >= 0 ? feet[i].to : feet[i].now; };
    out = mul(add(at(0), at(1)), 0.5f);
    return true;
  }
  bool PlayFeetHome() override {
    return playFeet.Home();
  }
  bool ArmReach(bool right, float& out) override {
    auto& u = right ? upperArm : leftUpperArm;
    auto& l = right ? lowerArm : leftLowerArm;
    auto& h = right ? hand : leftHand;
    V3 palm;
    if (!u || !l || !h || !PalmPosition(right, palm)) return false;
    V3 wrist = h->get_position(), elbow = l->get_position();
    out = len(sub(elbow, u->get_position())) + len(sub(wrist, elbow)) + len(sub(palm, wrist));
    return out > 0.1f;
  }
  void ApplyPlayPose(PlayPose const& pose, float dt) override {
    if (!character || !rootT || !hips) return;
    bool was = playWeight > 0;
    playWeight = std::clamp(pose.weight, 0.0f, 1.0f);
    if (was && playWeight <= 0 && bodyLog.t > 2) {
      auto& b = bodyLog;
    }
    if (playWeight <= 0) bodyLog = {};
    danceTurn = euler(0, 0, 0), danceFrom = danceTo = v3(0, 0, 0);
    if (playWeight <= 0 && !was) return;
    ApplySeatOffset();
    character->set_localRotation(euler(0, 0, 0));
    if (playWeight <= 0) return;
    V3 rootNow = rootT->get_position();
    bool jumped = was && len(flat(sub(rootNow, playRoot))) > 0.5f;
    if (jumped) ((void)0);
    playRoot = rootNow;
    Q headRot = head ? head->get_rotation() : euler(0, 0, 0);
    float w = smoothstep(playWeight);
    Q body = rootT->get_rotation();
    V3 right = rot(body, v3(1, 0, 0)), fwd = rot(body, v3(0, 0, 1));
    bool legs = lUpperLeg && rUpperLeg && lLowerLeg && rLowerLeg && lFoot && rFoot;
    SafePtrUnity<Transform>* upper[2] = {&lUpperLeg, &rUpperLeg};
    SafePtrUnity<Transform>* lower[2] = {&lLowerLeg, &rLowerLeg};
    SafePtrUnity<Transform>* foot[2] = {&lFoot, &rFoot};
    V3 rest[2], home[2];
    Q soles[2];
    V3 shift = mul(v3(pose.shift.x, 0, pose.shift.z), w), lean = mul(v3(pose.lean.x, 0, pose.lean.z), w);
    float height = upperArm ? std::max(0.5f, upperArm->get_position().y - rootT->get_position().y) : 1.2f;
    auto carry = [&](V3 l, V3& by, float& down) {
      by = v3(0, 0, 0), down = 0;
      if (!gPlayInControl || len(l) < 1e-4f) return;
      auto tip = [&](V3 x, float& drop) {
        float r = std::sqrt(dot(x, x) + height * height);
        drop = height - height * height / r;
        return mul(x, height / r);
      };
      float d0, d1;
      by = sub(tip(l, d0), tip(mul(l, 1 - kCarry), d1)), down = d0 - d1;
    };
    V3 carryU, carryPlain;
    float carryDown, carryPlainDown;
    carry(v3(pose.lean.x, 0, pose.lean.z), carryU, carryDown);
    carry(v3(pose.lean.x - pose.roomLean.x, 0, pose.lean.z - pose.roomLean.z), carryPlain, carryPlainDown);
    if (gPlayInControl) lean = mul(lean, 1 - kCarry);
    lean = add(lean, mul(fwd, runLean * w));
    if (legs) {
      for (int i = 0; i < 2; i++) rest[i] = (*foot[i])->get_position(), soles[i] = (*foot[i])->get_rotation();
      float wide = dot(sub(rest[1], rest[0]), right), excess = std::max(0.0f, wide - kMaxFootSpacing) * 0.5f * stanceWeight;
      rest[0] = add(rest[0], mul(right, excess)), rest[1] = sub(rest[1], mul(right, excess));
      float open = pose.leaving ? 0.0f : std::max(0.0f, kPlayFootSpacing - (wide - 2 * excess)) * 0.5f;
      PlayFeet::In in{pose.leaving, pose.beatEvery, pose.beatIn, pose.hasSoon && !pose.leaving};
      for (int i = 0; i < 2; i++) {
        V3 apart = mul(right, (i == 0 ? -1.0f : 1.0f) * (open + (pose.leaving ? 0.0f : pose.out[i] * w)));
        home[i] = add(add(add(rest[i], v3(pose.shift.x, 0, pose.shift.z)), carryU), apart);
        in.soon[i] = add(add(add(rest[i], v3(pose.soonShift.x, 0, pose.soonShift.z)), carryU), apart);
        if (!was || jumped || running) feet[i] = {rest[i], rest[i], rest[i], -1, 0.2f};
      }
      playFeet.Step(home, right, in, dt);
      if (footLog.on && dt > 0 && !pose.paused) {
        auto& g = footLog;
        V3 mid = flat(sub(mul(add(feet[0].now, feet[1].now), 0.5f), rootNow));
        if (!g.started || !was || jumped || running) g.started = true, g.spot = mid;
        g.t += dt;
        for (int i = 0; i < 2; i++) g.steps += feet[i].t >= 0 && !g.stepping[i], g.stepping[i] = feet[i].t >= 0;
        if (feet[0].t < 0 && feet[1].t < 0) g.both += dt;
        g.trail = std::max(g.trail, playFeet.off);
        g.drift = std::max(g.drift, len(sub(mid, g.spot)));
        g.hips = std::max(g.hips, len(v3(pose.shift.x, 0, pose.shift.z)));
      }
    }

    V3 const plainShift = add(sub(shift, mul(v3(pose.roomShift.x, 0, pose.roomShift.z), w)), mul(carryPlain, w));
    V3 const plainLean = sub(lean, mul(v3(pose.roomLean.x, 0, pose.roomLean.z), w * (gPlayInControl ? 1 - kCarry : 1)));
    shift = add(shift, mul(carryU, w));
    if (dt > 0 && w > 0.99f && !pose.paused) {
      auto& b = bodyLog;
      float l = len(lean), h = len(shift);
      b.t += dt, b.lean += l * dt, b.hips += h * dt, b.leanMost = std::max(b.leanMost, l), b.hipsMost = std::max(b.hipsMost, h);
      b.turn += std::abs(pose.twist) * dt, b.turnMost = std::max(b.turnMost, std::abs(pose.twist));
    }
    shift = add(shift, mul(right, pose.sway * w)), lean = sub(lean, mul(right, pose.sway * w));
    auto tipped = [&](V3 l) { return qmul(Q::FromToRotation(v3(0, 1, 0), v3(l.x, height, l.z)), body); };
    danceTo = add(character->get_position(), add(plainShift, v3(0, -(pose.crouch + carryPlainDown) * w, 0)));
    character->set_rotation(tipped(lean));
    character->set_position(add(character->get_position(), add(shift, v3(0, -(pose.crouch + pose.bounce + carryDown) * w, 0))));
    danceFrom = character->get_position(), danceTurn = qmul(tipped(plainLean), inv(tipped(lean)));
    auto turn = [&](SafePtrUnity<Transform>& bone, float yaw, float roll) {
      if (bone) bone->set_rotation(qmul(qmul(qmul(body, euler(0, yaw * w, roll * w)), inv(body)), bone->get_rotation()));
    };
    float hipTurn = gPlayInControl ? 0.5f : 0.35f;
    turn(hips, pose.twist * hipTurn, -pose.hipRoll);
    turn(chest, pose.twist * (1 - hipTurn), pose.hipRoll * 1.3f);
    if (head) head->set_rotation(slerp(head->get_rotation(), headRot, 1 - 0.15f * w));

    if (!legs) return;
    V3 stand[2];
    float heel[2];
    for (int i = 0; i < 2; i++) {
      float other = feet[1 - i].t;
      heel[i] = pose.heel[i] * (other >= 0 ? 1 - std::sin(PI * std::min(1.0f, other)) : 1.0f);
      stand[i] = add(lerp(rest[i], feet[i].now, w), mul(add(v3(0, 0.055f, 0), mul(fwd, 0.02f)), heel[i] * w));
    }
    float drop = 0;
    for (int i = 0; i < 2; i++) {
      V3 H = (*upper[i])->get_position(), K = (*lower[i])->get_position(), A = (*foot[i])->get_position();
      float leg = 0.995f * (len(sub(K, H)) + len(sub(A, K)));
      V3 to = sub(stand[i], H);
      float flatDist = len(v3(to.x, 0, to.z));
      drop = std::max(drop, -to.y - std::sqrt(std::max(0.04f, leg * leg - flatDist * flatDist)));
    }
    if (drop > 0) character->set_position(add(character->get_position(), v3(0, -std::min(drop, 0.14f), 0)));
    bool slidNow = false;
    for (int i = 0; i < 2; i++) {
      V3 H = (*upper[i])->get_position(), K = (*lower[i])->get_position(), A = (*foot[i])->get_position();
      float a = len(sub(K, H)), b = len(sub(A, K));
      if (a < 1e-3f || b < 1e-3f) continue;
      V3 to = sub(stand[i], H);
      float d = std::clamp(len(to), std::abs(a - b) + 0.01f, (a + b) * 0.998f);
      if (footLog.on && feet[i].t < 0 && w > 0.99f) {
        float over = len(to) - (a + b) * 0.998f;
        footLog.slideMost = std::max(footLog.slideMost, over);
        slidNow |= over > 0.005f;
      }
      V3 dir = norm(to), hint = add(fwd, mul(right, i == 0 ? -0.18f : 0.18f));
      V3 pole = sub(hint, mul(dir, dot(hint, dir)));
      pole = len(pole) > 1e-3f ? norm(pole) : fwd;
      float c = std::clamp((a * a + d * d - b * b) / (2 * a * d), -1.0f, 1.0f);
      V3 knee = add(H, add(mul(dir, a * c), mul(pole, a * std::sqrt(1 - c * c))));
      (*upper[i])->set_rotation(qmul(Q::FromToRotation(sub(K, H), sub(knee, H)), (*upper[i])->get_rotation()));
      K = (*lower[i])->get_position(), A = (*foot[i])->get_position();
      (*lower[i])->set_rotation(qmul(Q::FromToRotation(sub(A, K), sub(add(H, mul(dir, d)), K)), (*lower[i])->get_rotation()));
      float pitch = (feet[i].t >= 0 ? 22 * std::sin(PI * std::min(1.0f, feet[i].t * 1.3f)) : 0) + 24 * heel[i];
      (*foot[i])->set_rotation(qmul(qmul(qmul(body, euler(pitch * w, 0, 0)), inv(body)), soles[i]));
    }
    if (slidNow) footLog.slid += dt;
  }

  void PostUpdate(float dt) override {
    StepWalkBlend(dt);
    if (!rootT) return;
    if (!pausedState.empty()) dt = std::min(UnityEngine::Time::get_unscaledDeltaTime(), 0.1f);
    V3 p = rootT->get_position();
    if (len(sub(p, lastRootPos)) > 0.5f) springs.Reset();
    bool rootStill = len(flat(sub(p, lastRootPos))) < 0.2f * std::max(dt, 1e-3f);
    bool rootJumped = len(sub(p, lastRootPos)) > 0.5f;
    lastRootPos = p;
    walkLog.hasClip = state.rfind("Walk", 0) == 0 && lFoot && rFoot;
    if (walkLog.hasClip) walkLog.clipNow[0] = lFoot->get_position(), walkLog.clipNow[1] = rFoot->get_position();
    ApplyStance(dt);
    if (state.rfind("Walk", 0) == 0) ApplyTurnFeet(dt, rootStill, rootJumped), ApplyWalkStartFeet(dt, rootStill, rootJumped);
    else ApplyWalkStartFeet(dt, rootStill, rootJumped), ApplyTurnFeet(dt, rootStill, rootJumped);
    LogWalkFeet(dt, rootJumped);
    ApplyRunArms(dt);
    ApplyFoldArms(dt);
    ApplyEmptyHands(dt);
    ApplyFingers(dt);
    reached[0] = reached[1] = 0;
    {
      springs.Update(dt, p.y);
      springs.SetGrips(nullptr, v3(0, 0, 0), v3(0, 0, 0), 0);
    }
    WatchFeet(p, dt);
    MeasureRun(dt);
  }

 private:
  void ApplyRunArms(float dt) {
    runArms += ((running && feminine ? 1.0f : 0.0f) - runArms) * damp(8, dt);
    if (runArms < 0.01f || !rootT || !chest || !animator) return;
    Q body = rootT->get_rotation();
    for (int i = 0; i < 2; i++) {
      float free = 1 - std::clamp(reached[i], 0.0f, 1.0f), w = smoothstep(runArms) * free, s = i ? 1.0f : -1.0f;
      if (w < 0.01f) continue;
      V3 to = RunFistAt(i == 1);
      V3 elbow = rot(body, v3(s * 0.9f, -0.7f, -0.45f));
      ApplyReachBent(i == 1, to, elbow, w);
      reached[i] = std::max(0.0f, reached[i] - w);
      HandShape(i == 1, 0, w * 0.85f);
    }
  }
  V3 RunFistAt(bool right) const {
    Q body = rootT->get_rotation();
    V3 fwd = rot(body, v3(0, 0, 1)), side = rot(body, v3(1, 0, 0)), up = v3(0, 1, 0), at = chest->get_position();
    float phase = 2 * PI * animator->GetCurrentAnimatorStateInfo(0).get_normalizedTime(), s = right ? 1.0f : -1.0f;
    float pump = std::sin(phase + (right ? PI : 0));
    return add(at, add(add(mul(fwd, 0.16f + 0.045f * pump), mul(side, s * 0.14f)), mul(up, -0.03f + 0.025f * pump)));
  }

 public:
  bool RunFist(bool right, V3& pos, float& weight) const override {
    weight = 0;
    if (runArms < 0.01f || !rootT || !chest || !animator) return false;
    pos = RunFistAt(right), weight = smoothstep(runArms);
    return true;
  }

 private:
  void MeasureRun(float dt) {
    runFor = running && state == RunState() ? runFor + dt : 0;
    if (!rootT || !animator || !lFoot || !rFoot || dt <= 0 || runFor < 0.3f) return void(runSeen = false);
    V3 root = rootT->get_position(), fwd = rot(rootT->get_rotation(), v3(0, 0, 1));
    V3 rel[2] = {sub(lFoot->get_position(), root), sub(rFoot->get_position(), root)};
    float speed = std::max(0.25f, wantSpeed);
    if (runSeen) {
      int low = rel[0].y < rel[1].y ? 0 : 1;
      float v = -dot(sub(rel[low], runRel[low]), fwd) / dt / speed;
      if (rel[1 - low].y - rel[low].y > 0.03f && v > 0.8f && v < 5) {
        runClip = runClip > 0 ? runClip + (v - runClip) * 0.03f : v;
        if (++runSamples == 90) ((void)0);
      }
    }
    runRel[0] = rel[0], runRel[1] = rel[1], runSeen = true;
  }
  void WatchFeet(V3 root, float dt) {
    if (!lFoot || !rFoot || !rootT) return;
    V3 now[2] = {rootT->InverseTransformPoint(lFoot->get_position()), rootT->InverseTransformPoint(rFoot->get_position())};
    footLogIn -= dt;
    V3 body = character ? character->get_localPosition() : v3(0, 0, 0);
    bool put = len(sub(root, footRoot)) > 0.3f || len(sub(body, footBody)) > 0.3f;
    for (int i = 0; i < 2; i++) {
      float jump = len(sub(now[i], footWas[i]));
      if (footSeen && !put && dt > 0 && jump > 0.18f + 1.5f * dt && footLogIn <= 0) {
        footLogIn = 1;
        V3 c = character ? character->get_localPosition() : v3(0, 0, 0), h = hips ? rootT->InverseTransformPoint(hips->get_position()) : c;
      }
      footWas[i] = now[i];
    }
    footRoot = root, footBody = body, footSeen = true;
  }
  V3 WithoutDance(V3 p) const override { return playWeight > 0 ? add(danceTo, rot(danceTurn, sub(p, danceFrom))) : p; }

  struct Blink {
    SafePtrUnity<UnityEngine::SkinnedMeshRenderer> smr;
    int index;
  };

  void Build(UnityEngine::GameObject* characterPrefab, std::string const& name) {
    UnityEngine::GameObject* inst = UnityEngine::Object::Instantiate(characterPrefab, rootT.ptr(), false);
    character = inst->get_transform();
    character->set_localPosition(v3(0, 0, 0));
    character->set_localRotation(euler(0, 0, 0));

    auto anim = inst->GetComponentInChildren<UnityEngine::Animator*>();
    if (!anim) throw std::runtime_error("Character: Animator missing");
    animator = anim;
    head = anim->GetBoneTransform(HumanBodyBones::Head);
    neck = anim->GetBoneTransform(HumanBodyBones::Neck);
    auto upper = anim->GetBoneTransform(HumanBodyBones::UpperChest);
    chest = upper ? upper : anim->GetBoneTransform(HumanBodyBones::Chest);
    hips = anim->GetBoneTransform(HumanBodyBones::Hips);
    spine = anim->GetBoneTransform(HumanBodyBones::Spine);
    if (!head || !hips) throw std::runtime_error("Character: head or hips bone missing");
    upperArm = anim->GetBoneTransform(HumanBodyBones::RightUpperArm);
    rightShoulder = anim->GetBoneTransform(HumanBodyBones::RightShoulder);
    leftShoulder = anim->GetBoneTransform(HumanBodyBones::LeftShoulder);
    lowerArm = anim->GetBoneTransform(HumanBodyBones::RightLowerArm);
    hand = anim->GetBoneTransform(HumanBodyBones::RightHand);
    leftUpperArm = anim->GetBoneTransform(HumanBodyBones::LeftUpperArm);
    leftLowerArm = anim->GetBoneTransform(HumanBodyBones::LeftLowerArm);
    leftHand = anim->GetBoneTransform(HumanBodyBones::LeftHand);
    lMiddle = anim->GetBoneTransform(HumanBodyBones::LeftMiddleProximal);
    rMiddle = anim->GetBoneTransform(HumanBodyBones::RightMiddleProximal);
    lIndex = anim->GetBoneTransform(HumanBodyBones::LeftIndexProximal);
    rIndex = anim->GetBoneTransform(HumanBodyBones::RightIndexProximal);
    lLittle = anim->GetBoneTransform(HumanBodyBones::LeftLittleProximal);
    rLittle = anim->GetBoneTransform(HumanBodyBones::RightLittleProximal);
    SetupGrip(anim, name);
    lUpperLeg = anim->GetBoneTransform(HumanBodyBones::LeftUpperLeg);
    rUpperLeg = anim->GetBoneTransform(HumanBodyBones::RightUpperLeg);
    lLowerLeg = anim->GetBoneTransform(HumanBodyBones::LeftLowerLeg);
    rLowerLeg = anim->GetBoneTransform(HumanBodyBones::RightLowerLeg);
    lFoot = anim->GetBoneTransform(HumanBodyBones::LeftFoot);
    rFoot = anim->GetBoneTransform(HumanBodyBones::RightFoot);

    for (auto smr : inst->GetComponentsInChildren<UnityEngine::SkinnedMeshRenderer*>(true)) {
      auto mesh = smr->get_sharedMesh();
      if (!mesh) continue;
      bool found = false;
      for (auto n : kBlinkNames) {
        int idx = mesh->GetBlendShapeIndex(n);
        if (idx >= 0) {
          blinks.push_back({smr, idx});
          found = true;
          break;
        }
      }
      if (!found)
        for (auto n : kBlinkPair)
          if (int idx = mesh->GetBlendShapeIndex(n); idx >= 0) blinks.push_back({smr, idx});
    }
    if (auto ctrl = anim->get_runtimeAnimatorController()) {
      for (auto clip : ctrl->get_animationClips()) {
        if (!clip) continue;
        std::string n = clip->get_name();
        if (auto bar = n.rfind('|'); bar != std::string::npos) n = n.substr(bar + 1);
        clipLengths[n] = clip->get_length();
      }
    }
    springs.Build(anim, character.ptr());
    MeasureLegs();
    auto who = Characters::For(name);
    feminine = who.style == Characters::Style::Feminine;
    eyeL = anim->GetBoneTransform(HumanBodyBones::LeftEye), eyeR = anim->GetBoneTransform(HumanBodyBones::RightEye);
    if (head) {
      Q turn = qmul(inv(head->get_rotation()), rootT->get_rotation());
      faceTurn = !who.hasLips && 2 * std::acos(std::min(1.0f, std::abs(turn.w))) * RAD > 12 ? turn : Q(0, 0, 0, 1);
      V3 eyes;
      if (who.hasLips) lips = v3(who.lips.x, who.lips.y, who.lips.z);
      else if (Eyes(eyes)) lips = v3(0, dot(sub(eyes, head->get_position()), rot(qmul(head->get_rotation(), faceTurn), v3(0, 1, 0))) - 0.064f, 0.0875f);
    }
    lastRootPos = rootT->get_position();
  }

  void ApplyStance(float dt) {
    bool idle = seatBlend < 0.01f && state.rfind("Idle", 0) == 0;
    float rate = !idle && state.rfind("Dance", 0) == 0 ? 8.0f : 3.0f;
    stanceWeight += ((idle ? 1.0f : 0.0f) - stanceWeight) * damp(rate, dt);
    if (playWeight > 0) return;
    if (stanceWeight < 0.01f || !rootT || !lUpperLeg || !rUpperLeg || !lFoot || !rFoot) return;
    V3 right = rot(rootT->get_rotation(), v3(1, 0, 0));
    float spacing = dot(sub(rFoot->get_position(), lFoot->get_position()), right);
    if (!stanceLogged && stanceWeight > 0.9f) {
      stanceLogged = true;
    }
    float excess = spacing - kMaxFootSpacing;
    if (excess <= 0) return;
    auto turnIn = [&](SafePtrUnity<Transform>& upper, SafePtrUnity<Transform>& foot, float side) {
      V3 hip = upper->get_position();
      V3 toFoot = sub(foot->get_position(), hip);
      V3 want = sub(toFoot, mul(right, side * excess * 0.5f * stanceWeight));
      Q footRot = foot->get_rotation();
      upper->set_rotation(qmul(Q::FromToRotation(toFoot, want), upper->get_rotation()));
      foot->set_rotation(footRot);
    };
    turnIn(lUpperLeg, lFoot, -1);
    turnIn(rUpperLeg, rFoot, 1);
  }

  void ApplyTurnFeet(float dt, bool rootStill, bool rootJumped) {
    if (!rootT || !lUpperLeg || !rUpperLeg || !lLowerLeg || !rLowerLeg || !lFoot || !rFoot) return;
    float yaw = rootT->get_eulerAngles().y, d = std::fmod(yaw - turnYaw + 540.0f, 360.0f) - 180.0f;
    float rate = dt > 1e-4f && turnSeen ? std::abs(d) / dt : 0;
    turnYaw = yaw, turnSeen = true;
    auto is = [&](char const* p) { return state.rfind(p, 0) == 0; };
    bool standing = !is("Walk") && !is("Run") && !is("Jog") && !is("Dance") && !is("Sitting") && !is("Nap") && !is("Push");
    bool may = rootStill && standing && playWeight <= 0 && seatBlend < 0.01f && lieBlend < 0.01f && dt > 0;
    bool wasWalking = turnPrevWalk;
    turnPrevWalk = is("Walk") || is("Jog") || is("Run");
    if (wasWalking && standing) sinceStop = 0;
    else sinceStop += dt;
    if (!standing) stopHeld = false, turnAfter = 9;
    if (rootJumped || playWeight > 0) turnWeight = 0, stopHeld = false, turnAfter = 9;
    bool turning = may && rate > 20;
    if (sinceStop == 0) stopPending = true;
    if (sinceStop > 0.15f || !standing) stopPending = false;
    bool stopNow = stopPending && may;
    bool fresh = (turning && turnWeight < 0.01f) || stopNow;
    SafePtrUnity<Transform>* upper[2] = {&lUpperLeg, &rUpperLeg};
    SafePtrUnity<Transform>* lower[2] = {&lLowerLeg, &rLowerLeg};
    SafePtrUnity<Transform>* foot[2] = {&lFoot, &rFoot};
    V3 anim[2];
    Q animSole[2];
    for (int i = 0; i < 2; i++) anim[i] = (*foot[i])->get_position(), animSole[i] = (*foot[i])->get_rotation();
    if (fresh) {
      float ground = std::min(anim[0].y, anim[1].y);
      for (int i = 0; i < 2; i++) {
        turnFeet.Plant(i, anim[i]), turnSole[i] = animSole[i], turnStepping[i] = false;
        if (anim[i].y > ground + 0.025f) turnFeet.feet[i].t = 0, turnFeet.feet[i].time = 0.25f;
        turnFeet.sinceStep = 0, turnFeet.lastHome = anim[0];
      }
      turnFeet.off = 9;
      if (stopNow) turnWeight = 1, stopPending = false, stopHeld = true;
    }
    turnAfter = turning ? 0 : turnAfter + dt;
    bool want = may && (turning || ((stopHeld || turnAfter < 1.5f) && !turnFeet.Home()));
    if (turnFeet.Home() || sinceStop > 2) stopHeld = false;
    turnWeight = std::clamp(turnWeight + (want ? 12.0f : standing ? -6.0f : -15.0f) * dt, 0.0f, 1.0f);
    if (turnWeight <= 0) {
      stopHeld = false;
      return;
    }
    PlayFeet::In in;
    in.leaving = !turning;
    turnFeet.Step(anim, rot(rootT->get_rotation(), v3(1, 0, 0)), in, dt);
    float w = smoothstep(turnWeight);
    for (int i = 0; i < 2; i++) {
      auto const& f = turnFeet.feet[i];
      bool stepping = f.t >= 0;
      if (turnStepping[i] && !stepping) turnSole[i] = animSole[i];
      turnStepping[i] = stepping;
      Q sole = stepping ? slerp(turnSole[i], animSole[i], smoothstep(f.t)) : turnSole[i];
      LegTo(*upper[i], *lower[i], *foot[i], lerp(anim[i], f.now, w), slerp(animSole[i], sole, w), i == 0 ? -1.0f : 1.0f);
    }
  }
  void ApplyWalkStartFeet(float dt, bool rootStill, bool rootJumped) {
    if (!rootT || !lUpperLeg || !rUpperLeg || !lLowerLeg || !rLowerLeg || !lFoot || !rFoot) return;
    auto is = [&](char const* p) { return state.rfind(p, 0) == 0; };
    bool walking = is("Walk"), calm = playWeight <= 0 && seatBlend < 0.01f && lieBlend < 0.01f;
    if (walking && !startPrevWalk && startStanding) startT = 0, startW = 1, startLock.Reset();
    else startT += dt;
    startPrevWalk = walking;
    startStanding = !walking && calm && rootStill && !is("Run") && !is("Jog") && !is("Dance") && !is("Sitting") &&
                    !is("Nap") && !is("Push");
    if (rootJumped) startT = 9, startW = 0, turnStart = false, turnStartW[0] = turnStartW[1] = 0;
    if (dt <= 0) return;
    if (startT == 0)
      turnStartDecided = false, startRootPrev = rootT->get_position(), turnStart = false, turnStartW[0] = turnStartW[1] = 0;
    if (gTurnStartSteps && !turnStart && (turnStartDecided || startT >= 0.15f) && startW <= 0) return;
    V3 rootNow = rootT->get_position(), moved = flat(sub(rootNow, startRootPrev));
    startRootPrev = rootNow;
    Q rootRot = rootT->get_rotation();
    V3 fwd = flat(rot(rootRot, v3(0, 0, 1))), right = flat(rot(rootRot, v3(1, 0, 0)));
    float offWay = len(moved) > 1e-4f ? std::acos(std::clamp(dot(norm(moved), norm(fwd)), -1.0f, 1.0f)) * RAD : 0;
    SafePtrUnity<Transform>* upper[2] = {&lUpperLeg, &rUpperLeg};
    SafePtrUnity<Transform>* lower[2] = {&lLowerLeg, &rLowerLeg};
    SafePtrUnity<Transform>* foot[2] = {&lFoot, &rFoot};
    V3 anim[2], held[2];
    for (int i = 0; i < 2; i++) anim[i] = (*foot[i])->get_position();
    if (!turnStartDecided && walking && startT < 0.15f && len(moved) > 1e-4f) {
      turnStartDecided = true;
      if (gTurnStartSteps && offWay > 70 && startW > 0) {
        startLock.Step(anim, rootNow.y, dt, held);
        for (int i = 0; i < 2; i++) {
          turnStartFeet.Plant(i, lerp(anim[i], held[i], startW)), turnStartW[i] = 1;
          turnStartLow[i] = anim[i].y - rootNow.y;
        }
        turnStartFeet.sinceStep = 0, turnStartFeet.lastHome = anim[0], turnStartFeet.off = 9;
        turnStartBand = offWay < 150, turnStartFeet.tune.overlap = turnStartBand ? 0.8f : 1.0f;
        turnStartYaw = std::atan2(fwd.x, fwd.z) * RAD;
        turnStart = true, turnStartAligned = false, turnStartT = 0, startW = 0, startT = 9;
      }
    }
    if (turnStart) {
      turnStartT += dt;
      bool ok = walking && calm && turnStartT < 2.5f;
      float yaw = std::atan2(fwd.x, fwd.z) * RAD, turnRate = std::remainder(yaw - turnStartYaw, 360.0f) / dt;
      turnStartYaw = yaw;
      if (offWay > 0 && offWay < (turnStartBand && turnStartT < 0.9f ? 12 : 60)) turnStartAligned = true;
      if (!turnStartAligned && ok) {
        PlayFeet::In in;
        if (turnStartBand) {
          float d = std::clamp(turnRate * 0.3f, -45.0f, 45.0f) * DEG, c = std::cos(d), sn = std::sin(d);
          V3 vel = mul(moved, 1 / dt);
          in.hasSoon = true;
          for (int i = 0; i < 2; i++) {
            V3 o = sub(anim[i], rootNow);
            in.soon[i] = add(add(rootNow, v3(o.x * c + o.z * sn, o.y, -o.x * sn + o.z * c)), mul(vel, 0.3f));
          }
        }
        turnStartFeet.Step(anim, right, in, dt);
      } else if (turnStartFeet.feet[0].t >= 0 || turnStartFeet.feet[1].t >= 0) {
        PlayFeet::In in;
        in.noNewSteps = true;
        turnStartFeet.Step(anim, right, in, dt);
      }
      for (int i = 0; i < 2; i++) {
        float h = anim[i].y - rootNow.y;
        turnStartLow[i] = std::min(turnStartLow[i], h);
        bool clipUp = h > turnStartLow[i] + 0.025f;
        if (!ok) turnStartW[i] = std::max(0.0f, turnStartW[i] - dt / 0.12f);
        else if (turnStartAligned && turnStartFeet.feet[i].t < 0 && clipUp) turnStartW[i] = std::max(0.0f, turnStartW[i] - dt / 0.12f);
        if (turnStartW[i] > 0)
          LegTo(*upper[i], *lower[i], *foot[i], lerp(anim[i], turnStartFeet.feet[i].now, smoothstep(turnStartW[i])),
                (*foot[i])->get_rotation(), i == 0 ? -1.0f : 1.0f);
      }
      if (turnStartW[0] <= 0 && turnStartW[1] <= 0) turnStart = false;
      return;
    }
    float want = walking && calm && startT < 1.0f ? smoothstep((1.0f - startT) / 0.2f) : 0.0f;
    startW = std::max(want, startW - dt / 0.12f);
    if (startW <= 0) return;
    float w = startW;
    startLock.Step(anim, rootNow.y, dt, held);
    for (int i = 0; i < 2; i++)
      LegTo(*upper[i], *lower[i], *foot[i], lerp(anim[i], held[i], w), (*foot[i])->get_rotation(), i == 0 ? -1.0f : 1.0f);
  }
  void LogWalkFeet(float dt, bool rootJumped) {
    auto& g = walkLog;
    bool walking = state.rfind("Walk", 0) == 0 && rootT && lFoot && rFoot && dt > 0 && !rootJumped;
    static int const tiredId = UnityEngine::Animator::StringToHash("WalkTired");
    if (!walking) {
      if (g.t >= 1.0f) {
        float tired = g.tired / g.t;
      }
      if (g.t > 0 || g.seen) g = {};
      return;
    }
    V3 root = rootT->get_position(), now[2] = {lFoot->get_position(), rFoot->get_position()};
    bool hasClip = g.hasClip;
    if (g.t < 0.3f) g.startMode = std::max(g.startMode, turnStart ? 2 : startW > 0 ? 1 : 0);
    if (g.seen) {
      g.t += dt, g.dist += len(flat(sub(root, g.root))), g.clip += wantSpeed * dt;
      if (animator && HasWalkBlend()) g.tired += animator->GetFloat(tiredId) * dt;
      V3 went = flat(sub(root, g.root));
      float off = 0;
      if (len(went) > 1e-4f) {
        V3 f = flat(rot(rootT->get_rotation(), v3(0, 0, 1)));
        float c = std::clamp(dot(norm(went), norm(f)), -1.0f, 1.0f);
        off = std::acos(c) * RAD;
        g.offSum += off * len(went), g.offMost = std::max(g.offMost, off);
      }
      for (int i = 0; i < 2; i++) {
        float h = now[i].y - root.y;
        g.low[i] = std::min(g.low[i] + 0.06f * dt, h);
        bool down = h < g.low[i] + 0.01f && g.lastH[i] < g.low[i] + 0.01f;
        if (down) g.downT += dt;
        float d = len(flat(sub(now[i], g.last[i])));
        if (down) g.skate += d, g.run[i] += d, g.longest = std::max(g.longest, g.run[i]);
        else g.run[i] = 0;
        if (down && off > 30) g.skateOff += d;
        if (down && g.t <= 1.0f) g.skateFirst += d;
        if (hasClip && g.hadClip) {
          float hc = g.clipNow[i].y - root.y;
          g.clipLow[i] = std::min(g.clipLow[i] + 0.06f * dt, hc);
          if (hc < g.clipLow[i] + 0.01f && g.clipLastH[i] < g.clipLow[i] + 0.01f) g.clipSkate += len(flat(sub(g.clipNow[i], g.clipLast[i])));
        }
      }
    }
    for (int i = 0; i < 2; i++) {
      g.last[i] = now[i], g.lastH[i] = now[i].y - root.y;
      if (!g.seen) g.low[i] = g.lastH[i];
      if (hasClip) {
        g.clipLast[i] = g.clipNow[i], g.clipLastH[i] = g.clipNow[i].y - root.y;
        if (!g.hadClip) g.clipLow[i] = g.clipLastH[i];
      }
    }
    g.hadClip = hasClip;
    g.root = root, g.seen = true;
  }
  void LegTo(SafePtrUnity<Transform>& upper, SafePtrUnity<Transform>& lower, SafePtrUnity<Transform>& foot, V3 target, Q sole, float side) {
    V3 H = upper->get_position(), K = lower->get_position(), A = foot->get_position();
    float a = len(sub(K, H)), b = len(sub(A, K));
    if (a < 1e-3f || b < 1e-3f) return;
    if (len(sub(target, A)) > 0.002f) {
      V3 to = sub(target, H);
      float d = std::clamp(len(to), std::abs(a - b) + 0.01f, (a + b) * 0.998f);
      V3 line = norm(sub(A, H)), kh = sub(K, H);
      V3 bend = sub(kh, mul(line, dot(kh, line)));
      Q body = rootT->get_rotation();
      V3 straight = add(rot(body, v3(0, 0, 1)), mul(rot(body, v3(1, 0, 0)), 0.18f * side));
      V3 dir = norm(to), hint = add(bend, mul(straight, 0.03f));
      V3 pole = sub(hint, mul(dir, dot(hint, dir)));
      pole = len(pole) > 1e-3f ? norm(pole) : rot(rootT->get_rotation(), v3(0, 0, 1));
      float c = std::clamp((a * a + d * d - b * b) / (2 * a * d), -1.0f, 1.0f);
      V3 knee = add(H, add(mul(dir, a * c), mul(pole, a * std::sqrt(1 - c * c))));
      upper->set_rotation(qmul(Q::FromToRotation(sub(K, H), sub(knee, H)), upper->get_rotation()));
      K = lower->get_position(), A = foot->get_position();
      lower->set_rotation(qmul(Q::FromToRotation(sub(A, K), sub(add(H, mul(dir, d)), K)), lower->get_rotation()));
    }
    foot->set_rotation(sole);
  }

  void ApplyFoldArms(float dt) {
    bool folded = seatBlend < 0.01f && state == "Idle_FoldArms_Loop";
    foldWeight += ((folded ? 1.0f : 0.0f) - foldWeight) * damp(3.0f, dt);
    if (foldWeight < 0.01f) foldStacked = false, stackWeight = 0;
    if (foldWeight < 0.01f || !rootT || !upperArm || !lowerArm || !hand || !leftUpperArm || !leftLowerArm || !leftHand)
      return;
    Q bodyRot = rootT->get_rotation();
    V3 right = rot(bodyRot, v3(1, 0, 0)), fwd = rot(bodyRot, v3(0, 0, 1)), up = v3(0, 1, 0);
    if (!foldStacked && foldWeight > 0.95f && reached[0] <= 0 && reached[1] <= 0 && animator &&
        !animator->IsInTransition(0)) {
      V3 midL = mul(add(leftLowerArm->get_position(), leftHand->get_position()), 0.5f);
      V3 midR = mul(add(lowerArm->get_position(), hand->get_position()), 0.5f);
      foldOnTop = midL.y >= midR.y ? 1.0f : -1.0f;
      foldInFront = dot(sub(midL, midR), fwd) >= 0 ? 1.0f : -1.0f;
      foldStacked = true;
    }
    stackWeight += ((foldStacked ? 1.0f : 0.0f) - stackWeight) * damp(4.0f, dt);
    auto spread = [&](SafePtrUnity<Transform>& upper, SafePtrUnity<Transform>& h, float side, float sign, float reach) {
      float w = foldWeight * (1.0f - reach);
      if (w < 0.005f) return;
      V3 toHand = sub(h->get_position(), upper->get_position());
      V3 stack = add(mul(up, sign * foldOnTop * kFoldArmsStackUp), mul(fwd, sign * foldInFront * kFoldArmsStackFwd));
      V3 delta = add(mul(right, side * kFoldArmsOpen), mul(stack, stackWeight));
      upper->set_rotation(qmul(Q::FromToRotation(toHand, add(toHand, mul(delta, w))), upper->get_rotation()));
    };
    spread(leftUpperArm, leftHand, -1, 1, reached[0]);
    spread(upperArm, hand, 1, -1, reached[1]);
  }

  void SetupGrip(UnityEngine::Animator* anim, std::string const& name) {
    V3 fwd = rot(rootT->get_rotation(), v3(0, 0, 1));
    for (int i = 0; i < 2; i++) {
      auto& g = grips[i];
      auto& u = i ? upperArm : leftUpperArm;
      auto& l = i ? lowerArm : leftLowerArm;
      auto& h = i ? hand : leftHand;
      auto& middle = i ? rMiddle : lMiddle;
      auto& index = i ? rIndex : lIndex;
      auto& little = i ? rLittle : lLittle;
      if (!u || !l || !h || !middle || !index || !little) continue;
      auto rest = [](Transform* bone, V3 along, V3 up) {
        Q toLocal = inv(bone->get_rotation());
        return inv(Q::LookRotation(rot(toLocal, along), rot(toLocal, up)));
      };
      V3 elbow = l->get_position(), wrist = h->get_position(), palm = sub(middle->get_position(), wrist);
      g.upperRest = rest(u.ptr(), sub(elbow, u->get_position()), fwd);
      g.foreRest = rest(l.ptr(), sub(wrist, elbow), fwd);
      g.handRest = rest(h.ptr(), palm, sub(index->get_position(), little->get_position()));
      g.palm = len(palm);
      int first = static_cast<int>(i ? HumanBodyBones::RightThumbProximal : HumanBodyBones::LeftThumbProximal);
      for (int f = 0; f < 5; f++)
        for (int j = 0; j < 3; j++) g.fingers[f][j] = anim->GetBoneTransform(HumanBodyBones(first + f * 3 + j));
      auto who = Characters::For(name);
      auto mine = [&](Characters::Point p) { return v3(i ? p.x : -p.x, p.y, p.z); };
      for (int f = 0; f < 5; f++) {
        auto& a = g.fingers[f][0];
        auto& b = g.fingers[f][1];
        auto& c = g.fingers[f][2];
        g.tip[f] = v3(0, 1, 0);
        if (!a || !b || !c) continue;
        auto cross = [](V3 p, V3 q) { return v3(p.y * q.z - p.z * q.y, p.z * q.x - p.x * q.z, p.x * q.y - p.y * q.x); };
        V3 first = norm(sub(b->get_position(), a->get_position())), second = norm(sub(c->get_position(), b->get_position()));
        V3 axis = cross(first, second), along = norm(c->get_localPosition()), points = rot(c->get_rotation(), along);
        if (len(axis) < 0.05f || (dot(cross(second, points), axis) >= 0 && dot(second, points) > 0)) g.tip[f] = along;
        else if (who.hasTips) g.tip[f] = mine(f == 0 ? who.thumbTip : who.fingerTip);
        else g.tip[f] = rot(inv(c->get_rotation()), rot(Q::AngleAxis(45, norm(axis)), second));
      }
      g.usable = g.palm > 0.02f;
      g.thumbBound = g.fingers[0][0] && g.fingers[0][1] && g.fingers[0][2];
      for (int j = 0; j < 3 && g.thumbBound; j++) g.thumbBind[j] = g.fingers[0][j]->get_localRotation();
    }
  }

  void UntwistThumb(int i) {
    auto& g = grips[i];
    if (!g.usable || !g.thumbBound) return;
    for (int j = 0; j < 3; j++) {
      auto& b = g.fingers[0][j];
      if (!b) return;
      V3 ax = j < 2 ? norm(g.fingers[0][j + 1]->get_localPosition()) : norm(g.tip[0]);
      Q d = qmul(inv(g.thumbBind[j]), b->get_localRotation());
      float along = d.x * ax.x + d.y * ax.y + d.z * ax.z;
      Q tw{along * ax.x, along * ax.y, along * ax.z, d.w};
      float m = std::sqrt(tw.x * tw.x + tw.y * tw.y + tw.z * tw.z + tw.w * tw.w);
      if (m < 1e-6f) continue;
      tw = Q{tw.x / m, tw.y / m, tw.z / m, tw.w / m};
      Q child = j < 2 ? g.fingers[0][j + 1]->get_rotation() : Q{0, 0, 0, 1};
      b->set_localRotation(qmul(g.thumbBind[j], qmul(d, inv(tw))));
      if (j < 2) g.fingers[0][j + 1]->set_rotation(child);
    }
  }
  void LimitFingers(int i) {
    auto& g = grips[i];
    auto& h = i ? hand : leftHand;
    if (!h || !g.usable) return;
    Q fr = qmul(h->get_rotation(), inv(g.handRest));
    V3 p = rot(fr, v3(i ? -1.0f : 1.0f, 0, 0));
    auto cross = [](V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); };
    V3 hinge = norm(cross(rot(fr, v3(0, 0, 1)), p));
    auto soft = [](float b, float lo, float hi) {
      constexpr float kOver = 8;
      return b > hi ? hi + kOver * std::tanh((b - hi) / kOver) : b < lo ? lo - kOver * std::tanh((lo - b) / kOver) : b;
    };
    for (int n = 0; n < 5; n++) {
      V3 axis = hinge;
      if (n == 0) {
        if (!g.fingers[0][0] || !g.fingers[0][1]) continue;
        V3 s = sub(g.fingers[0][1]->get_position(), g.fingers[0][0]->get_position()), c = cross(s, p);
        if (len(c) >= 0.25f * len(s)) axis = norm(c);
      }
      float middle = 0;
      for (int j = 1; j < 3; j++) {
        auto& bone = g.fingers[n][j];
        auto& before = g.fingers[n][j - 1];
        if (!bone || !before) break;
        V3 parent = sub(bone->get_position(), before->get_position());
        V3 own = j == 2 ? rot(bone->get_rotation(), g.tip[n]) : g.fingers[n][2] ? sub(g.fingers[n][2]->get_position(), bone->get_position()) : v3(0, 0, 0);
        if (len(own) < 1e-5f) break;
        V3 a = sub(parent, mul(axis, dot(parent, axis))), b = sub(own, mul(axis, dot(own, axis)));
        if (len(a) < 1e-6f || len(b) < 1e-6f) break;
        float bend = std::atan2(dot(cross(a, b), axis), dot(a, b)) * RAD;
        if (bend < -120) bend += 360;
        if (j == 1) middle = bend;
        float hi = n == 0 ? (j == 1 ? 70 : std::clamp(20 + 0.8f * std::min(middle, 70.0f), 20.0f, 80.0f))
                          : (j == 1 ? 110 : std::clamp(15 + 0.8f * std::min(middle, 110.0f), 15.0f, 80.0f));
        float to = soft(bend, 0, hi);
        if (std::abs(to - bend) > 0.01f) bone->set_rotation(qmul(Q::AngleAxis(to - bend, axis), bone->get_rotation()));
      }
    }
  }

  void OpenShape(int i, float w, float relaxed, bool rest = false) {
    auto& g = grips[i];
    auto& h = i ? hand : leftHand;
    if (!h || !g.usable || w <= 0) return;
    Q frame = qmul(h->get_rotation(), inv(g.handRest));
    V3 f = rot(frame, v3(0, 0, 1)), k = rot(frame, v3(0, 1, 0)), p = rot(frame, v3(i ? -1.0f : 1.0f, 0, 0));
    auto turn = [&](SafePtrUnity<Transform>& bone, V3 from, V3 to) {
      if (len(from) < 1e-4f || len(to) < 1e-4f) return;
      Q was = bone->get_localRotation();
      bone->set_rotation(qmul(Q::FromToRotation(from, to), bone->get_rotation()));
      if (w < 0.999f) bone->set_localRotation(slerp(was, bone->get_localRotation(), w));
    };
    auto own = [&](int finger, int j) {
      auto& bones = g.fingers[finger];
      if (j == 2) return rot(bones[2]->get_rotation(), g.tip[finger]);
      if (bones[j + 1]) return sub(bones[j + 1]->get_position(), bones[j]->get_position());
      return sub(bones[j]->get_position(), bones[j]->get_parent()->get_position());
    };
    constexpr float kSpread[5] = {0, 8, 1.5f, -5, -13};
    constexpr float kFlat = 2, kRelaxed[3] = {10, 26, 36};
    for (int n = 1; n < 5; n++) {
      V3 out = add(mul(f, std::cos(kSpread[n] / RAD)), mul(k, std::sin(kSpread[n] / RAD)));
      for (int j = 0; j < 3 && g.fingers[n][j]; j++) {
        constexpr float kRest[3] = {20, 44, 66};
        float a = (rest ? kRest[j] * (0.8f + 0.08f * n) : kFlat + (kRelaxed[j] * (0.68f + 0.12f * n) - kFlat) * relaxed) / RAD;
        turn(g.fingers[n][j], own(n, j), add(mul(out, std::cos(a)), mul(p, std::sin(a))));
      }
    }
    V3 flatThumb = add(add(mul(f, 0.76f), mul(k, 0.64f)), mul(p, 0.1f));
    V3 restThumb[3] = {add(add(mul(f, 0.78f), mul(k, 0.24f)), mul(p, 0.58f)), add(add(mul(f, 0.9f), mul(k, 0.16f)), mul(p, 0.42f)),
                       add(add(mul(f, 0.94f), mul(k, 0.1f)), mul(p, 0.32f))};
    float r = rest ? 1 : relaxed;
    for (int j = 0; j < 3 && g.fingers[0][j]; j++) turn(g.fingers[0][j], own(0, j), norm(lerp(flatThumb, restThumb[j], r)));
  }
  static bool Resting(std::string_view s) {
    for (auto r : {"Idle_Loop", "Idle_Female_Loop", "Idle_Talking_Loop", "Idle_Catwalk_Loop", "Idle_Happy_Loop", "Idle_No_Loop",
                   "Idle_FoldArms_Loop", "Sitting_Idle_Loop", "Sitting_Talking_Loop", "Walk_Loop", "Walk_Blend", "Walk_Back_Loop",
                   "Walk_Tired_Loop", "Walk_Formal_Loop", "WalkFwd", "WalkTired", "Crouch_Idle_Loop"})
      if (s == r) return true;
    return false;
  }
  float restHands = 0;

  void ApplyFingers(float dt) {
    gripDt = std::clamp(dt, 0.001f, 0.05f);
    float restWant = Resting(state) ? 1 - upperWeight : 0;
    restHands += std::clamp(restWant - restHands, -3 * dt, 3 * dt);
    for (int i = 0; i < 2; i++) {
      auto& g = grips[i];
      auto& h = i ? hand : leftHand;
      LimitFingers(i);
      UntwistThumb(i);
      OpenShape(i, smoothstep(restHands), 1, true);
      struct AtEnd {
        std::function<void()> f;
        ~AtEnd() { f(); }
      } atEnd{[this, i] { UntwistThumb(i); }};
      if (g.held <= 0) g.solver.Reset();
      g.closed += std::clamp(g.held - g.closed, -8 * dt, 8 * dt);
      g.held = 0;
      float open = g.open, thumbs = g.closed < 0.01f ? g.thumb : 0;
      int shape = g.shape;
      g.open = g.thumb = 0, g.shape = -1;
      if (!h || !g.usable) continue;
      bool flat = open > 0.01f && open >= g.closed;
      if (thumbs > open) flat = false;
      else thumbs = 0;
      if (!flat && thumbs < 0.01f && g.closed < 0.01f) continue;
      float w = thumbs > 0 ? thumbs : flat ? open : smoothstep(g.closed);
      Q hr = h->get_rotation(), frame = qmul(hr, inv(g.handRest));
      V3 f = rot(frame, v3(0, 0, 1)), k = rot(frame, v3(0, 1, 0)), p = rot(frame, v3(i ? -1.0f : 1.0f, 0, 0));
      V3 H = add(h->get_position(), rot(hr, g.handle)), D = rot(hr, g.blade);
      auto turn = [&](SafePtrUnity<Transform>& bone, V3 from, V3 to) {
        if (len(from) < 1e-4f || len(to) < 1e-4f) return;
        Q was = bone->get_localRotation();
        bone->set_rotation(qmul(Q::FromToRotation(from, to), bone->get_rotation()));
        if (w < 0.999f) bone->set_localRotation(slerp(was, bone->get_localRotation(), w));
      };
      auto segment = [&](int finger, int j) {
        auto& bones = g.fingers[finger];
        if (j < 2 && bones[j + 1]) return sub(bones[j + 1]->get_position(), bones[j]->get_position());
        return sub(bones[j]->get_position(), bones[j]->get_parent()->get_position());
      };
      if (thumbs > 0) {
        auto own = [&](int finger, int j) {
          auto& bone = g.fingers[finger][j];
          return j == 2 ? rot(bone->get_rotation(), g.tip[finger]) : segment(finger, j);
        };
        constexpr float kCurl[3] = {78, 172, 232};
        for (int n = 1; n < 5; n++) {
          if ((shape == 2 && n <= 2) || (shape > 10 && n <= shape - 10)) {
            float spread = (shape == 2 ? (n == 1 ? 15.0f : -13.0f) : n == 1 ? 9.0f : n == 2 ? -7.0f : -20.0f) / RAD;
            for (int j = 0; j < 3 && g.fingers[n][j]; j++) turn(g.fingers[n][j], own(n, j), add(mul(f, std::cos(spread)), mul(k, std::sin(spread))));
            continue;
          }
          for (int j = 0; j < 3 && g.fingers[n][j]; j++)
            turn(g.fingers[n][j], own(n, j), add(mul(f, std::cos(kCurl[j] / RAD)), mul(p, std::sin(kCurl[j] / RAD))));
        }
        V3 thumb[3] = {add(add(mul(f, 0.45f), mul(k, 0.85f)), mul(p, 0.15f)), add(k, mul(f, -0.02f)), add(k, mul(f, -0.22f))};
        if (shape >= 0)
          thumb[0] = add(add(mul(f, 0.6f), mul(k, 0.15f)), mul(p, 0.75f)), thumb[1] = add(add(mul(f, 0.35f), mul(k, -0.6f)), mul(p, 0.7f)),
          thumb[2] = add(add(mul(f, 0.05f), mul(k, -0.92f)), mul(p, 0.35f));
        float fingersW = w;
        if (shape >= 0) w = std::min(1.0f, 1.6f * w);
        for (int j = 0; j < 3 && g.fingers[0][j]; j++) turn(g.fingers[0][j], own(0, j), norm(thumb[j]));
        w = fingersW;
        continue;
      }
      if (flat) {
        OpenShape(i, w, g.relaxed);
        continue;
      }
      constexpr float kRound = 0.0205f;
      constexpr float kLeast[3] = {12, 20, 15}, kMost[3] = {88, 105, 75};
      float along = std::min(1.1f, dot(D, f) / std::max(0.35f, dot(D, k)));
      for (int n = 1; n < 5; n++) {
        float before = 0;
        for (int j = 0; j < 3; j++) {
          auto& bone = g.fingers[n][j];
          if (!bone) break;
          V3 to = sub(H, bone->get_position());
          to = sub(to, mul(f, along * dot(to, k)));
          float x = dot(to, f), y = dot(to, p), d = std::max(1e-4f, std::sqrt(x * x + y * y));
          float a = (std::atan2(y, x) - std::asin(std::min(1.0f, kRound / d))) * RAD;
          while (a < before - 180) a += 360;
          while (a > before + 180) a -= 360;
          a = before + std::clamp(a - before, kLeast[j], kMost[j]);
          before = a;
          turn(bone, segment(n, j), add(mul(f, std::cos(a / RAD)), mul(p, std::sin(a / RAD))));
        }
      }
      constexpr float kThumbAhead[3] = {0.028f, 0.05f, 0.075f}, kThumbOut[3] = {1.1f, 1.0f, 0.9f};
      V3 off = norm(sub(p, mul(D, dot(p, D))));
      for (int j = 0; j < 3; j++) {
        auto& bone = g.fingers[0][j];
        if (!bone) break;
        V3 to = add(H, add(mul(D, kThumbAhead[j]), mul(off, kRound * kThumbOut[j])));
        turn(bone, segment(0, j), sub(to, bone->get_position()));
      }
    }
  }

  void ApplySeatOffset() {
    if (!character) return;
    V3 at = mul(lerp(seatOffset, kLieOffset, lieBlend), seatBlend);
    float hop = running ? 0 : hopLift * (1 - seatBlend);
    character->set_localPosition(hop > 0 ? add(at, v3(0, hop, 0)) : at);
  }

  void CalibrateSeat() {
    if (calibrated || seatBlend < 0.999f || lieBlend > 0 || !hips || !rootT || !animator) return;
    bool sittingLoop = state.rfind("Sitting_", 0) == 0 && state.find("Enter") == std::string::npos &&
                       state.find("Exit") == std::string::npos;
    if (!sittingLoop || animator->IsInTransition(0)) {
      settleFrames = 0;
      return;
    }
    if (++settleFrames < 3) return;
    V3 hipsLocal = rootT->InverseTransformPoint(hips->get_position());
    V3 raw = sub(hipsLocal, seatOffset);
    seatOffset = v3(-raw.x, (kSeatTop + kHipsAboveSeat) - raw.y, (-kHipsBackFromSeatCentre) - raw.z);
    calibrated = true;
    ApplySeatOffset();
    springs.Reset();
  }

  SafePtrUnity<Transform> rootT, character, head, neck, chest, hips, upperArm, lowerArm, hand, leftUpperArm, leftLowerArm,
      leftHand;
  float besideLeg = 0;
  float besideTo[5] = {};
  float emptyOut[2] = {0, 0};
  SafePtrUnity<Transform> lUpperLeg, rUpperLeg, lLowerLeg, rLowerLeg, lFoot, rFoot;
  Q danceTurn{0, 0, 0, 1};
  V3 danceFrom{0, 0, 0}, danceTo{0, 0, 0};
  float playWeight = 0;
  static constexpr float kCarry = 0.5f;
  struct BodyLog {
    float t = 0, lean = 0, hips = 0, leanMost = 0, hipsMost = 0, turn = 0, turnMost = 0;
  } bodyLog;
  FootLock startLock{FootLock::Tune{0.025f, 99.0f, 0.20f, 0.12f}};
  float startT = 9, startW = 0;
  PlayFeet turnStartFeet;
  bool turnStart = false, turnStartAligned = false, turnStartDecided = true;
  float turnStartW[2] = {}, turnStartLow[2] = {}, turnStartT = 0, turnStartYaw = 0;
  bool turnStartBand = false;
  V3 startRootPrev{0, 0, 0};
  bool startPrevWalk = false, startStanding = false;
  PlayFeet turnFeet;
  Q turnSole[2];
  bool turnStepping[2] = {}, turnSeen = false, turnPrevWalk = false;
  float sinceStop = 9;
  bool stopPending = false, stopHeld = false;
  float turnWeight = 0, turnYaw = 0, turnAfter = 9;
  struct WalkLog {
    bool seen = false;
    float t = 0, dist = 0, clip = 0, tired = 0, skate = 0, skateOff = 0, skateFirst = 0, downT = 0, clipSkate = 0, clipLow[2] = {}, clipLastH[2] = {}, offSum = 0, offMost = 0, longest = 0, low[2] = {9, 9}, lastH[2] = {}, run[2] = {};
    V3 root{0, 0, 0}, last[2]{}, clipNow[2]{}, clipLast[2]{};
    bool hasClip = false, hadClip = false;
    int startMode = 0;
  } walkLog;
  struct FootLog {
    bool on = false, started = false, stepping[2] = {};
    int steps = 0;
    float t = 0, both = 0, slid = 0, slideMost = 0, trail = 0, drift = 0, hips = 0;
    V3 spot{0, 0, 0};
  } footLog;
  PlayFeet playFeet;
  PlayFeet::Foot* const feet = playFeet.feet;
  bool running = false, runSeen = false;
  float runLean = 0, runClip = 0, runFor = 0;
  bool feminine = false;
  SafePtrUnity<Transform> eyeL, eyeR;
  Q faceTurn{0, 0, 0, 1};
  V3 lips{0, -0.0140f, 0.0875f};
  float runArms = 0;
  int runSamples = 0;
  V3 runRel[2] = {{0, 0, 0}, {0, 0, 0}};
  V3 playRoot{0, 0, 0};
  V3 footWas[2] = {{0, 0, 0}, {0, 0, 0}}, footRoot{0, 0, 0}, footBody{0, 0, 0};
  bool footSeen = false;
  float footLogIn = 0;

  SafePtrUnity<Transform> rightShoulder, leftShoulder;
  SafePtrUnity<Transform> lMiddle, rMiddle;
  SafePtrUnity<Transform> lIndex, rIndex, lLittle, rLittle;
  SafePtrUnity<Transform> spine;
  float stanceWeight = 0;
  bool stanceLogged = false;
  float foldWeight = 0, stackWeight = 0, foldOnTop = 1, foldInFront = 1;
  bool foldStacked = false;
  float reached[2] = {0, 0};
  struct Grip {
    bool usable = false;
    ArmGrip solver;
    Q upperRest, foreRest, handRest;
    float palm = 0;
    SafePtrUnity<Transform> fingers[5][3];
    V3 handle{0, 0, 0}, blade{0, 1, 0};
    float held = 0, closed = 0;
    float open = 0, relaxed = 0;
    float thumb = 0;
    int shape = -1;
    V3 tip[5];
    Q thumbBind[3];
    bool thumbBound = false;
  };
  Grip grips[2];
  float gripDt = 1 / 72.0f;
  SafePtrUnity<UnityEngine::Animator> animator;
  SpringBones springs;
  std::vector<SafePtrUnity<UnityEngine::GameObject>> worn;
  struct OnHead {
    SafePtrUnity<UnityEngine::Transform> at;
    UnityEngine::Vector3 mid, half;
  };
  std::vector<OnHead> onHead;
  std::vector<Blink> blinks;
  float lastBlink = -1;
  std::unordered_map<std::string, float> clipLengths;
  std::string state;
  mutable int walkBlend = -1;
  float walkFwd = 1, walkFwdFresh = 0, walkTired = 0;
  float hopLift = 0;
  std::string pausedState;
  bool realTime = false;
  mutable char const* upperAsked = nullptr;
  mutable bool upperHas = false;
  mutable int runLoop = -1;
  mutable int upperLayer = -2;
  std::string upperState;
  float upperWeight = 0;
  static constexpr float kLongFrame = 0.1f;
  float wantSpeed = 1, frameScale = 1;
  static constexpr float kHeavySlow = 0.22f;
  float heavy = 0, heavyWant = 0, speedSet = 1;
  float pausedAt = 0, pausedSpeed = 1, pausedFade = 0, pausedOffset = 0;
  V3 seatOffset{0, -0.02f, 0.20f};
  float seatBlend = 0, lieBlend = 0;
  bool calibrated = false;
  int settleFrames = 0;
  V3 lastRootPos;
};
}

Body* CreateHumanoidBody(Transform* parent, std::string const& character) {
  auto prefab = Content::Character(character);
  if (!prefab) return nullptr;
  return new HumanoidBody(parent, prefab, character);
}
}
