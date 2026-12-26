#pragma once
#include "Npc/Body.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::DuelPlay {
int Side();
M::V3 Spot();
float Yaw();
bool AtSpot();
bool AskTrick(float within);
void SetLogNotes(bool on);
float SaberOffHand(bool right);
void CheerPump();
float BladeUp(bool right);
void LateUpdate(Body& body, float dt);
}
