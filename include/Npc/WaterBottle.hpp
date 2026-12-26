#pragma once
#include "Npc/Body.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::WaterBottle {
void Hold();
bool InHerHand();
bool Position(M::V3& at);
void Offer();
int Holder();
bool Near(int hand);
bool Taken();
bool Drank();
bool Dropped();
bool Opened();
bool Poured();
bool SipWithCapOn();
void Clear();
void LateUpdate(Body& body, float floorY, bool handsBusy, float dt);
}
