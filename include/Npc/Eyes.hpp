#pragma once
#include <string>
#include <vector>

#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/SkinnedMeshRenderer.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"

namespace PalSaber {
struct EyeSettings {
  bool enabled = true;
  float yawRange = 26, upRange = 16, downRange = 22;
  bool invertYaw = false, invertPitch = false;
  float gain = 0.55f;
  std::vector<std::string> left, right;
};

bool ParseEyeLookShape(std::string const& name, int& axis, float& sign);

class Eyes {
 public:
  enum class Mode { Auto, Off, Forward, Player, Left, Right, Up, Down };
  struct Input {
    M::V3 lookTarget;
    bool atPlayer = false;
    M::V3 playerHead;
    float shyness = 0;
    float alertness = 1;
    M::Q headFrame{0, 0, 0, 1};
    bool hasHeadFrame = false;
    float dt = 0;
  };

  void Build(UnityEngine::GameObject* character, EyeSettings const& settings);
  void Update(Input const& in);
  void Force(Mode m) { forced = m; }
  Mode Forced() const { return forced; }
  bool Available() const { return kind != Kind::None; }
  bool ShiftedThisFrame() const { return shifted; }
  std::string Describe() const;

 private:
  enum class Kind { None, Bones, Shapes };
  struct Bone {
    SafePtrUnity<UnityEngine::Transform> t;
    M::Q relHead;
  };
  struct EyeBone {
    std::vector<Bone> bones;
    float yaw = 0, pitch = 0;
  };
  struct LookShape {
    SafePtrUnity<UnityEngine::SkinnedMeshRenderer> smr;
    int index = -1;
    int axis = 0;
    float sign = 1;
    float last = -1;
  };
  bool HeadFrame(Input const& in, M::V3& fwd, M::V3& up, M::V3& right) const;
  void Angles(M::V3 from, M::V3 target, M::V3 fwd, M::V3 up, M::V3 right, float& yaw, float& pitch) const;
  void ClampAngles(float& yaw, float& pitch) const;

  Kind kind = Kind::None;
  std::string boneNames;
  EyeSettings cfg;
  SafePtrUnity<UnityEngine::Transform> head;
  M::V3 headFwdL{0, 0, 1}, headUpL{0, 1, 0};
  int lastSide = 1;
  EyeBone eyes[2];
  std::vector<LookShape> shapes;
  float shapeYaw = 0, shapePitch = 0;
  Mode forced = Mode::Auto;
  bool shifted = false;
  int fixation = 0;
  float fixationTimer = 0;
  float glanceTimer = 4, glanceLeft = 0, glanceYaw = 0, glancePitch = 0;
  float microTimer = 1, microYaw = 0, microPitch = 0;
  float driftTimer = 0, driftYaw = 0, driftPitch = 0, driftYawNow = 0, driftPitchNow = 0;
  float lastYaw = 0, lastPitch = 0;
  M::V3 heldTarget{0, 0, 0};
  bool haveHeld = false;
  int jumpSign = 0;
  float sinceJump = 10;
};
}
