#pragma once
#include "Brain/Intention.hpp"
#include "Npc/Body.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::HandOver {
struct Pending {
  enum class Kind { None, Caught, Offered } kind = Kind::None;
  int saber = -1;
  int playerHand = -1;
  bool rightArm = true;
  bool inPause = false;
  int decision = -1;
  bool resume = false;
  char const* never = nullptr;
};

void LateUpdate(Actor& actor, Body& body, UnityEngine::Transform* self, M::V3 playerHead, float dt);

void Touching();

void NodYes(Actor& actor, float t, float dt);

void SetInHerHand(int playerHand);
int InHerHand();
bool KeepsHerUp();
void BothAreHers();
float InHerHandAt();
constexpr float kInHandFor = 8;
int StartsMapWith();
void YouPlayIt();
void SetPauseTake(int playerHand);
int PauseTake();
bool PauseRealTime();
bool PassInFront();
constexpr float kPlayX = 0.50f, kPlayZ = 0.10f;

bool HasPending();
char const* Claimed();
bool HeldOut(float seconds = 0.5f);
bool OfferWaits();
bool TakePending(Pending& out);
bool Catching();
bool ArmBusy();

void IgnoreGrip(int playerHand, bool ignore);

bool PauseTakeBack(int saber);

}
