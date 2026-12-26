#pragma once
#include <string>

#include "Brain/Intention.hpp"
#include "Npc/Body.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::Catch {
struct Input {
  struct Hand {
    bool found = false, grip = false, fake = false;
    bool busy = false;
    M::V3 pos{0, 0, 0};
  } hand[2];
  M::V3 yourHead, yourForward, herHead, herForward;
  bool menu = false;
  bool herArms = false;
  bool noticesYou = false;
  bool canJoin = false;
  bool music = false;
};
void LateUpdate(Actor& a, Body& body, UnityEngine::Transform* self, Input const& in, float dt);
void Place(Body& body, Input const& in, float dt);

bool Owns(int yourHand);
bool Playing();
bool AsksYou();
bool Coming();
bool OnlyNear(int yourHand);
void HeldOut(int yourHand, bool out);
void GiveWay(char const* to = "a saber held out");
bool GaveWay();
bool YouPlay();
bool ArmBusy();
bool StepsBody();
bool CallsHer();

void Joins(bool herIdea);
bool TakeInvite();
void Leaves();
bool Over();
bool Fetch(M::V3& ball);
void PickUp();
int Refusals();
bool Cross();
void Forgive();

void Clear();
int Best();
void SetBest(int best);
}
