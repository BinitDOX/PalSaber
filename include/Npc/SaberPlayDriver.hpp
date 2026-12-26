#pragma once
#include "Brain/Intention.hpp"
#include "Npc/Body.hpp"
#include "UnityEngine/Transform.hpp"
#include "Npc/SaberGesture.hpp"
#include "Npc/SaberPlay.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::SaberPlayDriver {
enum class Phase {
  Idle,
  Reaching,
  Playing,
  Resting,
  Raising,
  Failed,
  Adopting,
};
const char* ToString(Phase p);

class Walker {
 public:
  virtual ~Walker() = default;
  virtual void WalkToSpot(M::V3 pos, float yawDeg, float minRadius) = 0;
  virtual void StepToSpot(M::V3 pos, float yawDeg, float minRadius, float speed) = 0;
  virtual M::V3 StepLeft(float& speed) const = 0;
  virtual void KeepOutRadius(float r) = 0;
  virtual M::V3 Position() const = 0;
};

void Reach(int saber, bool rightArm);
Phase State(int saber);
bool Holding(int saber);
float Dancing();
bool HalfTime();
void Walking(M::V3 left, float speed);
struct LaneHand {
  SaberPlayer const* player = nullptr;
  bool right = false, flowing = false;
  float armLength = 0;
  SaberPose last{};
};
void PlaysInLane(UnityEngine::Vector3 origin, UnityEngine::Quaternion rotation, LaneHand const* hands = nullptr, int n = 0);
void LeanInto(M::V3 at, float weight);
struct BodyExtra {
  M::V3 shift{0, 0, 0}, lean{0, 0, 0};
  float crouch = 0, bounce = 0, weight = 0;
};
void AddBody(BodyExtra const& extra);
void SetLogNotes(bool on);
void SetLogGrip(bool on);
void Bow(float degrees, float hold);
bool Bowing();
bool NextNote(M::V3& where, float& in);
bool RightArm(int saber);
void Adopt(int saber, bool rightArm);
void AdoptInHand(int saber, bool rightArm);
void Absorb(int saber, M::V3 velocity, bool fumble);
bool SwitchHand(int saber);
void GiveBack(int saber, float hold = -1);
void HandBack(int saber, float patience = 12);
void Present(int saber);
bool Thrown(int saber);
void ReleaseAll(int keep = -1);
void Release(int saber);
bool Active();
bool ArmBusy();
bool PlayPaused();
void PauseBodyIdle(bool on);
void SetStyle(float skill, float swing);
void SetTrickMood(float mischief, float energy);
enum class TrickMode { Auto, On, Off };
void SetTrickMode(TrickMode mode);
TrickMode GetTrickMode();
bool AskTrick(float within);
void IntroGesture(int kind, M::V3 spot, float seconds);
bool GestureCue(SaberGesture::Pose& cue);

void LateUpdate(Actor& actor, Body& body, UnityEngine::Transform* self, float dt);

enum class OfferKind { None, Held, Hand };
struct Offer {
  OfferKind kind = OfferKind::None;
  int saber = -1;
  int playerHand = -1;
  int stamp = -1;
};
void OfferHeld(int saber);
void OfferHand(int playerHand, bool thisMapOnly = false);
void MapOver();
bool OfferPending();
Offer PeekOffer();
void StampOffer(int songEndCount);
Offer TakeOffer();

}
