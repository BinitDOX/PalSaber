#pragma once
#include <algorithm>
#include <string>

#include "Utils/Math.hpp"

namespace PalSaber {

class Gaze {
 public:
  struct Input {
    M::Q bodyRotation;
    M::V3 headPosition;
    M::V3 playerHead;
    M::V3 playerForward;
    float dt;
  };
  M::Q Update(Input const& in);
  bool ShiftedThisFrame() const { return shifted; }
  bool MutualGaze() const { return mutualTime > 0.8f; }
  void NoTilt() { tiltTarget = 0, tiltTimer = 0, curiousDone = true; }
  bool BeingWatched() const { return mutualTime > 0; }
  bool OnPlayer() const { return playerHold > 0 || (mode == Mode::Player && overrideTimer <= 0); }
  void LookAt(M::V3 target, float seconds) {
    if (awayPinned && overrideTimer > 0) return;
    awayPinned = false;
    overrideTarget = target;
    overrideTimer = seconds;
  }
  void LookAhead(M::V3 target, float seconds) {
    LookAt(target, seconds);
    bodyTarget = seconds;
  }
  void LookAtPlayer(float seconds) { overrideTimer = 0, playerHold = seconds, awayPinned = false; }
  void Shake(float seconds) {
    if (seconds <= 0) {
      shakeLeft = std::min(shakeLeft, 0.2f);
    } else if (shakeLeft > 0) {
      shakeLeft = std::max(shakeLeft, seconds);
    } else {
      if (shakeEnv <= 0.001f) shakeT = 0;
      shakeLeft = std::max(0.3f, seconds);
    }
  }
  void LookAway(M::V3 target, float seconds) {
    overrideTarget = target;
    overrideTimer = seconds;
    playerHold = 0;
    awayPinned = true;
  }
  void EndLookAway() {
    if (!awayPinned) return;
    awayPinned = false;
    overrideTimer = 0;
  }
  void WindDown() {
    overrideTimer = std::min(overrideTimer, 0.6f), playerHold = std::min(playerHold, 0.6f);
    awayPinned = false, bodyTarget = 0;
    shakeLeft = std::min(shakeLeft, 0.2f);
    outOfRange = 0, reachSide = 0;
  }
  std::string Describe() const;
  M::Q HeadLocal() const { return current; }
  M::Q BodyRotation() const { return lastIn.bodyRotation; }
  M::V3 BodyForward() const { return M::rot(lastIn.bodyRotation, M::v3(0, 0, 1)); }
  M::V3 HeadPosition() const { return lastIn.headPosition; }
  M::V3 LookTarget() const { return lookTarget; }
  bool LookingAtPlayer() const { return lookAtPlayer; }

  float maxYaw = 75.0f, maxPitch = 35.0f;

 private:
  enum class Mode { Player, Glance, Shy };
  void Enter(Mode m, Input const& in);
  float PlayerYaw(Input const& in) const;
  void IdleAhead(Input const& in);

  Mode mode = Mode::Player;
  float modeTimer = 0;
  M::V3 glancePoint{0, 1.4f, 3.0f};
  float saccadeTimer = 0, saccadeYaw = 0, saccadePitch = 0;
  float tiltTarget = 0, tilt = 0, tiltTimer = 0;
  float mutualTime = 0, notWatchedTime = 0;
  bool curiousDone = false;
  M::V3 overrideTarget;
  float overrideTimer = 0, playerHold = 0;
  bool shifted = false;
  bool init = false;
  M::Q current;
  M::V3 lookTarget{0, 1.4f, 3.0f};
  bool lookAtPlayer = true;
  bool awayPinned = false;
  float yawCmd = 0;
  int yawDir = 0;
  float yawExt = 0;
  double clock = 0, lastReverse = -1e9, prevReverse = -1e9;
  double extAt = 0;
  float outOfRange = 0;
  int reachSide = 0;
  bool idling = false;
  float backInReach = -1;
  float shakeT = 0, shakeLeft = 0, shakeEnv = 0;
  float pitchCmd = 0, pitchExt = 0;
  int pitchDir = 0;
  double pitchLast = -1e9, pitchPrev = -1e9, pitchExtAt = 0;
  float shyRest = 0;
  float bodyTarget = 0;
  Input lastIn{M::Q(0, 0, 0, 1), M::v3(0, 1.4f, 0), M::v3(0, 1.7f, 0), M::v3(0, 0, 1), 0};
};

class Blinker {
 public:
  float Update(float dt);
  void Request() { if (phase < 0) timer = 0; }

 private:
  float timer = 2.0f;
  float phase = -1;
  bool doubleBlink = false, secondOfDouble = false;
};

class Breath {
 public:
  float Update(float dt);
  float rateHz = 0.24f;

 private:
  float phase = 0, wander = 0, wanderTimer = 0;
};
}
