#pragma once
#include <string>
#include <vector>

#include "Npc/SpringBones.hpp"

#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"

namespace PalSaber {
inline bool gTurnStartSteps = true;
inline bool gPlayInControl = true;

struct WornItem {
  std::string prop, spot;
};

class Body {
 public:
  virtual ~Body() = default;
  virtual UnityEngine::Transform* Root() = 0;
  virtual UnityEngine::Transform* HeadPivot() = 0;
  virtual bool Lips(M::V3& at, M::Q& face) { return false; }
  virtual bool Eyes(M::V3& at) { return false; }
  virtual bool Alive() = 0;
  virtual void SetVisible(bool visible) = 0;
  virtual UnityEngine::GameObject* Model() { return nullptr; }
  virtual bool HasState(char const* state) const { return false; }
  virtual void CrossFade(char const* state, float fade, float at = 0) {}
  virtual float StateLength(char const* state, float fallback) const { return fallback; }
  virtual void SetSeatBlend(float blend) {}
  virtual void Wear(std::vector<WornItem> const& items) {}
  virtual bool WornTop(float& y) { return false; }
  virtual void SetLieBlend(float blend) {}
  virtual void SetSpeed(float speed) {}
  virtual void BeforeAnimate(float gameDt, float realDt) {}
  virtual void SetHeavy(float heavy) {}
  virtual float Slowed() const { return 1; }
  virtual void SetWalkForward(float forward) {}
  virtual void SetWalkTired(float tired) {}
  virtual float WalkClipSpeed() const { return 0.85f; }
  virtual void SetHop(float lift) {}
  virtual void SetRun(bool on, float lean) {}
  virtual float RunClipSpeed() const { return 0; }
  virtual char const* RunState() const { return "Jog_Fwd_Loop"; }
  virtual void PauseIdle(char const* idle) {}
  virtual void RealTime(bool on) {}
  virtual bool HasUpper(char const* state) const { return false; }
  virtual void UpperBody(char const* state, float weight) {}
  virtual void ApplyHead(M::Q localRotation) = 0;
  virtual void ApplyBlink(float closure) = 0;
  virtual void ApplyBreath(float breath) = 0;
  virtual void ApplyBow(float degrees) {}
  virtual void ApplyFullBow(float degrees, float hands, bool atSides = false) { ApplyBow(degrees); }
  virtual void ApplyCurtsy(float weight, float depth, float hands) {}
  virtual void ApplyPump(bool right, float dip, float twist) {}
  struct StretchBack {
    float side = 0, twist = 0, back = 0;
    float lift[2] = {0, 0}, round[2] = {0, 0};
    bool hang = false;
  };
  virtual void ApplyStretchBack(StretchBack const& s) {}
  virtual void ApplyHipShift(float side) {}
  virtual bool Feminine() const { return false; }
  virtual bool RunFist(bool right, M::V3& pos, float& weight) const { return weight = 0, false; }
  virtual void PostUpdate(float dt) {}
  virtual void ApplyWave(float weight, float phase) {}
  virtual bool HandPosition(bool right, M::V3& out) { return false; }
  virtual bool PalmPosition(bool right, M::V3& out) { return HandPosition(right, out); }
  virtual bool HandFrame(bool right, M::V3& wrist, M::Q& frame, float& palm) { return false; }
  virtual bool FingerLength(bool right, float& out) { return false; }
  virtual bool HipsPosition(M::V3& out) { return false; }
  virtual bool ShoulderPosition(bool right, M::V3& out) { return false; }
  virtual void ApplyReach(bool right, M::V3 target, float weight) {}
  virtual void ApplyReachBent(bool right, M::V3 target, M::V3 elbow, float weight) { ApplyReach(right, target, weight); }
  virtual void FacePalm(bool right, M::V3 normal, M::V3 fingers, float weight) {}
  struct GripInfo {
    float flex = 0, side = 0, twist = 0;
    float over = 0;
    float before = 0;
    float gap = 0;
  };
  virtual bool GripSaber(bool right, M::V3 handle, M::Q saber, float weight, GripInfo* info = nullptr) {
    ApplyReach(right, handle, weight);
    return false;
  }
  virtual void HoldHandle(bool right, float hold, M::V3 at, M::V3 dir, float aim) {}
  virtual void CarryHandle(bool right, M::V3 shift, M::V3 dir, M::V3 want, float weight) {}
  virtual bool BesideLegs(bool right, float& out) { return false; }
  virtual bool HeldHandle(bool right, M::V3& at, M::V3& dir) { return false; }
  virtual void OpenHand(bool right, float weight, float relaxed = 0) {}
  virtual void ThumbHand(bool right, float weight) {}
  virtual void HandShape(bool right, int shape, float weight) {}
  virtual bool ArmReach(bool right, float& out) { return false; }
  struct PlayPose {
    float weight = 0;
    M::V3 shift{0, 0, 0};
    M::V3 lean{0, 0, 0};
    M::V3 roomShift{0, 0, 0}, roomLean{0, 0, 0};
    float crouch = 0;
    float twist = 0;
    float sway = 0;
    float bounce = 0;
    float beatEvery = 0, beatIn = 0;
    float heel[2] = {0, 0};
    float out[2] = {0, 0};
    float hipRoll = 0;
    bool leaving = false;
    bool paused = false;
    bool hasSoon = false;
    M::V3 soonShift{0, 0, 0};
  };
  virtual void ApplyPlayPose(PlayPose const& pose, float dt) {}
  virtual M::V3 WithoutDance(M::V3 p) const { return p; }
  virtual bool PlayFeetHome() { return true; }
  virtual void SetFeetTune(bool solo) {}
  virtual bool FeetMid(M::V3& out) const { return false; }
  virtual void SetObstacles(std::vector<SpringBones::Box> boxes) {}
};

Body* CreatePlaceholderBody(UnityEngine::Transform* parent);
Body* CreateHumanoidBody(UnityEngine::Transform* parent, std::string const& character);
}
