#pragma once
#include <string>

#include "Brain/Intention.hpp"
#include "Npc/Body.hpp"
#include "Npc/Face.hpp"
#include "Npc/Motor.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"

namespace PalSaber {
class StareReactor {
 public:
  enum class Kind { None, Tilt, What, Shy, Playful };

  struct Allow {
    bool react = false;
    bool gestures = false;
    bool arms = false;
    bool clips = false;
    bool animated = false;
    bool lean = false;
    bool turn = false;
    bool still = false;
    bool moment = false;
  };

  void Update(Actor& a, Gaze& gaze, class Face& face, Body* body, UnityEngine::Transform* self, bool watched, Allow allow,
              float dt);
  void Cancel(class Face& face);

  void Force(Kind k) { forced = k; }

  Kind Active() const { return active; }

 private:
  void Start(Actor& a, Gaze& gaze, class Face& face, Body* body, Kind k, Allow allow);
  void Finish(Actor* a, Gaze* gaze, class Face& face, bool rested);
  Kind RollStage(Actor const& a, int stage) const;
  void UpdateArms(Body& body, Gaze& gaze, bool yield, float dt);

  float stare = 0, lost = 99;
  int stage = 0;
  bool sessionReacted = false;
  float stage1At = 4, stage2At = 9;
  float quietLeft = 0;
  float since[5] = {99, 99, 99, 99, 99};
  Kind last = Kind::None;
  bool whatThisStare = false;
  Kind forced = Kind::None;

  Kind active = Kind::None;
  float t = 0, length = 0;
  float side = 1;
  enum class What { Palms, Shrug, Closer } what = What::Palms, lastWhat = What::Closer;
  bool armsOut = false;
  float leanDeg = 0, leanNow = 0;
  float cocked = 0;
  bool handToFace = false;
  bool handRight = true;
  float handFrom = 0, handTo = 0;
  bool turning = false;
  float turnDeg = 0, turnApplied = 0;
  bool peeked = false;
  char const* clip = nullptr;
  float blush = 0;
  float armWeightNow = 0, handWeightNow = 0;
};
const char* ToString(StareReactor::Kind k);
}
