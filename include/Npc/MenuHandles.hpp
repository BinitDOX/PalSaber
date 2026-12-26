#pragma once
#include <string>
#include "Npc/Body.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::MenuHandles {
bool Take(int hand, int herHand = -1, bool straight = false);
std::string const& LastWhy();
int InHerRightHand();
int InHerHandOn(bool right);
constexpr float kReach = 0.55f;
void TakeNear();
bool Hers(int hand);
bool AnyHers();
bool YoursAt(int hand, M::V3& at);
constexpr float kLease = 0.6f;
void Keep();
void GiveBack(int hand);
void GiveBackAll();
void HoldFor(int hand, float seconds = 15);
void HoldIntoMap();
bool Held(int hand);
void PutBackNow();
bool TakenBack(int hand);
void Aim(bool right, M::V3 target, float weight);
float Holding(bool right);
void Pose(Body& body, float dt);
bool Front(bool right, M::V3& at, float& lined);
void LateUpdate(Body& body, M::V3 playerHead, bool menu, float dt);
void Watch();
}
